/* imx_rt.h
 *
 * Support routines for the i.MX RT HAL, kept free of NXP MCUXpresso SDK
 * dependencies so they can be exercised directly in the host unit tests.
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
#ifndef IMX_RT_H
#define IMX_RT_H

#include <stdint.h>

/* Flash is memory mapped, so after a program/erase, the affected range must
 * be invalidated in the data cache to ensure coherency. The cache line size
 * is 32 bytes, so both the address and length passed to
 * DCACHE_InvalidateByRange() must be 32-byte aligned: the address is rounded
 * down, and the length is rounded up by the same down-alignment offset plus
 * "len", so that the invalidated range always fully covers
 * [address, address + len). */
static inline void hal_flash_cache_align_range(uint32_t address, uint32_t len,
        uint32_t *aligned_address, uint32_t *aligned_len)
{
    uint32_t start = address - (address % 32);
    uint32_t unaligned_len = len + (address - start);

    *aligned_address = start;
    *aligned_len = unaligned_len + ((32 - (unaligned_len % 32)) % 32);
}

#define IMX_RT_ERASE_BLOCK_SIZE 0x10000UL

/* Returns 1 if [start, start + len) can be erased in 64 KB blocks with the
 * FlexSPI LUT sequence "block_seq" in place of "sector_seq": the range is made
 * of whole blocks, and the first word of the sequences, a command and the
 * address, differs in the opcode only. This excludes an empty sequence. */
static inline __attribute__((always_inline)) int hal_flash_use_block_erase(
        const uint32_t *sector_seq, const uint32_t *block_seq,
        uint32_t sector_size, uint32_t block_size, uint32_t start, uint32_t len)
{
    if (block_size != IMX_RT_ERASE_BLOCK_SIZE || sector_size >= block_size)
        return 0;
    if (len == 0 || ((start | len) % IMX_RT_ERASE_BLOCK_SIZE) != 0)
        return 0;
    return block_seq[0] != sector_seq[0] &&
        ((block_seq[0] ^ sector_seq[0]) & ~0xFFUL) == 0;
}

#endif /* IMX_RT_H */
