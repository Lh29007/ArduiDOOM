/* doom-avr is an artfical project
 * Copyright (C) 2026 Talha Berk Arslan
 * SPDX-License-Identifier: AGPL-3.0-or-later
 * See LICENSE for the full license text.
 */

/* Step B1 gameplay math in fixed point.
 *
 * Coordinates are signed Q4.4 (1 map unit == 16 internal units), which is
 * enough sub-unit resolution for 35 Hz movement while keeping every
 * collision product safely inside int32_t (E1M1 walls are at most 832
 * units wide and the playable map spans under 5000 units). Angles are
 * unsigned Q8.8 degrees (256 steps per degree, wrapped at 360 degrees).
 * Trig uses the PROGMEM Q15 table in trig_lut.h; no float/double calls are
 * made from the simulation path.
 *
 * Header-only and free of AVR-only register access so host-side tests can
 * compile the exact same movement/collision code with gcc.
 */
#ifndef DOOM_AVR_GAME_FIXED_H
#define DOOM_AVR_GAME_FIXED_H

#include <avr/pgmspace.h>
#include <stdint.h>
#include "map_data.h"
#include "trig_lut.h"

#define COORD_SHIFT        4
#define COORD_ONE          (1 << COORD_SHIFT)
#define ANGLE_SHIFT        8
#define ANGLE_ONE          (1 << ANGLE_SHIFT)
#define FULL_TURN_Q8       (360L * ANGLE_ONE)

#define PLAYER_RADIUS_UNITS 16
#define BUMP_RADIUS_UNITS   40
#define PICKUP_RADIUS_UNITS 32
#define SIGHT_RADIUS_UNITS  700
#define ATTACK_RADIUS_UNITS 48
#define GOAL_RADIUS_UNITS   GOAL_RADIUS

/* Option presets converted from the legacy per-input values at the old
 * 140 ms host repeat rate into per-35-Hz-tick values:
 *   move Q4: 20/32/46 units per 140ms  -> 65/104/150 Q4 per tick
 *   turn Q8: 10/15/22 degrees per 140ms -> 522/784/1149 Q8-deg per tick */
#define MOVE_STEP_Q4_VALUES_COUNT 3
static const int16_t MOVE_STEP_Q4_VALUES[MOVE_STEP_Q4_VALUES_COUNT] PROGMEM = {65, 104, 150};
static const int16_t TURN_STEP_Q8_VALUES[MOVE_STEP_Q4_VALUES_COUNT] PROGMEM = {522, 784, 1149};

/* Enemy chase speed: legacy 12 units per processed input at 140 ms,
 * converted to Q4 per 35 Hz tick (12 * 16 * 1000 / (35 * 140) = 39.18). */
#define ENEMY_MOVE_STEP_Q4 39

/* Damage: legacy 8 health per processed input at 140 ms becomes 418 Q8
 * health per 35 Hz tick (8 * 256 * 1000 / (35 * 140) = 417.96). */
#define DAMAGE_PER_TICK_Q8 418

/* 5 degree hitscan half-cone tangent in Q12: round(tan(5deg)*4096). */
#define HITSCAN_HALF_ANGLE_TAN_Q12 358

static inline int32_t fixed_norm_angle(int32_t angle_q8)
{
    while (angle_q8 >= FULL_TURN_Q8) angle_q8 -= FULL_TURN_Q8;
    while (angle_q8 < 0) angle_q8 += FULL_TURN_Q8;
    return angle_q8;
}

/* Q15 sin with linear interpolation between adjacent whole degrees. */
static inline int32_t fixed_sin_q15(int32_t angle_q8)
{
    angle_q8 = fixed_norm_angle(angle_q8);
    uint16_t deg = (uint16_t)(angle_q8 >> ANGLE_SHIFT);
    uint8_t frac = (uint8_t)(angle_q8 & (ANGLE_ONE - 1));
    int16_t s0 = (int16_t)pgm_read_word(&trig_sin_q15[deg]);
    uint16_t next = (uint16_t)(deg + 1 == 360 ? 0 : deg + 1);
    int16_t s1 = (int16_t)pgm_read_word(&trig_sin_q15[next]);
    int32_t delta = (int32_t)s1 - (int32_t)s0;
    return (int32_t)s0 + ((delta * (int32_t)frac) >> ANGLE_SHIFT);
}

static inline int32_t fixed_cos_q15(int32_t angle_q8)
{
    return fixed_sin_q15(fixed_norm_angle(angle_q8 + 90L * ANGLE_ONE));
}

/* Multiply two Q15 values, rounding to nearest instead of truncating. */
static inline int32_t fixed_mul_q15(int32_t a, int32_t b)
{
    int32_t p = a * b;
    return (p + (1L << 14)) >> 15;
}

/* Convert a distance step in Q4 along angle_q8 into Q4 dx/dy. */
static inline void fixed_step_dir(int32_t angle_q8, int32_t step_q4,
                                  int32_t *out_dx, int32_t *out_dy)
{
    *out_dx = fixed_mul_q15(fixed_cos_q15(angle_q8), step_q4);
    *out_dy = fixed_mul_q15(fixed_sin_q15(angle_q8), step_q4);
}

/* Point-to-wall-segment collision in Q4, matching the old float test:
 * true if the point is strictly closer than PLAYER_RADIUS_UNITS to any
 * wall segment. Uses int32 products for early/endpoint tests and one
 * uint64 squared comparison for the perpendicular middle segment case. */
static inline uint8_t fixed_collides(int32_t xq, int32_t yq)
{
    const int32_t R = PLAYER_RADIUS_UNITS * COORD_ONE;
    const uint32_t R2 = (uint32_t)R * (uint32_t)R;

    for (uint16_t i = 0; i < WALL_COUNT; i++) {
        wall_t w;
        memcpy_P(&w, &walls[i], sizeof(wall_t));

        int32_t x1 = (int32_t)w.x1 * COORD_ONE;
        int32_t y1 = (int32_t)w.y1 * COORD_ONE;
        int32_t x2 = (int32_t)w.x2 * COORD_ONE;
        int32_t y2 = (int32_t)w.y2 * COORD_ONE;

        int32_t minx = x1 < x2 ? x1 : x2;
        int32_t maxx = x1 > x2 ? x1 : x2;
        int32_t miny = y1 < y2 ? y1 : y2;
        int32_t maxy = y1 > y2 ? y1 : y2;
        if (xq < minx - R || xq > maxx + R ||
            yq < miny - R || yq > maxy + R)
            continue;

        int32_t dx = x2 - x1;
        int32_t dy = y2 - y1;
        int32_t ax = xq - x1;
        int32_t ay = yq - y1;
        int32_t len2 = dx * dx + dy * dy;

        if (len2 == 0) {
            uint32_t d2 = (uint32_t)(ax * ax) + (uint32_t)(ay * ay);
            if (d2 < R2) return 1;
            continue;
        }

        int32_t dot = ax * dx + ay * dy;
        if (dot <= 0) {
            uint32_t d2 = (uint32_t)(ax * ax) + (uint32_t)(ay * ay);
            if (d2 < R2) return 1;
            continue;
        }
        if (dot >= len2) {
            int32_t bx = xq - x2;
            int32_t by = yq - y2;
            uint32_t d2 = (uint32_t)(bx * bx) + (uint32_t)(by * by);
            if (d2 < R2) return 1;
            continue;
        }

        int32_t cross = ax * dy - ay * dx;
        uint32_t ac = cross < 0 ? (uint32_t)(-cross) : (uint32_t)cross;
        uint64_t lhs = (uint64_t)ac * (uint64_t)ac;
        uint64_t rhs = (uint64_t)R2 * (uint64_t)(uint32_t)len2;
        if (lhs < rhs) return 1;
    }
    return 0;
}

/* Try to move by (dx,dy) Q4 with the existing axis-separated wall slide.
 * Returns 1 if the position changed at all. */
static inline uint8_t fixed_try_move(int32_t *px, int32_t *py,
                                     int32_t dx, int32_t dy)
{
    int32_t nx = *px + dx;
    int32_t ny = *py + dy;
    if (!fixed_collides(nx, ny)) {
        *px = nx; *py = ny;
        return (dx != 0 || dy != 0);
    }
    if (!fixed_collides(nx, *py)) {
        *px = nx;
        return (dx != 0);
    }
    if (!fixed_collides(*px, ny)) {
        *py = ny;
        return (dy != 0);
    }
    return 0;
}

/* Non-recursive integer square root (floor). */
static inline uint32_t fixed_isqrt32(uint32_t n)
{
    uint32_t res = 0;
    uint32_t bit = 1UL << 30;
    while (bit > n) bit >>= 2;
    while (bit) {
        if (n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

/* Strict distance check with early out so squared coordinates stay in 32
 * bits even for far-apart map objects. */
static inline uint8_t fixed_within_radius(int32_t ax, int32_t ay,
                                          int32_t bx, int32_t by,
                                          int32_t radius_units)
{
    int32_t r = radius_units * COORD_ONE;
    int32_t dx = ax - bx;
    int32_t dy = ay - by;
    if (dx < -r || dx > r || dy < -r || dy > r) return 0;
    uint32_t r2 = (uint32_t)r * (uint32_t)r;
    return ((uint32_t)(dx * dx) + (uint32_t)(dy * dy)) < r2;
}

/* Fixed-point hitscan wall raycast in Q4 coordinates along a Q12 unit
 * direction (ux,uy). Returns wall index (0xFFFF = none) and distance in
 * Q4 units. Mirrors the old float cast_ray's t/s intersection formulas. */
static inline uint16_t fixed_fire_cast_wall_q4(int32_t ox, int32_t oy,
                                               int32_t ux, int32_t uy,
                                               int32_t *out_dist_q4)
{
    int32_t best_dist = 0;
    uint16_t best_i = 0xFFFF;

    for (uint16_t i = 0; i < WALL_COUNT; i++) {
        wall_t w;
        memcpy_P(&w, &walls[i], sizeof(wall_t));
        int32_t x1 = (int32_t)w.x1 * COORD_ONE;
        int32_t y1 = (int32_t)w.y1 * COORD_ONE;
        int32_t x2 = (int32_t)w.x2 * COORD_ONE;
        int32_t y2 = (int32_t)w.y2 * COORD_ONE;

        int32_t bx = x2 - x1;
        int32_t by = y2 - y1;
        int32_t denom = ux * by - uy * bx;
        if (denom == 0) continue;

        int32_t ax = x1 - ox;
        int32_t ay = y1 - oy;
        int32_t num = ax * by - ay * bx;
        if (num == 0 || ((num > 0) != (denom > 0))) continue;

        int32_t s_num = ax * uy - ay * ux;
        if (denom > 0) {
            if (s_num < 0 || s_num > denom) continue;
        } else {
            if (s_num > 0 || s_num < denom) continue;
        }

        /* Distance in Q4: P_q4 + tau*(U_q12) reaches A_q4; |U_q12| is
         * 4096 per map unit, so distance_q4 = round(num/denom * 4096).
         * Compute positive fixed ratio with 32-bit shift/subtract long
         * division to avoid int64 libgcc calls on every wall. num and
         * denom fit int32 for E1M1's bounds (max |num| ~7.2e8, max
         * |denom| ~1.1e8). */
        uint32_t un = num < 0 ? (uint32_t)(-num) : (uint32_t)num;
        uint32_t ud = denom < 0 ? (uint32_t)(-denom) : (uint32_t)denom;
        /* Any in-map hit is far closer than whole=32 (8192 map units
         * = 131072 Q4); reject near-parallel huge-t hits immediately so
         * the integer whole-part loop always stays tiny/bounded. */
        if (un > ud * 32u) continue;
        uint32_t whole = 0;
        while (un >= ud) { un -= ud; whole++; }
        uint32_t frac = 0;
        for (uint8_t bit = 0; bit < 12; bit++) {
            un <<= 1;
            frac <<= 1;
            if (un >= ud) { un -= ud; frac |= 1u; }
        }
        int32_t dist = (int32_t)(whole * 4096u + frac);
        if (dist <= 0) continue;
        if (best_i == 0xFFFF || dist < best_dist) {
            best_dist = dist;
            best_i = i;
        }
    }
    *out_dist_q4 = best_dist;
    return best_i;
}

/* True if the enemy offset (ex,ey) in Q4 lies in front of the Q12 view
 * direction and inside the 5-degree half-angle hitscan cone. */
static inline uint8_t fixed_in_hitscan_cone(int32_t ex, int32_t ey,
                                            int32_t ux, int32_t uy)
{
    int32_t fwd = ex * ux + ey * uy;
    if (fwd <= 0) return 0;
    int32_t side = -ex * uy + ey * ux;
    int64_t abs_side = side < 0 ? -(int64_t)side : (int64_t)side;
    if (abs_side * 4096 >
        (int64_t)fwd * HITSCAN_HALF_ANGLE_TAN_Q12)
        return 0;
    return 1;
}

#endif /* DOOM_AVR_GAME_FIXED_H */
