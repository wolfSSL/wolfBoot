/* riscv_pmp.h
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
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA
 */

/* Physical memory protection list for the M-mode to S-mode hand-off. */

#ifndef RISCV_PMP_H
#define RISCV_PMP_H

#include <stdint.h>

#define RISCV_PMP_ENTRIES       16
#define RISCV_PMP_CFG_REGS      2       /* RV64: pmpcfg0 and pmpcfg2 */
#define RISCV_PMP_NAPOT_DENY    0x18UL  /* A=NAPOT, no access, not locked */
#define RISCV_PMP_NAPOT_RWX     0x1FUL
#define RISCV_PMP_R             0x01U

typedef struct {
    uint64_t base;
    uint64_t size;
    unsigned int perm;  /* R/W/X bits S-mode keeps, 0 for none */
} riscv_pmp_region_t;

/* Regions S-mode has only `perm` access to; base and size in multiples of 8.
 * An exception is listed before the region it is in.  Fills at most `max` entries of `r`, returns the count or a
 * negative value on error.  Weak default: none. */
int hal_smode_pmp_regions(riscv_pmp_region_t *r, int max);

/* 0 if the hand-off can program every region.  A HAL that releases another
 * hart into S-mode checks this first, while it can still stop the boot. */
int riscv_smode_pmp_check(void);

/* Build the register values: the entries for each region, more than one where
 * it is not a naturally aligned power of two, then S-mode access to the rest.
 * The lowest-numbered match wins.  Returns the entries used, or -1. */
static inline int riscv_pmp_build(const riscv_pmp_region_t *r, int n,
    uint64_t *addr, uint64_t *cfg)
{
    uint64_t base, size, chunk;
    int used = 0;
    int i;

    for (i = 0; i < RISCV_PMP_ENTRIES; i++) {
        addr[i] = 0;
    }
    for (i = 0; i < RISCV_PMP_CFG_REGS; i++) {
        cfg[i] = 0;
    }
    for (i = 0; i < n; i++) {
        base = r[i].base;
        size = r[i].size;
        if (size == 0 || ((base | size) & 7U) != 0 || base + size < base) {
            return -1;
        }
        while (size > 0) {
            chunk = (uint64_t)1 << 55;
            while (chunk > size || (base & (chunk - 1)) != 0) {
                chunk >>= 1;
            }
            if (used >= RISCV_PMP_ENTRIES - 1) {
                return -1;
            }
            addr[used] = (base >> 2) | ((chunk >> 3) - 1);
            cfg[used / 8] |= (uint64_t)(RISCV_PMP_NAPOT_DENY | r[i].perm) <<
                ((used % 8) * 8);
            used++;
            base += chunk;
            size -= chunk;
        }
    }
    addr[used] = ~(uint64_t)0;
    cfg[used / 8] |= (uint64_t)RISCV_PMP_NAPOT_RWX << ((used % 8) * 8);
    return used + 1;
}

#endif /* RISCV_PMP_H */
