/* fdt_pack.c
 *
 * Packed copy of a flattened device tree, for measuring a DTB that the
 * platform firmware owns. The copy holds only the header, the memory
 * reservation map (with its terminator), the structure block and the
 * strings block, laid out back to back with the header offsets and
 * totalsize rewritten to match: the same bytes libfdt's fdt_pack()
 * produces. Free space and gaps in the source, which may hold
 * uninitialized memory, never reach the copy.
 *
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

#include "fdt.h"
#include "string.h"
#include <stdint.h>

static uint32_t fdt_pack_get32(const uint8_t* p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void fdt_pack_put32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* As libfdt: the map ends at the first entry with a zero size. */
static int fdt_pack_rsv_is_end(const uint8_t* e)
{
    uint32_t i;
    for (i = 8; i < (uint32_t)FDT_RSV_ENTRY_SIZE; i++) {
        if (e[i] != 0) {
            return 0;
        }
    }
    return 1;
}

int fdt_pack_copy(const uint8_t* src, uint32_t src_len, uint8_t* dst,
    uint32_t dst_len)
{
    uint32_t totalsize, off_struct, off_strings, off_rsv;
    uint32_t size_struct, size_strings, rsv_size, packed;
    uint32_t version, last_comp, new_struct, new_strings;

    if (src == NULL || src_len < (uint32_t)FDT_HEADER_SIZE) {
        return -FDT_ERR_BADARG;
    }
    if (fdt_pack_get32(src) != FDT_MAGIC) {
        return -FDT_ERR_BADMAGIC;
    }
    version = fdt_pack_get32(src + FDT_H_VERSION);
    last_comp = fdt_pack_get32(src + FDT_H_LAST_COMP);
    if (version < FDT_SUPPORTED_VERSION ||
        last_comp > FDT_SUPPORTED_VERSION || version < last_comp) {
        return -FDT_ERR_BADVERSION;
    }
    totalsize    = fdt_pack_get32(src + FDT_H_TOTALSIZE);
    off_struct   = fdt_pack_get32(src + FDT_H_OFF_STRUCT);
    off_strings  = fdt_pack_get32(src + FDT_H_OFF_STRINGS);
    off_rsv      = fdt_pack_get32(src + FDT_H_OFF_RSVMAP);
    size_strings = fdt_pack_get32(src + FDT_H_SIZE_STRINGS);
    size_struct  = fdt_pack_get32(src + FDT_H_SIZE_STRUCT);

    if (totalsize < (uint32_t)FDT_HEADER_SIZE || totalsize > src_len ||
        totalsize >= 0x7FFFFFFFUL) {
        return -FDT_ERR_BADLAYOUT;
    }
    /* Blocks in the order libfdt and dtc write them, each inside
     * totalsize and not overlapping the next. */
    if (off_rsv < (uint32_t)FDT_HEADER_SIZE || (off_rsv & 7U) != 0 ||
        off_rsv > totalsize || (off_struct & 3U) != 0 ||
        off_struct < off_rsv || off_struct > totalsize ||
        size_struct > totalsize - off_struct ||
        off_strings < off_struct + size_struct ||
        off_strings > totalsize ||
        size_strings > totalsize - off_strings) {
        return -FDT_ERR_BADLAYOUT;
    }
    rsv_size = 0;
    for (;;) {
        if (off_struct - off_rsv - rsv_size < (uint32_t)FDT_RSV_ENTRY_SIZE) {
            return -FDT_ERR_BADLAYOUT;
        }
        rsv_size += (uint32_t)FDT_RSV_ENTRY_SIZE;
        if (fdt_pack_rsv_is_end(src + off_rsv + rsv_size -
                (uint32_t)FDT_RSV_ENTRY_SIZE)) {
            break;
        }
    }
    new_struct = (uint32_t)FDT_HEADER_SIZE + rsv_size;
    new_strings = new_struct + size_struct;
    packed = new_strings + size_strings;
    if (dst == NULL) {
        return (int)packed;
    }
    if (dst_len < packed) {
        return -FDT_ERR_NOSPACE;
    }

    memcpy(dst, src, FDT_HEADER_SIZE);
    memcpy(dst + FDT_HEADER_SIZE, src + off_rsv, rsv_size);
    memcpy(dst + new_struct, src + off_struct, size_struct);
    memcpy(dst + new_strings, src + off_strings, size_strings);
    fdt_pack_put32(dst + FDT_H_TOTALSIZE, packed);
    fdt_pack_put32(dst + FDT_H_OFF_STRUCT, new_struct);
    fdt_pack_put32(dst + FDT_H_OFF_STRINGS, new_strings);
    fdt_pack_put32(dst + FDT_H_OFF_RSVMAP, FDT_HEADER_SIZE);
    fdt_pack_put32(dst + FDT_H_VERSION, FDT_SUPPORTED_VERSION);
    return (int)packed;
}
