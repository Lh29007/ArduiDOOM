/* doom-avr is an artfical project
 * Copyright (C) 2026 Talha Berk Arslan
 * SPDX-License-Identifier: AGPL-3.0-or-later
 * See LICENSE for the full license text.
 */

/* doom-avr: LEVEL1 -- real E1M1 geometry, movement, collision, on-chip
 * raycasting, and a minimal combat loop: hitscan weapon, simple
 * "sees you -> walks at you" enemy AI, player health, death/respawn.
 *
 * Step B1 changes (host stays a display/input terminal, gameplay runs on
 * the ATmega328P):
 *  - Gameplay advances on a fixed 35 Hz simulation clock (Timer1 1 ms
 *    timebase, rational 1000/35 ms accumulator, bounded catch-up of at
 *    most 35 ticks per loop). Rendering is decoupled and rate-limited
 *    independently of the simulation clock.
 *  - All movement, turning, player/enemy positions, collision, bump/
 *    pickup radii, AI chase and hitscan use fixed point (Q4.4 coordinates,
 *    Q8.8 degrees, Q15 trig table). No float/double in the gameplay path.
 *  - Compact 4-byte packed input-state protocol (see input_protocol.h)
 *    with non-blocking RX drain, CRC-8, resync after corrupt/truncated
 *    frames, edge-triggered fire/use and a 200 ms all-inputs timeout.
 *  - The existing 16-column on-chip renderer + STATE/FRAME/SPRITES wire
 *    format are preserved; projection/height/sorting/occlusion remain on
 *    the PC (Step B1 does not move rendering work to B2).
 *
 * Existing documented simplifications kept unchanged:
 *  - "Sees you" = within SIGHT_RADIUS in a straight line, no line-of-
 *    sight-through-walls check.
 *  - Enemies do not collide with walls while chasing.
 *  - Hitscan has unlimited ammo, a fixed narrow 5-degree half-angle cone,
 *    one hit = one kill, no spread/damage falloff or weapon switching.
 *
 * Wire protocol (same text format as before, now formatted without
 * sprintf in the gameplay/output path):
 *   STATE:x,y,angle,kills,pickups,health
 *   FRAME:d0:w0:f0,...
 *   SPRITES:E12:c:d,I3:c:d,...
 */

#include <string.h>
#include "common_uart.h"
#include "map_data.h"
#include "savegame.h"
#include "input_protocol.h"
#include "game_fixed.h"
#include "sim_clock.h"

#if (ENEMY_COUNT + 7) / 8 > EE_ENEMY_BITSET_SIZE
#error "ENEMY_COUNT no longer fits EE_ENEMY_BITSET_SIZE -- widen savegame.h's layout"
#endif
#if (ITEM_COUNT + 7) / 8 > EE_ITEM_BITSET_SIZE
#error "ITEM_COUNT no longer fits EE_ITEM_BITSET_SIZE -- widen savegame.h's layout"
#endif

#define MAX_CATCHUP_TICKS    35u   /* at most 1 second of simulation per pass */
#define RENDER_INTERVAL_MS   100u  /* renderer cadence independent of 35 Hz ticks */

/* Set from EEPROM at boot (see savegame.h); per-tick fixed-point values. */
static int16_t move_step_q4;
static int16_t turn_step_q8;

#define PLAYER_MAX_HEALTH 100

static int32_t px_q, py_q;       /* Q4.4 map units */
static int32_t angle_q8;         /* Q8.8 degrees, 0..359.996 */
static uint16_t kills, pickups;
static int16_t player_health;
static uint16_t damage_acc_q8;   /* fractional health damage accumulator */

static int32_t enemy_x_q[ENEMY_COUNT];  /* Q4.4 mutable enemy positions */
static int32_t enemy_y_q[ENEMY_COUNT];
static uint8_t enemy_alive[(ENEMY_COUNT + 7) / 8];
static uint8_t item_collected[(ITEM_COUNT + 7) / 8];

/* 1 ms Timer1 timebase independent of rendering and of input processing. */
static volatile uint16_t timer_ms;

ISR(TIMER1_COMPA_vect)
{
    timer_ms++;
}

static void timer1_init(void)
{
    TCCR1A = 0;
    TCCR1B = (1 << WGM12) | (1 << CS11); /* CTC, prescaler 8 => 2 MHz */
    OCR1A = 1999;                        /* 2000 counts = 1.000 ms */
    TCNT1 = 0;
    TIFR1 = (1 << OCF1A);
    TIMSK1 |= (1 << OCIE1A);
}

static uint16_t millis_now(void)
{
    uint16_t v;
    uint8_t sreg = SREG;
    cli();
    v = timer_ms;
    SREG = sreg;
    return v;
}

static uint8_t bit_get(const uint8_t *arr, uint16_t i)
{
    return (arr[i >> 3] >> (i & 7)) & 1;
}
static void bit_clear(uint8_t *arr, uint16_t i)
{
    arr[i >> 3] &= (uint8_t)~(1 << (i & 7));
}

/* Small stack-friendly decimal UART helpers (replace sprintf). */
static void uart_put_u32(uint32_t v)
{
    char buf[10];
    uint8_t n = 0;
    if (v == 0) {
        uart_putc('0');
        return;
    }
    while (v != 0) {
        buf[n++] = (char)('0' + (uint8_t)(v % 10u));
        v /= 10u;
    }
    while (n != 0) uart_putc(buf[--n]);
}

static void uart_put_i32(int32_t v)
{
    if (v < 0) {
        uart_putc('-');
        v = -v;
    }
    uart_put_u32((uint32_t)v);
}

static int32_t q4_to_unit(int32_t v)
{
    return v >= 0 ? (v + (COORD_ONE / 2)) >> COORD_SHIFT
                  : -(((-v) + (COORD_ONE / 2)) >> COORD_SHIFT);
}

static int32_t angle_to_deg(int32_t a)
{
    int32_t d = (a + (ANGLE_ONE / 2)) >> ANGLE_SHIFT;
    if (d >= 360) d -= 360;
    return d;
}

/* Strictly inside a circle, fixed point with overflow-safe early rejects. */
static uint8_t within_radius(int32_t ax, int32_t ay, int32_t bx, int32_t by,
                             int32_t radius_units)
{
    return fixed_within_radius(ax, ay, bx, by, radius_units);
}

static void check_bumps_and_pickups(void)
{
    for (uint16_t i = 0; i < ENEMY_COUNT; i++) {
        if (!bit_get(enemy_alive, i)) continue;
        if (within_radius(px_q, py_q, enemy_x_q[i], enemy_y_q[i],
                          BUMP_RADIUS_UNITS)) {
            bit_clear(enemy_alive, i);
            kills++;
        }
    }
    for (uint16_t i = 0; i < ITEM_COUNT; i++) {
        if (!bit_get(item_collected, i)) continue;
        point_t p;
        memcpy_P(&p, &items[i], sizeof(point_t));
        int32_t ix = (int32_t)p.x * COORD_ONE;
        int32_t iy = (int32_t)p.y * COORD_ONE;
        if (within_radius(px_q, py_q, ix, iy, PICKUP_RADIUS_UNITS)) {
            bit_clear(item_collected, i);
            pickups++;
        }
    }
}

static void check_goal(void)
{
    if (within_radius(px_q, py_q,
                      (int32_t)GOAL_X * COORD_ONE,
                      (int32_t)GOAL_Y * COORD_ONE,
                      GOAL_RADIUS_UNITS)) {
        uart_puts_P(PSTR("LEVEL COMPLETE!\n"));
        request_chunk_P(PSTR("MENU.BIN"));
        for (;;) {}
    }
}

/* "Sees you -> walks at you" AI, now once per 35 Hz simulation tick in
 * fixed point. Enemy spawning/speed is time-scaled from the old per-input
 * turn-based version (see game_fixed.h). */
static void update_enemies(void)
{
    for (uint16_t i = 0; i < ENEMY_COUNT; i++) {
        if (!bit_get(enemy_alive, i)) continue;
        int32_t dx = px_q - enemy_x_q[i];
        int32_t dy = py_q - enemy_y_q[i];
        if (!within_radius(px_q, py_q, enemy_x_q[i], enemy_y_q[i],
                           SIGHT_RADIUS_UNITS))
            continue;

        if (!within_radius(px_q, py_q, enemy_x_q[i], enemy_y_q[i],
                           ATTACK_RADIUS_UNITS)) {
            /* Safe after the radius check or square only when inside. */
            uint32_t d2 = (uint32_t)(dx * dx) + (uint32_t)(dy * dy);
            uint32_t dist = fixed_isqrt32(d2);
            if (dist != 0) {
                enemy_x_q[i] += (dx * ENEMY_MOVE_STEP_Q4) / (int32_t)dist;
                enemy_y_q[i] += (dy * ENEMY_MOVE_STEP_Q4) / (int32_t)dist;
            }
        } else {
            damage_acc_q8 += DAMAGE_PER_TICK_Q8;
            while (damage_acc_q8 >= 256u) {
                damage_acc_q8 -= 256u;
                if (player_health > 0) player_health--;
            }
        }
    }
}

static void check_death(void)
{
    if (player_health <= 0) {
        uart_puts_P(PSTR("YOU DIED! Respawning...\n"));
        px_q = (int32_t)START_X * COORD_ONE;
        py_q = (int32_t)START_Y * COORD_ONE;
        angle_q8 = (int32_t)START_ANGLE * ANGLE_ONE;
        player_health = PLAYER_MAX_HEALTH;
        damage_acc_q8 = 0;
    }
}

/* Hitscan fire in fixed point: nearest alive enemy inside the 5-degree
 * half-cone AND closer than the nearest wall along the view ray. */
static void do_fire(void)
{
    int32_t ux = (fixed_cos_q15(angle_q8) * 4096L) / 32767L;
    int32_t uy = (fixed_sin_q15(angle_q8) * 4096L) / 32767L;

    int32_t wall_dist_q4 = 0;
    uint16_t wall_i = fixed_fire_cast_wall_q4(px_q, py_q, ux, uy,
                                              &wall_dist_q4);

    int32_t best_fwd = 0;
    uint16_t best_i = 0xFFFF;
    for (uint16_t i = 0; i < ENEMY_COUNT; i++) {
        if (!bit_get(enemy_alive, i)) continue;
        int32_t ex = enemy_x_q[i] - px_q;
        int32_t ey = enemy_y_q[i] - py_q;
        if (!fixed_in_hitscan_cone(ex, ey, ux, uy)) continue;
        int32_t fwd = ex * ux + ey * uy;
        if (wall_i != 0xFFFF &&
            (int64_t)fwd > (int64_t)wall_dist_q4 * 4096)
            continue;
        if (best_i == 0xFFFF || fwd < best_fwd) {
            best_fwd = fwd;
            best_i = i;
        }
    }

    if (best_i != 0xFFFF) {
        bit_clear(enemy_alive, best_i);
        kills++;
        uart_puts_P(PSTR("HIT!\n"));
    } else {
        uart_puts_P(PSTR("MISS\n"));
    }
}

/* ENTER = use/interact: non-blocking proximity interaction check at the
 * current player position (bumps/pickups/exit), never repeats while held. */
static void do_use(void)
{
    check_bumps_and_pickups();
    check_goal();
    uart_puts_P(PSTR("USE\n"));
}

/* One 1/35 s gameplay tick. Reads the held movement buttons snapshot. */
static void simulate_tick(uint8_t buttons)
{
    if ((buttons & BTN_LEFT) && !(buttons & BTN_RIGHT))
        angle_q8 = fixed_norm_angle(angle_q8 + turn_step_q8);
    else if ((buttons & BTN_RIGHT) && !(buttons & BTN_LEFT))
        angle_q8 = fixed_norm_angle(angle_q8 - turn_step_q8);

    int32_t step_q4 = 0;
    if ((buttons & BTN_UP) && !(buttons & BTN_DOWN))
        step_q4 = move_step_q4;
    else if ((buttons & BTN_DOWN) && !(buttons & BTN_UP))
        step_q4 = -move_step_q4;

    if (step_q4 != 0) {
        int32_t dx, dy;
        fixed_step_dir(angle_q8, step_q4, &dx, &dy);
        (void)fixed_try_move(&px_q, &py_q, dx, dy);
        check_bumps_and_pickups();
        check_goal();
    }

    update_enemies();
    check_death();
}

/* ------------------------------------------------------------------ */
/* Legacy 16-column on-chip renderer (unchanged math; floats remain in */
/* this non-gameplay render path for Step B1).                        */
/* ------------------------------------------------------------------ */

#include <math.h>

#define FOV_DEG   60.0f
#define NUM_COLS  16  /* MUST match client.py's NUM_COLS. */

static void cast_ray(float ox, float oy, float dx, float dy,
                     const uint16_t *candidates, uint16_t num_candidates,
                     float *out_t, uint16_t *out_wall, float *out_s)
{
    float best_t = -1.0f, best_s = 0.0f;
    uint16_t best_i = 0xFFFF;
    uint16_t count = candidates ? num_candidates : WALL_COUNT;
    for (uint16_t c = 0; c < count; c++) {
        uint16_t i = candidates ? candidates[c] : c;
        wall_t w;
        memcpy_P(&w, &walls[i], sizeof(wall_t));
        float bx = w.x2 - w.x1, by = w.y2 - w.y1;
        float denom = dx * by - dy * bx;
        if (denom > -1e-6f && denom < 1e-6f) continue;
        float t = ((w.x1 - ox) * by - (w.y1 - oy) * bx) / denom;
        if (t <= 0.0f) continue;
        float s = ((w.x1 - ox) * dy - (w.y1 - oy) * dx) / denom;
        if (s < 0.0f || s > 1.0f) continue;
        if (best_i == 0xFFFF || t < best_t) {
            best_t = t; best_i = i; best_s = s;
        }
    }
    *out_t = best_t; *out_wall = best_i; *out_s = best_s;
}

static float deg2rad(float d) { return d * 3.14159265f / 180.0f; }

static void send_frame(void)
{
    float px = (float)px_q / (float)COORD_ONE;
    float py = (float)py_q / (float)COORD_ONE;
    float angle_rad = deg2rad((float)angle_q8 / (float)ANGLE_ONE);
    float half_fov = deg2rad(FOV_DEG) / 2.0f;
    float cos_a = cosf(angle_rad), sin_a = sinf(angle_rad);

    /* Precompute once per frame (not once per ray): which walls could
     * possibly be hit by ANY ray this frame. Same two safe rejects and
     * bounded candidate cap as before Step B1. */
    float half_fov_tan_margin = tanf(half_fov * 1.6f);
    #define MAX_CANDIDATES 140
    static uint16_t candidates[MAX_CANDIDATES];
    uint16_t num_candidates = 0;
    for (uint16_t i = 0; i < WALL_COUNT && num_candidates < MAX_CANDIDATES; i++) {
        wall_t w;
        memcpy_P(&w, &walls[i], sizeof(wall_t));
        float fwd1 = (w.x1 - px) * cos_a + (w.y1 - py) * sin_a;
        float fwd2 = (w.x2 - px) * cos_a + (w.y2 - py) * sin_a;
        if (fwd1 <= 0.0f && fwd2 <= 0.0f) continue;

        if (fwd1 > 0.0f && fwd2 > 0.0f) {
            float side1 = -(w.x1 - px) * sin_a + (w.y1 - py) * cos_a;
            float side2 = -(w.x2 - px) * sin_a + (w.y2 - py) * cos_a;
            float r1 = side1 / fwd1, r2 = side2 / fwd2;
            if (r1 > half_fov_tan_margin && r2 > half_fov_tan_margin) continue;
            if (r1 < -half_fov_tan_margin && r2 < -half_fov_tan_margin) continue;
        }
        candidates[num_candidates++] = i;
    }

    uart_puts_P(PSTR("FRAME:"));
    for (uint8_t col = 0; col < NUM_COLS; col++) {
        float ray_ang = angle_rad - half_fov +
                        ((float)col / (NUM_COLS - 1)) * (2.0f * half_fov);
        float dx = cosf(ray_ang), dy = sinf(ray_ang);
        float t, s; uint16_t wall_i;
        cast_ray(px, py, dx, dy, candidates, num_candidates, &t, &wall_i, &s);

        if (wall_i == 0xFFFF) {
            uart_puts_P(PSTR("9999:65535:0"));
        } else {
            float corrected = t * cosf(ray_ang - angle_rad);
            if (corrected < 1.0f) corrected = 1.0f;
            uart_put_u32((uint32_t)(int)corrected);
            uart_putc(':');
            uart_put_u32((uint32_t)wall_i);
            uart_putc(':');
            uart_put_u32((uint32_t)(unsigned)(s * 255.0f));
        }
        if (col + 1 < NUM_COLS) uart_putc(',');
    }
    uart_putc('\n');

    uart_puts_P(PSTR("SPRITES:"));
    float half_fov_tan = tanf(half_fov);
    uint8_t first = 1;
    for (uint16_t i = 0; i < ENEMY_COUNT + ITEM_COUNT; i++) {
        uint8_t is_enemy = i < ENEMY_COUNT;
        uint16_t idx = is_enemy ? i : (i - ENEMY_COUNT);
        if (is_enemy && !bit_get(enemy_alive, idx)) continue;
        if (!is_enemy && !bit_get(item_collected, idx)) continue;

        float ddx, ddy;
        if (is_enemy) {
            ddx = (float)enemy_x_q[idx] / (float)COORD_ONE - px;
            ddy = (float)enemy_y_q[idx] / (float)COORD_ONE - py;
        } else {
            point_t p;
            memcpy_P(&p, &items[idx], sizeof(point_t));
            ddx = p.x - px; ddy = p.y - py;
        }

        float fwd = ddx * cos_a + ddy * sin_a;
        if (fwd <= 1.0f) continue;
        float side = -ddx * sin_a + ddy * cos_a;
        float ratio = side / fwd;
        if (ratio < -half_fov_tan || ratio > half_fov_tan) continue;

        float dist = sqrtf(ddx * ddx + ddy * ddy);
        int col = (int)(((ratio / half_fov_tan) * 0.5f + 0.5f) *
                        (NUM_COLS - 1));

        if (!first) uart_putc(',');
        first = 0;
        uart_putc(is_enemy ? 'E' : 'I');
        uart_put_u32((uint32_t)idx);
        uart_putc(':');
        uart_put_i32((int32_t)col);
        uart_putc(':');
        uart_put_i32((int32_t)dist);
    }
    uart_putc('\n');
}

static void send_state(void)
{
    uart_puts_P(PSTR("STATE:"));
    uart_put_i32(q4_to_unit(px_q));
    uart_putc(',');
    uart_put_i32(q4_to_unit(py_q));
    uart_putc(',');
    uart_put_i32(angle_to_deg(angle_q8));
    uart_putc(',');
    uart_put_u32((uint32_t)kills);
    uart_putc(',');
    uart_put_u32((uint32_t)pickups);
    uart_putc(',');
    uart_put_i32((int32_t)player_health);
    uart_putc('\n');
}

static input_decoder_t input_decoder;
static input_state_t input_state;

int main(void)
{
    uart_init();
    timer1_init();
    uart_flush_boot_noise();

    move_step_q4 = (int16_t)pgm_read_word(
        &MOVE_STEP_Q4_VALUES[get_move_speed_index()]);
    turn_step_q8 = (int16_t)pgm_read_word(
        &TURN_STEP_Q8_VALUES[get_turn_speed_index()]);
    input_state_reset(&input_state);
    input_decoder_reset(&input_decoder);

    for (uint16_t i = 0; i < ENEMY_COUNT; i++) {
        point_t p;
        memcpy_P(&p, &enemies[i], sizeof(point_t));
        enemy_x_q[i] = (int32_t)p.x * COORD_ONE;
        enemy_y_q[i] = (int32_t)p.y * COORD_ONE;
    }
    damage_acc_q8 = 0;

    if (save_exists() && load_requested()) {
        int16_t ipx, ipy, iangle;
        uint8_t health8;
        load_game(&ipx, &ipy, &iangle, &health8, &kills, &pickups,
                  enemy_alive, sizeof(enemy_alive),
                  item_collected, sizeof(item_collected));
        px_q = (int32_t)ipx * COORD_ONE;
        py_q = (int32_t)ipy * COORD_ONE;
        angle_q8 = fixed_norm_angle((int32_t)iangle * ANGLE_ONE);
        player_health = health8;
        clear_load_flag();
        uart_puts_P(PSTR("\n--- E1M1 (loaded save) ---\n"));
    } else {
        memset(enemy_alive, 0xFF, sizeof(enemy_alive));
        memset(item_collected, 0xFF, sizeof(item_collected));
        px_q = (int32_t)START_X * COORD_ONE;
        py_q = (int32_t)START_Y * COORD_ONE;
        angle_q8 = (int32_t)START_ANGLE * ANGLE_ONE;
        player_health = PLAYER_MAX_HEALTH;
        kills = 0;
        pickups = 0;
        uart_puts_P(PSTR("\n--- E1M1 (real geometry, on-chip renderer + combat) ---\n"));
    }
    send_state();

    sim_clock_t sim_clock;
    sim_clock_init(&sim_clock, millis_now());
    uint16_t last_render_ms = (uint16_t)(millis_now() - RENDER_INTERVAL_MS);
    uint8_t render_pending = 1;

    for (;;) {
        uint16_t now = millis_now();

        /* Non-blocking drain of all pending input bytes. */
        uint8_t byte;
        while (uart_rx_pop(&byte)) {
            uint8_t seq, state;
            if (input_decoder_feed(&input_decoder, byte, &seq, &state)) {
                (void)seq;
                input_state_on_frame(&input_state, state, now);
            }
        }
        input_state_tick_timeout(&input_state, now);

        uint8_t state_dirty = 0;
        uint8_t events = input_state_take_events(&input_state);
        if (events & BTN_FIRE) {
            do_fire();
            state_dirty = 1;
        }
        if (events & BTN_USE) {
            do_use();
            state_dirty = 1;
        }

        /* Rational 35 Hz clock: exact average period 1000/35 ms, bounded
         * catch-up, no unbounded backlog after a slow render. */
        uint8_t ticks_this_loop = sim_clock_advance(&sim_clock, now,
                                                    MAX_CATCHUP_TICKS);
        for (uint8_t t = 0; t < ticks_this_loop; t++) {
            simulate_tick(input_state.held);
        }

        if (ticks_this_loop != 0 || state_dirty) send_state();

        uint16_t render_now = millis_now();
        if ((render_pending || ticks_this_loop != 0 || state_dirty) &&
            (uint16_t)(render_now - last_render_ms) >= RENDER_INTERVAL_MS) {
            render_pending = 0;
            last_render_ms = render_now;
            send_frame();
        }
    }
}
