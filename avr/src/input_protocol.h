/* doom-avr is an artfical project
 * Copyright (C) 2026 Talha Berk Arslan
 * SPDX-License-Identifier: AGPL-3.0-or-later
 * See LICENSE for the full license text.
 */

/* Step B1 compact 4-byte input-state protocol for LEVEL1 (115200 8N1).
 *
 * Frame: [0] = 0xA5 sync
 *        [1] = sequence number (diagnostic only; every frame is a full
 *              snapshot of held state so a lost frame needs no replay)
 *        [2] = state bits:
 *                bit 0 UP    (Arrow Up    -- move forward)
 *                bit 1 DOWN  (Arrow Down  -- move backward)
 *                bit 2 LEFT  (Arrow Left  -- turn left)
 *                bit 3 RIGHT (Arrow Right -- turn right)
 *                bit 4 FIRE  held (Space)
 *                bit 5 USE   held (Enter)
 *                bit 6 FIRE  press toggle (flips once per Space press)
 *                bit 7 USE   press toggle (flips once per Enter press)
 *        [3] = CRC-8 (poly 0x07, init 0) over bytes [1] and [2]
 *
 * Toggles plus held rising edges make one-shot actions survive a lost
 * packet: the host repeats the same toggle on subsequent snapshots, so
 * the first delivered snapshot after the press detects the change once.
 * Holding the key does not flip the toggle again. All input expires
 * after INPUT_TIMEOUT_MS without a valid frame, releasing held state.
 *
 * The decoder is a resynchronizing byte-state machine: truncated frames
 * and corrupt frames leave it scanning for the next 0xA5 sync without
 * blocking and without needing any external buffering.
 */
#ifndef DOOM_AVR_INPUT_PROTOCOL_H
#define DOOM_AVR_INPUT_PROTOCOL_H

#include <stdint.h>
#include <stdbool.h>

#define INPUT_FRAME_SYNC   0xA5u
#define INPUT_FRAME_SIZE   4u
#define INPUT_TIMEOUT_MS   200u

#define BTN_UP             0x01u
#define BTN_DOWN           0x02u
#define BTN_LEFT           0x04u
#define BTN_RIGHT          0x08u
#define BTN_FIRE           0x10u
#define BTN_USE            0x20u
#define BTN_FIRE_TOGGLE    0x40u
#define BTN_USE_TOGGLE     0x80u
#define BTN_MOVE_MASK      (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT)
#define BTN_HELD_MASK      (BTN_MOVE_MASK | BTN_FIRE | BTN_USE)

typedef struct {
    uint8_t buf[INPUT_FRAME_SIZE];
    uint8_t len;
} input_decoder_t;

typedef struct {
    uint8_t held;              /* current held buttons (bits 0..5) */
    uint8_t prev_held;         /* last received held state / rising edge */
    uint8_t last_fire_toggle;
    uint8_t last_use_toggle;
    uint8_t events;            /* latched one-shot BTN_FIRE/BTN_USE */
    uint16_t last_packet_ms;
    uint8_t has_packet;
} input_state_t;

static inline uint8_t input_crc8_update(uint8_t crc, uint8_t data)
{
    crc ^= data;
    for (uint8_t i = 0; i < 8; i++) {
        if (crc & 0x80u)
            crc = (uint8_t)((crc << 1) ^ 0x07u);
        else
            crc = (uint8_t)(crc << 1);
    }
    return crc;
}

static inline uint8_t input_crc8_frame(uint8_t seq, uint8_t state)
{
    uint8_t crc = input_crc8_update(0, seq);
    crc = input_crc8_update(crc, state);
    return crc;
}

static inline void input_frame_build(uint8_t out[INPUT_FRAME_SIZE],
                                     uint8_t seq, uint8_t state)
{
    out[0] = INPUT_FRAME_SYNC;
    out[1] = seq;
    out[2] = state;
    out[3] = input_crc8_frame(seq, state);
}

static inline void input_decoder_reset(input_decoder_t *d)
{
    d->len = 0;
}

/* Feed one byte. Returns true when a complete CRC-valid frame is decoded
 * and writes seq/state; otherwise returns false. Never blocks. */
static inline bool input_decoder_feed(input_decoder_t *d, uint8_t byte,
                                      uint8_t *out_seq, uint8_t *out_state)
{
    if (d->len == 0) {
        if (byte == INPUT_FRAME_SYNC) d->buf[d->len++] = byte;
        return false;
    }

    d->buf[d->len++] = byte;
    if (d->len < INPUT_FRAME_SIZE) return false;

    if (input_crc8_frame(d->buf[1], d->buf[2]) == d->buf[3]) {
        *out_seq = d->buf[1];
        *out_state = d->buf[2];
        d->len = 0;
        return true;
    }

    /* Invalid frame (corrupt or truncated). Keep any later sync byte
     * already captured so the next complete frame can still lock on. */
    uint8_t start = 1;
    while (start < INPUT_FRAME_SIZE && d->buf[start] != INPUT_FRAME_SYNC)
        start++;
    if (start < INPUT_FRAME_SIZE) {
        uint8_t n = (uint8_t)(INPUT_FRAME_SIZE - start);
        for (uint8_t i = 0; i < n; i++) d->buf[i] = d->buf[start + i];
        d->len = n;
    } else {
        d->len = 0;
    }
    return false;
}

static inline void input_state_reset(input_state_t *s)
{
    s->held = 0;
    s->prev_held = 0;
    s->last_fire_toggle = 0;
    s->last_use_toggle = 0;
    s->events = 0;
    s->last_packet_ms = 0;
    s->has_packet = 0;
}

static inline void input_state_on_frame(input_state_t *s, uint8_t state,
                                        uint16_t now_ms)
{
    uint8_t held = state & BTN_HELD_MASK;
    uint8_t fire_toggle = (state & BTN_FIRE_TOGGLE) ? 1u : 0u;
    uint8_t use_toggle = (state & BTN_USE_TOGGLE) ? 1u : 0u;

    /* Toggle comparison is kept across the 200 ms timeout too: if a quick
     * press happened while packets were missing (held bit already back to
     * 0 on the first frame after reconnect), the changed toggle still
     * fires the one-shot action exactly once. */
    if (fire_toggle != s->last_fire_toggle) s->events |= BTN_FIRE;
    if (use_toggle != s->last_use_toggle) s->events |= BTN_USE;
    s->last_fire_toggle = fire_toggle;
    s->last_use_toggle = use_toggle;

    /* Fallback rising-edge detection on the held bits. This also makes
     * the very first frame after boot/timeout able to fire/use. */
    uint8_t rising = (uint8_t)(held & (uint8_t)~s->prev_held &
                               (BTN_FIRE | BTN_USE));
    s->events |= rising;

    s->held = held;
    s->prev_held = held;
    s->last_packet_ms = now_ms;
    s->has_packet = 1;
}

/* Call once per main-loop pass with a millisecond timestamp. Releases all
 * held inputs after INPUT_TIMEOUT_MS with no valid frame. */
static inline void input_state_tick_timeout(input_state_t *s, uint16_t now_ms)
{
    if (s->has_packet &&
        (uint16_t)(now_ms - s->last_packet_ms) >= INPUT_TIMEOUT_MS) {
        s->held = 0;
        s->prev_held = 0;
        s->events = 0;
        s->has_packet = 0;
    }
}

static inline uint8_t input_state_take_events(input_state_t *s)
{
    uint8_t ev = s->events;
    s->events = 0;
    return ev;
}

#endif /* DOOM_AVR_INPUT_PROTOCOL_H */
