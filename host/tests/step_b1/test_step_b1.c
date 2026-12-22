/* Host-side Step B1 tests for the exact fixed-point gameplay/protocol/
 * scheduler headers compiled into the AVR firmware. These are PC tests
 * only -- they do not claim any test on physical Arduino hardware. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "game_fixed.h"
#include "input_protocol.h"
#include "sim_clock.h"

static int fails = 0;
#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("  FAIL: %s (line %d)\n", #cond, __LINE__); \
        fails++; \
    } \
} while (0)

static int32_t q4_units(int32_t units) { return units * COORD_ONE; }
static int32_t deg_round(int32_t q8) { return (q8 + 128) >> 8; }

static void test_01_start_state_and_trig(void)
{
    printf("T1 start state + fixed trig cardinal points\n");
    int32_t px = q4_units(START_X), py = q4_units(START_Y);
    int32_t a = START_ANGLE * ANGLE_ONE;
    CHECK(START_X == 1056);
    CHECK(START_Y == -3616);
    CHECK(START_ANGLE == 90);
    CHECK(!fixed_collides(px, py));
    CHECK(fixed_sin_q15(0) == 0);
    CHECK(fixed_sin_q15(90 * ANGLE_ONE) == 32767);
    CHECK(fixed_sin_q15(180 * ANGLE_ONE) == 0);
    CHECK(fixed_sin_q15(270 * ANGLE_ONE) == -32767);
    CHECK(fixed_cos_q15(a) == 0);
    CHECK(fixed_sin_q15(a) == 32767);
}

static void test_02_fixed_movement_speed(void)
{
    printf("T2 fixed-point 35 Hz movement speed and option ordering\n");
    int32_t dx, dy;
    fixed_step_dir(START_ANGLE * ANGLE_ONE, 104, &dx, &dy);
    CHECK(dx == 0 && dy == 104);

    int32_t px = q4_units(START_X), py = q4_units(START_Y);
    for (int i = 0; i < 70; i++) (void)fixed_try_move(&px, &py, dx, dy);
    CHECK(px == q4_units(START_X));
    CHECK(py == q4_units(START_Y) + 70 * 104); /* 455 units, 2 s at 35 Hz */
    CHECK(!fixed_collides(px, py));

    CHECK(MOVE_STEP_Q4_VALUES[0] < MOVE_STEP_Q4_VALUES[1]);
    CHECK(MOVE_STEP_Q4_VALUES[1] < MOVE_STEP_Q4_VALUES[2]);
    int32_t x_slow = q4_units(START_X), y_slow = q4_units(START_Y);
    int32_t x_fast = q4_units(START_X), y_fast = q4_units(START_Y);
    for (int i = 0; i < 35; i++) {
        fixed_step_dir(START_ANGLE * ANGLE_ONE, MOVE_STEP_Q4_VALUES[0], &dx, &dy);
        (void)fixed_try_move(&x_slow, &y_slow, dx, dy);
        fixed_step_dir(START_ANGLE * ANGLE_ONE, MOVE_STEP_Q4_VALUES[2], &dx, &dy);
        (void)fixed_try_move(&x_fast, &y_fast, dx, dy);
    }
    CHECK((y_fast - q4_units(START_Y)) == 35 * 150);
    CHECK((y_slow - q4_units(START_Y)) == 35 * 65);
    CHECK(y_fast > y_slow);
}

static void test_03_fixed_rotation(void)
{
    printf("T3 fixed-point 35 Hz rotation left/right and wrap\n");
    int32_t a = START_ANGLE * ANGLE_ONE;
    int32_t left = a, right = a;
    for (int i = 0; i < 35; i++) {
        left = fixed_norm_angle(left + 784);
        right = fixed_norm_angle(right - 784);
    }
    CHECK(right == 87760);
    CHECK(deg_round(right) == 343);
    CHECK(deg_round(left) == 197);
    CHECK(TURN_STEP_Q8_VALUES[0] < TURN_STEP_Q8_VALUES[1]);
    CHECK(TURN_STEP_Q8_VALUES[1] < TURN_STEP_Q8_VALUES[2]);
    int32_t w = 0;
    for (int i = 0; i < 400; i++) {
        w = fixed_norm_angle(w + TURN_STEP_Q8_VALUES[2]);
        CHECK(w >= 0 && w < FULL_TURN_Q8);
    }
}

static void test_04_sim_clock_catchup(void)
{
    printf("T4 rational 35 Hz clock, cadence independence, bounded catchup\n");
    sim_clock_t c;
    sim_clock_init(&c, 0);
    int total = 0;
    for (int ms = 1; ms <= 1000; ms++) total += sim_clock_advance(&c, (uint16_t)ms, 35);
    CHECK(total == 35);

    /* Irregular loop/FPS cadence (60 FPS-ish, 30, 10, render stalls) over
     * 10 s still yields exactly 350 simulation ticks: speed is not tied
     * to rendering/loop frequency. */
    const uint16_t steps[] = {16, 33, 17, 100, 1, 250, 7, 49};
    sim_clock_init(&c, 0);
    total = 0;
    uint16_t t = 0;
    uint8_t si = 0;
    while (t < 10000) {
        uint16_t dt = steps[si++ & 7];
        if ((uint32_t)t + dt > 10000u) dt = (uint16_t)(10000u - t);
        t = (uint16_t)(t + dt);
        total += sim_clock_advance(&c, t, 35);
    }
    CHECK(total == 350);

    sim_clock_init(&c, 0);
    CHECK(sim_clock_advance(&c, 1000, 35) == 35);

    sim_clock_init(&c, 0);
    total = sim_clock_advance(&c, 400, 35);
    total += sim_clock_advance(&c, 1000, 35);
    CHECK(total == 35);

    sim_clock_init(&c, 0);
    total = sim_clock_advance(&c, 800, 35);
    total += sim_clock_advance(&c, 1000, 35);
    CHECK(total == 35);

    sim_clock_init(&c, 0);
    CHECK(sim_clock_advance(&c, 10000, 35) == 35); /* bounded, not 350 */
    CHECK(sim_clock_advance(&c, 10001, 35) == 0);  /* no leftover backlog */

    sim_clock_init(&c, 0);
    total = 0;
    for (int ms = 1; ms <= 70000; ms++)
        total += sim_clock_advance(&c, (uint16_t)ms, 35); /* 16-bit wrap */
    CHECK(total == 2450);
}

static void test_05_collision_and_slide(void)
{
    printf("T5 fixed-point collision + axis wall slide\n");
    CHECK(!fixed_collides(q4_units(START_X), q4_units(START_Y)));
    CHECK(fixed_collides(q4_units(1024), q4_units(-3660)));

    int32_t sx = q4_units(1066), sy = q4_units(-3660);
    int32_t x0 = sx, y0 = sy;
    int moved = fixed_try_move(&sx, &sy, 104, 104);
    CHECK(moved == 1);
    CHECK(sx == x0);
    CHECK(sy == y0 + 104);

    int32_t hx = sx, hy = sy;
    int moved2 = fixed_try_move(&hx, &hy, 104, 0);
    CHECK(moved2 == 0);
    CHECK(hx == sx && hy == sy);
}

static void test_06_hitscan_fixed(void)
{
    printf("T6 fixed-point hitscan wall distance + 5-degree cone\n");
    int32_t ux = (fixed_cos_q15(90 * ANGLE_ONE) * 4096L) / 32767L;
    int32_t uy = (fixed_sin_q15(90 * ANGLE_ONE) * 4096L) / 32767L;
    CHECK(ux == 0 && uy == 4096);
    int32_t dist = 0;
    uint16_t wi = fixed_fire_cast_wall_q4(q4_units(START_X),
                                          q4_units(START_Y), ux, uy, &dist);
    CHECK(wi == 37);
    CHECK(dist == 11776); /* 736 units, matching the old float raycast */
    CHECK(dist / COORD_ONE == 736);

    CHECK(fixed_in_hitscan_cone(0, q4_units(100), ux, uy));
    CHECK(!fixed_in_hitscan_cone(0, -q4_units(100), ux, uy));
    CHECK(fixed_in_hitscan_cone(q4_units(8), q4_units(100), ux, uy));
    CHECK(!fixed_in_hitscan_cone(q4_units(9), q4_units(100), ux, uy));
}

static bool feed_frame(input_decoder_t *dec, uint8_t seq, uint8_t state,
                       uint8_t *out_seq, uint8_t *out_state)
{
    uint8_t frame[INPUT_FRAME_SIZE];
    input_frame_build(frame, seq, state);
    for (unsigned i = 0; i < INPUT_FRAME_SIZE; i++) {
        if (input_decoder_feed(dec, frame[i], out_seq, out_state)) return true;
    }
    return false;
}

static void test_07_protocol_valid_frames(void)
{
    printf("T7 packed 4-byte frame encode/decode + CRC\n");
    uint8_t frame[INPUT_FRAME_SIZE];
    input_frame_build(frame, 0x12, 0xAB);
    CHECK(frame[0] == INPUT_FRAME_SYNC);
    CHECK(frame[1] == 0x12 && frame[2] == 0xAB);
    CHECK(frame[3] == input_crc8_frame(0x12, 0xAB));

    input_decoder_t dec;
    input_decoder_reset(&dec);
    uint8_t seq = 0, st = 0;
    for (unsigned i = 0; i < INPUT_FRAME_SIZE; i++) {
        bool got = input_decoder_feed(&dec, frame[i], &seq, &st);
        CHECK(got == (i == INPUT_FRAME_SIZE - 1));
    }
    CHECK(seq == 0x12 && st == 0xAB);

    CHECK(feed_frame(&dec, 7, BTN_UP | BTN_LEFT | BTN_FIRE | BTN_FIRE_TOGGLE,
                     &seq, &st));
    CHECK(seq == 7);
    CHECK(st == (BTN_UP | BTN_LEFT | BTN_FIRE | BTN_FIRE_TOGGLE));
    CHECK(feed_frame(&dec, 8, 0xFF, &seq, &st));
    CHECK(seq == 8 && st == 0xFF);
}

static void test_08_protocol_resync(void)
{
    printf("T8 corrupt/truncated/noisy stream resynchronizes\n");
    input_decoder_t dec;
    input_decoder_reset(&dec);
    uint8_t seq = 0, st = 0;

    /* Noise then a valid frame. */
    const uint8_t noise[] = {0x00, 0xFF, 0xA5, 0x77, 0x13};
    for (unsigned i = 0; i < sizeof(noise); i++)
        CHECK(!input_decoder_feed(&dec, noise[i], &seq, &st));
    CHECK(feed_frame(&dec, 3, 0x15, &seq, &st));
    CHECK(seq == 3 && st == 0x15);

    /* Bad CRC frame followed immediately by a good one. */
    uint8_t bad[INPUT_FRAME_SIZE];
    input_frame_build(bad, 9, 0x21);
    bad[3] ^= 0x01;
    for (unsigned i = 0; i < INPUT_FRAME_SIZE; i++) {
        bool got = input_decoder_feed(&dec, bad[i], &seq, &st);
        CHECK(!got);
    }
    CHECK(feed_frame(&dec, 10, 0x22, &seq, &st));
    CHECK(seq == 10 && st == 0x22);

    /* Truncated frame (missing last byte) followed by valid frame. */
    uint8_t good[INPUT_FRAME_SIZE];
    input_frame_build(good, 11, 0x23);
    for (unsigned i = 0; i < INPUT_FRAME_SIZE - 1; i++)
        CHECK(!input_decoder_feed(&dec, good[i], &seq, &st));
    CHECK(feed_frame(&dec, 12, 0x24, &seq, &st));
    CHECK(seq == 12 && st == 0x24);

    /* Truncated after sync+seq only, then valid frame. */
    input_frame_build(good, 13, 0x25);
    CHECK(!input_decoder_feed(&dec, good[0], &seq, &st));
    CHECK(!input_decoder_feed(&dec, good[1], &seq, &st));
    CHECK(feed_frame(&dec, 14, 0x26, &seq, &st));
    CHECK(seq == 14 && st == 0x26);

    /* A payload byte equal to sync inside a corrupt frame must not wedge. */
    const uint8_t tricky[] = {0xA5, 0x01, 0xA5, 0x02, 0x03};
    for (unsigned i = 0; i < sizeof(tricky); i++)
        (void)input_decoder_feed(&dec, tricky[i], &seq, &st);
    CHECK(feed_frame(&dec, 15, 0x27, &seq, &st));
    CHECK(seq == 15 && st == 0x27);
}

static void test_09_protocol_loss_tolerance(void)
{
    printf("T9 packet loss: full-state snapshots + toggle edge once\n");
    input_state_t s;
    input_state_reset(&s);

    uint8_t held0 = 0;
    input_state_on_frame(&s, held0, 0);
    CHECK(s.held == 0);
    CHECK(input_state_take_events(&s) == 0);

    /* Fire press: simulate first copy of frame being lost; the repeated
     * snapshot with same toggle arrives later and must trigger once. */
    uint8_t press_state = BTN_FIRE | BTN_FIRE_TOGGLE;
    input_state_on_frame(&s, press_state, 20);
    CHECK(input_state_take_events(&s) == BTN_FIRE);
    input_state_on_frame(&s, press_state, 40);
    CHECK(input_state_take_events(&s) == 0);

    /* Release frame is lost, then second press flips toggle back; toggle
     * change still detects the new press even though prev_held stayed 1. */
    uint8_t press2_state = BTN_FIRE; /* toggle bit now 0 */
    input_state_on_frame(&s, press2_state, 100);
    CHECK(input_state_take_events(&s) == BTN_FIRE);
    input_state_on_frame(&s, press2_state, 120);
    CHECK(input_state_take_events(&s) == 0);

    /* Lost movement snapshot: next full snapshot restores held UP state. */
    input_state_on_frame(&s, BTN_UP, 200);
    CHECK(s.held == BTN_UP);
    input_state_on_frame(&s, BTN_UP, 220);
    CHECK(s.held == BTN_UP);
    input_state_on_frame(&s, 0, 240);
    CHECK(s.held == 0);
}

static void test_10_edges_held_and_timeout(void)
{
    printf("T10 held fire/use edge behavior + 200 ms all-input timeout\n");
    input_state_t s;
    input_state_reset(&s);
    input_state_on_frame(&s, 0, 0);
    (void)input_state_take_events(&s);

    /* Holding FIRE + USE across many periodic snapshots fires each once. */
    uint8_t held = BTN_UP | BTN_FIRE | BTN_USE;
    uint8_t state = held | BTN_FIRE_TOGGLE | BTN_USE_TOGGLE;
    input_state_on_frame(&s, state, 10);
    CHECK(input_state_take_events(&s) == (BTN_FIRE | BTN_USE));
    for (int i = 0; i < 20; i++) {
        input_state_on_frame(&s, state, (uint16_t)(30 + i * 20));
        CHECK(input_state_take_events(&s) == 0);
    }

    /* Release held FIRE/USE bits while keeping toggle bits unchanged:
     * releasing a key must not look like a new toggle edge. */
    input_state_on_frame(&s, BTN_UP | BTN_FIRE_TOGGLE | BTN_USE_TOGGLE, 500);
    CHECK(input_state_take_events(&s) == 0);
    state = BTN_UP | BTN_FIRE | BTN_USE_TOGGLE; /* fire toggle flips to 0 */
    input_state_on_frame(&s, state, 520);
    CHECK(input_state_take_events(&s) == BTN_FIRE);
    input_state_on_frame(&s, state, 540);
    CHECK(input_state_take_events(&s) == 0);

    /* Timeout: 199 ms still held, 200 ms releases everything. */
    input_state_tick_timeout(&s, 540 + 199);
    CHECK(s.held == (BTN_UP | BTN_FIRE));
    input_state_tick_timeout(&s, 540 + 200);
    CHECK(s.held == 0 && s.prev_held == 0 && s.has_packet == 0);

    /* Pending edge is also cleared by timeout. */
    input_state_reset(&s);
    input_state_on_frame(&s, 0, 0);
    input_state_on_frame(&s, BTN_FIRE | BTN_FIRE_TOGGLE, 10);
    input_state_tick_timeout(&s, 210);
    CHECK(input_state_take_events(&s) == 0);
    CHECK(s.held == 0);

    /* A quick tap whose press/release happened during packet loss still
     * fires once from the changed toggle on the first frame after timeout
     * (held bit is already 0 by then), and never repeats. */
    input_state_reset(&s);
    input_state_on_frame(&s, 0, 0);
    input_state_tick_timeout(&s, 200);
    input_state_on_frame(&s, BTN_FIRE_TOGGLE, 220);
    CHECK(input_state_take_events(&s) == BTN_FIRE);
    CHECK(s.held == 0);
    input_state_on_frame(&s, BTN_FIRE_TOGGLE, 240);
    CHECK(input_state_take_events(&s) == 0);
}

int main(void)
{
    test_01_start_state_and_trig();
    test_02_fixed_movement_speed();
    test_03_fixed_rotation();
    test_04_sim_clock_catchup();
    test_05_collision_and_slide();
    test_06_hitscan_fixed();
    test_07_protocol_valid_frames();
    test_08_protocol_resync();
    test_09_protocol_loss_tolerance();
    test_10_edges_held_and_timeout();
    if (fails == 0) {
        printf("ALL C STEP B1 TESTS PASSED (10 groups)\n");
        return 0;
    }
    printf("%d CHECK(S) FAILED\n", fails);
    return 1;
}
