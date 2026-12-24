/* mpfs250_amp.h
 *
 * Overlap checks for the memory of the PolarFire SoC AMP hart's image.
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

#ifndef MPFS250_AMP_H
#define MPFS250_AMP_H

#include <stdint.h>

/* The windows through which the MSS reaches DDR, each from DDR offset 0, as
 * HSS sets up the SEG registers (and mpfs_pdma_memcpy() assumes): cached,
 * non-cached and non-cached write-combining, 32-bit and 64-bit. A design with
 * other SEG offsets is not covered. */
#define MPFS_DDR_NUM_WINDOWS    6
static const uint64_t mpfs_ddr_window_base[MPFS_DDR_NUM_WINDOWS] = {
    0x80000000ULL, 0xC0000000ULL, 0xD0000000ULL,
    0x1000000000ULL, 0x1400000000ULL, 0x1800000000ULL
};
static const uint64_t mpfs_ddr_window_size[MPFS_DDR_NUM_WINDOWS] = {
    0x40000000ULL, 0x10000000ULL, 0x10000000ULL,
    0x400000000ULL, 0x400000000ULL, 0x400000000ULL
};
#define MPFS_DDR_NO_OFFSET      (~0ULL)

/* Index of the window holding `addr`, or -1. */
static inline int mpfs_ddr_window(uint64_t addr)
{
    int i;

    for (i = 0; i < MPFS_DDR_NUM_WINDOWS; i++) {
        if (addr >= mpfs_ddr_window_base[i] &&
                addr - mpfs_ddr_window_base[i] < mpfs_ddr_window_size[i]) {
            return i;
        }
    }
    return -1;
}

/* DDR offset of `addr`, or MPFS_DDR_NO_OFFSET if no window holds it. */
static inline uint64_t mpfs_ddr_offset(uint64_t addr)
{
    int i = mpfs_ddr_window(addr);

    if (i < 0) {
        return MPFS_DDR_NO_OFFSET;
    }
    return addr - mpfs_ddr_window_base[i];
}

/* Address of DDR offset `off` through window `i`, or 0 if it is past the
 * window. */
static inline uint64_t mpfs_ddr_window_addr(int i, uint64_t off)
{
    if (off >= mpfs_ddr_window_size[i]) {
        return 0;
    }
    return mpfs_ddr_window_base[i] + off;
}

/* Nonzero if [start, start + len) reaches the DDR of [base, base + size)
 * through any window. [base, base + size) must lie in one window. */
static inline int mpfs_ddr_overlaps(uint64_t start, uint64_t len,
    uint64_t base, uint64_t size)
{
    uint64_t b_off, s_off, chunk, next;
    int i;

    if (len == 0 || size == 0) {
        return 0;
    }
    if (start < base + size && base < start + len) {
        return 1;
    }
    b_off = mpfs_ddr_offset(base);
    if (b_off == MPFS_DDR_NO_OFFSET) {
        return 0;
    }
    /* The DDR offset restarts at each window, so walk the range window by
     * window. */
    while (len > 0) {
        i = mpfs_ddr_window(start);
        if (i < 0) {
            next = 0;
            for (i = 0; i < MPFS_DDR_NUM_WINDOWS; i++) {
                if (mpfs_ddr_window_base[i] > start &&
                        (next == 0 || mpfs_ddr_window_base[i] < next)) {
                    next = mpfs_ddr_window_base[i];
                }
            }
            if (next == 0 || next - start >= len) {
                return 0;
            }
            len -= next - start;
            start = next;
            continue;
        }
        s_off = start - mpfs_ddr_window_base[i];
        chunk = mpfs_ddr_window_size[i] - s_off;
        if (chunk > len) {
            chunk = len;
        }
        if (s_off < b_off + size && b_off < s_off + chunk) {
            return 1;
        }
        start += chunk;
        len -= chunk;
    }
    return 0;
}

/* The lowest address above `addr` where the DDR at `base` appears in any
 * window, or 0 if none: a write running up from `addr` must stop there. */
static inline uint64_t mpfs_ddr_next_start(uint64_t addr, uint64_t base)
{
    uint64_t off = mpfs_ddr_offset(base);
    uint64_t next = (base > addr) ? base : 0;
    uint64_t a;
    int i;

    if (off == MPFS_DDR_NO_OFFSET) {
        return next;
    }
    for (i = 0; i < MPFS_DDR_NUM_WINDOWS; i++) {
        a = mpfs_ddr_window_addr(i, off);
        if (a > addr && (next == 0 || a < next)) {
            next = a;
        }
    }
    return next;
}

/* The part of DDR [off, off + size) that window `i` shows when its SEG register
 * holds `seg`.  ADDRESS_OFFSET is a signed 15-bit count of 16 MB added to the
 * address; zero leaves the window unmapped.  Returns 0 if none of it shows. */
static inline int mpfs_ddr_seg_window(int i, uint32_t seg, uint64_t off,
    uint64_t size, uint64_t *base, uint64_t *len)
{
    int64_t shift = (int64_t)(seg & 0x7FFFU);
    int64_t lo, hi;
    int64_t w_lo = (int64_t)mpfs_ddr_window_base[i];
    int64_t w_hi = w_lo + (int64_t)mpfs_ddr_window_size[i];

    if (shift == 0) {
        return 0;
    }
    if (shift >= 0x4000) {
        shift -= 0x8000;
    }
    lo = (int64_t)off - shift * 0x1000000;
    hi = lo + (int64_t)size;
    if (lo < w_lo) {
        lo = w_lo;
    }
    if (hi > w_hi) {
        hi = w_hi;
    }
    if (lo >= hi) {
        return 0;
    }
    *base = (uint64_t)lo;
    *len = (uint64_t)(hi - lo);
    return 1;
}

#endif /* MPFS250_AMP_H */
