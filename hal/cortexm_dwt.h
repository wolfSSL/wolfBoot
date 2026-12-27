/* cortexm_dwt.h
 *
 * DWT cycle counter for ARMv7-M and ARMv8-M mainline cores.
 *
 * Copyright (C) 2026 wolfSSL Inc.
 *
 * This file is part of wolfBoot.
 *
 * wolfBoot is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * wolfBoot is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
 */

#ifndef CORTEXM_DWT_H
#define CORTEXM_DWT_H

#include <stdint.h>

#define DEMCR_TRCENA        (1UL << 24)
#define DWT_CTRL_CYCCNTENA  (1UL << 0)

/* A host unit test may define the registers as mocks before this header */
#ifndef DWT_CYCCNT
#define DEMCR               (*(volatile uint32_t *)(0xE000EDFCUL))
#define DWT_CTRL            (*(volatile uint32_t *)(0xE0001000UL))
#define DWT_CYCCNT          (*(volatile uint32_t *)(0xE0001004UL))
#endif

/* DWT_CTRL survives a system reset but DEMCR.TRCENA does not, so CYCCNTENA
 * alone does not mean the counter runs. A counter already running is not
 * restarted, so a second caller cannot reset one someone else is extending. */
static inline void dwt_init(void)
{
    DEMCR |= DEMCR_TRCENA;
    if ((DWT_CTRL & DWT_CTRL_CYCCNTENA) == 0UL) {
        DWT_CYCCNT = 0;
        DWT_CTRL |= DWT_CTRL_CYCCNTENA;
    }
}

/* Cycles since the first call, extended to 64 bits. CYCCNT wraps every 2^32
 * cycles (about 21 s at 200 MHz), so callers must read more often than that.
 * The state is per translation unit: call it from one file only. */
static inline uint64_t dwt_cycles(void)
{
    static uint32_t last;
    static uint64_t cycles;
    static int started;
    uint32_t now;

    if (!started) {
        dwt_init();
        last = DWT_CYCCNT;
        started = 1;
    }
    now = DWT_CYCCNT;
    cycles += (uint32_t)(now - last);
    last = now;
    return cycles;
}

#endif /* CORTEXM_DWT_H */
