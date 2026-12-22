/* doom-avr is an artfical project
 * Copyright (C) 2026 Talha Berk Arslan
 * SPDX-License-Identifier: AGPL-3.0-or-later
 * See LICENSE for the full license text.
 */

/* Fixed 35 Hz simulation clock with rational period and bounded catch-up.
 * Pure integer header (host-testable, no AVR dependencies).
 *
 * The accumulator is in units of ms*Hz (threshold 1000), so a 1000/35 ms
 * period is represented exactly over time with no cumulative rounding
 * drift. If a slow renderer leaves more than max_ticks pending, excess
 * whole ticks are dropped (acc %= 1000) instead of building an unbounded
 * spiral backlog; the fractional phase is preserved.
 */
#ifndef DOOM_AVR_SIM_CLOCK_H
#define DOOM_AVR_SIM_CLOCK_H

#include <stdint.h>

#define SIM_TICK_RATE_HZ 35u
#define SIM_CLOCK_THRESHOLD 1000u

typedef struct {
    uint32_t acc;
    uint16_t last_ms;
} sim_clock_t;

static inline void sim_clock_init(sim_clock_t *c, uint16_t now_ms)
{
    c->acc = 0;
    c->last_ms = now_ms;
}

static inline uint8_t sim_clock_advance(sim_clock_t *c, uint16_t now_ms,
                                        uint8_t max_ticks)
{
    uint16_t elapsed = (uint16_t)(now_ms - c->last_ms);
    c->last_ms = now_ms;
    c->acc += (uint32_t)elapsed * SIM_TICK_RATE_HZ;

    uint8_t ticks = 0;
    while (c->acc >= SIM_CLOCK_THRESHOLD && ticks < max_ticks) {
        c->acc -= SIM_CLOCK_THRESHOLD;
        ticks++;
    }
    if (c->acc >= SIM_CLOCK_THRESHOLD) {
        c->acc %= SIM_CLOCK_THRESHOLD;
    }
    return ticks;
}

#endif /* DOOM_AVR_SIM_CLOCK_H */
