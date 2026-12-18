/* unit-fdt.c
 *
 * Unit tests for the flattened device tree parser.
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

#include <check.h>
#include <stdint.h>
#include <string.h>

#include "../../include/fdt.h"

/* Must match src/fdt.c; the unit-fdt-addr32 target narrows both to 32 bits
 * so the two-cell rejection runs on a 64-bit host. */
#ifndef FDT_PTR_MAX
#define FDT_PTR_MAX UINTPTR_MAX
#endif

void wolfBoot_printf(const char *fmt, ...)
{
    (void)fmt;
}

/* ------------------------------------------------------------------ */
/* Blob construction helpers                                           */
/* ------------------------------------------------------------------ */


static void be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t rd_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
         | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void hdr_set(uint8_t *buf, uint32_t field, uint32_t v)
{
    be32(buf + field, v);
}

/* Lay out a well-formed v17 blob in buf: header, an empty reservation
 * block, the caller's structure block and the caller's strings block.
 * Returns the total size written. */
static uint32_t build_fdt(uint8_t *buf, uint32_t bufsz,
    const uint8_t *sblk, uint32_t slen,
    const char *strblk, uint32_t strsz)
{
    uint32_t off_rsv = FDT_HEADER_SIZE;
    uint32_t off_struct = off_rsv + FDT_RSV_ENTRY_SIZE;
    uint32_t off_strings = off_struct + slen;
    uint32_t total = off_strings + strsz;

    ck_assert_uint_le(total, bufsz);
    memset(buf, 0, bufsz);

    hdr_set(buf, FDT_H_MAGIC, (uint32_t)FDT_MAGIC);
    hdr_set(buf, FDT_H_TOTALSIZE, total);
    hdr_set(buf, FDT_H_OFF_STRUCT, off_struct);
    hdr_set(buf, FDT_H_OFF_STRINGS, off_strings);
    hdr_set(buf, FDT_H_OFF_RSVMAP, off_rsv);
    hdr_set(buf, FDT_H_VERSION, 17);
    hdr_set(buf, FDT_H_LAST_COMP, 16);
    hdr_set(buf, FDT_H_SIZE_STRUCT, slen);
    hdr_set(buf, FDT_H_SIZE_STRINGS, strsz);
    memcpy(buf + off_struct, sblk, slen);
    memcpy(buf + off_strings, strblk, strsz);
    return total;
}

/* Structure block for a root node carrying one property: the raw `len`
 * bytes at `val`, named by string offset `nameoff`. */
static uint32_t build_root_prop_struct(uint8_t *sblk, uint32_t nameoff,
    const uint8_t *val, uint32_t len)
{
    uint32_t pad = FDT_TAGALIGN(len);
    uint32_t i = 0;

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    be32(sblk + i, 0);              i += 4; /* empty root name */
    be32(sblk + i, FDT_PROP);       i += 4;
    be32(sblk + i, len);            i += 4;
    be32(sblk + i, nameoff);        i += 4;
    memset(sblk + i, 0, pad);
    memcpy(sblk + i, val, len);     i += pad;
    be32(sblk + i, FDT_END_NODE);   i += 4;
    be32(sblk + i, FDT_END);        i += 4;
    return i;
}

/* A root node whose `compatible` property holds the raw bytes val/len. */
static uint32_t build_compat_fdt(uint8_t *buf, uint32_t bufsz,
    const uint8_t *val, uint32_t len)
{
    uint8_t sblk[128];
    uint32_t slen = build_root_prop_struct(sblk, 0, val, len);

    return build_fdt(buf, bufsz, sblk, slen,
        "compatible", (uint32_t)sizeof("compatible"));
}

/* ------------------------------------------------------------------ */
/* fdt_open: the capacity bound                                        */
/* ------------------------------------------------------------------ */

/* The check that did not exist before the rewrite: a blob may not
 * declare itself larger than the buffer it lives in. Every other bound
 * in the parser is derived from this one. */
START_TEST(test_fdt_open_rejects_totalsize_beyond_capacity)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);

    /* honest capacity: accepted */
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_uint_eq(fdt_size(&ctx), total);

    /* one byte short of what the header claims: rejected */
    ck_assert_int_lt(fdt_open(&ctx, buf, total - 1), 0);
    ck_assert_ptr_null(ctx.blob);

    /* header claims far more than the caller can address */
    hdr_set(buf, FDT_H_TOTALSIZE, 0x10000000);
    ck_assert_int_lt(fdt_open(&ctx, buf, total), 0);
}
END_TEST

START_TEST(test_fdt_open_rejects_unaligned_blob)
{
    static uint8_t buf[0x200 + 4];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf) - 4,
        (const uint8_t *)"abc\0", 4);
    /* the parser makes aligned 32-bit loads, so it must refuse a base
     * it cannot make them from */
    memmove(buf + 1, buf, total);
    ck_assert_int_lt(fdt_open(&ctx, buf + 1, total), 0);
}
END_TEST

/* A structure block whose string table lies past the declared end of
 * the blob must be rejected. */
START_TEST(test_fdt_open_rejects_unbounded_string_area)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    hdr_set(buf, FDT_H_OFF_STRINGS, total);

    ck_assert_int_lt(fdt_open(&ctx, buf, total), 0);
}
END_TEST

/* The structure block must not overlap the string table. */
START_TEST(test_fdt_open_rejects_overlapping_areas)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    hdr_set(buf, FDT_H_SIZE_STRUCT, total);

    ck_assert_int_lt(fdt_open(&ctx, buf, total), 0);
}
END_TEST

/* off_dt_strings + size_dt_strings must not wrap uint32_t. */
START_TEST(test_fdt_open_rejects_dt_strings_area_overflow)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    hdr_set(buf, FDT_H_SIZE_STRINGS, 0xFFFFFFFC);

    ck_assert_int_lt(fdt_open(&ctx, buf, total), 0);
}
END_TEST

/* A property length that wraps the cursor arithmetic must be caught by
 * the structural walk, not handed to a caller as a negative int that
 * becomes a ~4GB memcpy size. */
START_TEST(test_fdt_open_rejects_oversized_prop_len)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    /* the property record starts 8 bytes into the structure block, so
     * its length field is at +12 */
    be32(buf + rd_be32(buf + FDT_H_OFF_STRUCT) + 12, 0xFFFFFFFF);

    ck_assert_int_lt(fdt_open(&ctx, buf, total), 0);
}
END_TEST

/* A tree with no properties has an empty strings block, which is legal
 * and must be accepted - the parser's "strings block ends in a NUL"
 * invariant only applies when there are strings. */
START_TEST(test_fdt_open_accepts_empty_strings_block)
{
    static uint8_t buf[0x200];
    uint8_t sblk[4 * 4];
    uint32_t i = 0, total;
    fdt_ctx ctx;

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    be32(sblk + i, 0);              i += 4;
    be32(sblk + i, FDT_END_NODE);   i += 4;
    be32(sblk + i, FDT_END);        i += 4;

    total = build_fdt(buf, sizeof(buf), sblk, i, "", 0);
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_eq(fdt_path_offset(&ctx, "/"), 0);
    /* with no strings, every string offset is out of range */
    ck_assert_ptr_null(fdt_get_string(&ctx, 0, NULL));
    ck_assert_ptr_null(fdt_getprop(&ctx, 0, "compatible", NULL));
}
END_TEST

/* Nesting must balance and there must be exactly one root. */
START_TEST(test_fdt_open_rejects_two_roots)
{
    static uint8_t buf[0x200];
    uint8_t sblk[7 * 4];
    uint32_t i = 0, total;
    fdt_ctx ctx;

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    be32(sblk + i, 0);              i += 4;
    be32(sblk + i, FDT_END_NODE);   i += 4;
    be32(sblk + i, FDT_BEGIN_NODE); i += 4; /* a second root */
    be32(sblk + i, 0);              i += 4;
    be32(sblk + i, FDT_END_NODE);   i += 4;
    be32(sblk + i, FDT_END);        i += 4;

    total = build_fdt(buf, sizeof(buf), sblk, i, "", 1);
    ck_assert_int_lt(fdt_open(&ctx, buf, total), 0);
}
END_TEST

/* ------------------------------------------------------------------ */
/* fdt_get_string                                                      */
/* ------------------------------------------------------------------ */

static uint32_t build_strings_fdt(uint8_t *buf, uint32_t bufsz)
{
    uint8_t sblk[64];
    uint32_t i = 0;

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    be32(sblk + i, 0);              i += 4;
    be32(sblk + i, FDT_END_NODE);   i += 4;
    be32(sblk + i, FDT_END);        i += 4;

    return build_fdt(buf, bufsz, sblk, i, "serial\0console", 15);
}

START_TEST(test_fdt_get_string_rejects_out_of_range_offset)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;
    int len = 1234;
    const char *s;

    total = build_strings_fdt(buf, sizeof(buf));
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);

    s = fdt_get_string(&ctx, 15, &len); /* exactly one past the block */
    ck_assert_ptr_null(s);
    ck_assert_int_eq(len, -FDT_ERR_BADOFFSET);

    s = fdt_get_string(&ctx, -1, &len);
    ck_assert_ptr_null(s);
    ck_assert_int_lt(len, 0);
}
END_TEST

START_TEST(test_fdt_get_string_returns_string_with_valid_offset)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;
    int len = -1;
    const char *s;

    total = build_strings_fdt(buf, sizeof(buf));
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);

    s = fdt_get_string(&ctx, 7, &len);
    ck_assert_ptr_nonnull(s);
    ck_assert_str_eq(s, "console");
    ck_assert_int_eq(len, 7);
}
END_TEST

/* ------------------------------------------------------------------ */
/* compatible string-list matching                                     */
/* ------------------------------------------------------------------ */

/* An entry whose declared length equals the search string leaves no
 * room for a NUL, so it must not match: the comparison must not read
 * the alignment padding as if it were the terminator. */
START_TEST(test_fdt_compatible_unterminated_exact_len_no_match)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc", 3);
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_lt(fdt_node_offset_by_compatible(&ctx, -1, "abc"), 0);
}
END_TEST

/* A properly terminated entry of exactly the search length matches. */
START_TEST(test_fdt_compatible_terminated_exact_len_match)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_eq(fdt_node_offset_by_compatible(&ctx, -1, "abc"), 0);
}
END_TEST

/* Multi-string lists keep working: the second entry matches. */
START_TEST(test_fdt_compatible_multi_string_list_match)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"xy\0abc\0", 8);
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_eq(fdt_node_offset_by_compatible(&ctx, -1, "abc"), 0);
}
END_TEST

/* A terminated entry that merely starts with the search string does not
 * match - the entry is longer. */
START_TEST(test_fdt_compatible_prefix_entry_no_match)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abcd\0", 5);
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_lt(fdt_node_offset_by_compatible(&ctx, -1, "abc"), 0);
}
END_TEST

/* A value with no NUL inside its declared length is a legal property
 * (values are opaque byte arrays), so the blob is accepted - but the
 * string-list walk must terminate rather than run past the property. */
START_TEST(test_fdt_node_offset_by_compatible_terminates_on_unterminated_prop)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"AAAA", 4);
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_lt(fdt_node_offset_by_compatible(&ctx, -1, "foo"), 0);
}
END_TEST

/* ------------------------------------------------------------------ */
/* Path lookup                                                         */
/* ------------------------------------------------------------------ */

/* Build /soc/serial@100 plus a decoy node also named "serial@100" at the
 * top level, so a name-anywhere search and a path search disagree. */
static uint32_t build_path_fdt(uint8_t *buf, uint32_t bufsz)
{
    uint8_t sblk[128];
    uint32_t i = 0;

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    be32(sblk + i, 0);              i += 4;          /* root */

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    memcpy(sblk + i, "serial@100\0\0", 12); i += 12; /* decoy at /serial@100 */
    be32(sblk + i, FDT_END_NODE);   i += 4;

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    memcpy(sblk + i, "soc\0", 4);   i += 4;
    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    memcpy(sblk + i, "serial@100\0\0", 12); i += 12; /* /soc/serial@100 */
    be32(sblk + i, FDT_END_NODE);   i += 4;
    be32(sblk + i, FDT_END_NODE);   i += 4;          /* close soc */

    be32(sblk + i, FDT_END_NODE);   i += 4;          /* close root */
    be32(sblk + i, FDT_END);        i += 4;

    return build_fdt(buf, bufsz, sblk, i, "", 1);
}

START_TEST(test_fdt_path_offset_resolves_by_path)
{
    static uint8_t buf[0x200];
    uint32_t total;
    fdt_ctx ctx;
    int by_path, by_name, soc;

    total = build_path_fdt(buf, sizeof(buf));
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);

    ck_assert_int_eq(fdt_path_offset(&ctx, "/"), 0);

    by_path = fdt_path_offset(&ctx, "/soc/serial@100");
    ck_assert_int_gt(by_path, 0);

    /* The tree-wide name search finds the decoy first; the path lookup
     * does not. That difference is the point of having both. */
    by_name = fdt_find_node_offset(&ctx, -1, "serial@100");
    ck_assert_int_gt(by_name, 0);
    ck_assert_int_ne(by_path, by_name);

    /* a unit address may be omitted from a path component */
    ck_assert_int_eq(fdt_path_offset(&ctx, "/soc/serial"), by_path);

    /* the public direct-child lookup agrees with the path lookup */
    soc = fdt_path_offset(&ctx, "/soc");
    ck_assert_int_gt(soc, 0);
    ck_assert_int_eq(fdt_subnode_offset(&ctx, soc, "serial"), by_path);
    ck_assert_int_eq(fdt_subnode_offset(&ctx, soc, "serial@100"), by_path);
    ck_assert_int_eq(fdt_subnode_offset(&ctx, 0, "missing"),
        -FDT_ERR_NOTFOUND);
    ck_assert_int_eq(fdt_subnode_offset(&ctx, 0, NULL), -FDT_ERR_BADARG);
    /* asked at the root it finds the decoy, not the /soc one - a direct
     * child lookup never descends */
    ck_assert_int_eq(fdt_subnode_offset(&ctx, 0, "serial"), by_name);

    ck_assert_int_lt(fdt_path_offset(&ctx, "/soc/nope"), 0);
    ck_assert_int_lt(fdt_path_offset(&ctx, "soc"), 0); /* must be absolute */

    /* A component far longer than any name in the tree must not match,
     * and must not compare past the end of the name it is tested
     * against. The lookup names come from attacker-influenced places
     * (a FIT's `default` string, for one), so the length is not bounded
     * by anything in the blob. */
    ck_assert_int_lt(fdt_path_offset(&ctx,
        "/soc/serial@100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), 0);
    ck_assert_int_lt(fdt_find_node_offset(&ctx,
        -1, "serial@100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), 0);
}
END_TEST

/* ------------------------------------------------------------------ */
/* Writing is bounded by the capacity, not by the header               */
/* ------------------------------------------------------------------ */

START_TEST(test_fdt_setprop_bounded_by_capacity)
{
    static uint8_t buf[0x400];
    uint8_t big[0x400];
    uint32_t total;
    fdt_ctx ctx;
    int len = 0;
    const void *val;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);

    /* Capacity exactly the blob: there is no room to grow, so adding a
     * property must fail closed rather than write past the end. */
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_eq(fdt_setprop(&ctx, 0, "status", "okay", 5),
        -FDT_ERR_NOSPACE);

    /* Same blob, honest larger window: the write now fits. */
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_eq(fdt_setprop(&ctx, 0, "status", "okay", 5), 0);

    val = fdt_getprop(&ctx, 0, "status", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 5);
    ck_assert_str_eq((const char *)val, "okay");

    /* The original property is still readable and unchanged. */
    val = fdt_getprop(&ctx, 0, "compatible", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 4);
    ck_assert_str_eq((const char *)val, "abc");

    /* A value that cannot fit in the window fails closed too. */
    memset(big, 'x', sizeof(big));
    ck_assert_int_lt(fdt_setprop(&ctx, 0, "blob", big, (int)sizeof(big)), 0);

    /* ...and the tree is still intact after the refusal. */
    val = fdt_getprop(&ctx, 0, "status", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 5);
}
END_TEST

/* fdt_grow() must refuse headroom the window cannot hold, where the old
 * blind totalsize bump would have silently promised it. */
START_TEST(test_fdt_grow_bounded_by_capacity)
{
    static uint8_t buf[0x400];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);

    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_eq(fdt_grow(&ctx, 1024), -FDT_ERR_NOSPACE);
    ck_assert_uint_eq(fdt_size(&ctx), total);

    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_eq(fdt_grow(&ctx, 64), 0);
    ck_assert_uint_eq(fdt_size(&ctx), total + 64);
    ck_assert_int_eq(fdt_shrink(&ctx), 0);
    ck_assert_uint_eq(fdt_size(&ctx), total);
}
END_TEST

/* The headroom fdt_grow() hands out must be zeroed, including bytes that
 * already sat inside a larger old totalsize. */
START_TEST(test_fdt_grow_zeroes_headroom)
{
    static uint8_t buf[0x400];
    static uint8_t ref[0x400];
    uint32_t total, i;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    memset(buf + total, 0xA5, sizeof(buf) - total);
    hdr_set(buf, FDT_H_TOTALSIZE, total + 128);
    memcpy(ref, buf, total);

    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_uint_eq(fdt_size(&ctx), total + 128);
    ck_assert_int_eq(fdt_grow(&ctx, 256), 0);
    ck_assert_uint_eq(fdt_size(&ctx), total + 256);
    ck_assert_uint_eq(rd_be32(buf + FDT_H_TOTALSIZE), total + 256);

    hdr_set(ref, FDT_H_TOTALSIZE, total + 256);
    ck_assert_int_eq(memcmp(buf, ref, total), 0);
    for (i = total; i < total + 256; i++) {
        ck_assert_uint_eq(buf[i], 0);
    }
    ck_assert_uint_eq(buf[total + 256], 0xA5);
}
END_TEST


/* ------------------------------------------------------------------ */
/* Node insertion and removal                                          */
/* ------------------------------------------------------------------ */

/* Root with two children, "keep" (carrying a property) and "drop". */
static uint32_t build_two_child_fdt(uint8_t *buf, uint32_t bufsz)
{
    uint8_t sblk[128];
    uint32_t i = 0;

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    be32(sblk + i, 0);              i += 4;          /* root */

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    memcpy(sblk + i, "keep\0\0\0\0", 8); i += 8;
    be32(sblk + i, FDT_PROP);       i += 4;
    be32(sblk + i, 4);              i += 4;          /* len */
    be32(sblk + i, 0);              i += 4;          /* nameoff "compatible" */
    memcpy(sblk + i, "abc\0", 4);   i += 4;
    be32(sblk + i, FDT_END_NODE);   i += 4;

    be32(sblk + i, FDT_BEGIN_NODE); i += 4;
    memcpy(sblk + i, "drop\0\0\0\0", 8); i += 8;
    be32(sblk + i, FDT_END_NODE);   i += 4;

    be32(sblk + i, FDT_END_NODE);   i += 4;          /* close root */
    be32(sblk + i, FDT_END);        i += 4;

    return build_fdt(buf, bufsz, sblk, i, "compatible",
        (uint32_t)sizeof("compatible"));
}

START_TEST(test_fdt_del_node_removes_subtree)
{
    static uint8_t buf[0x400];
    uint32_t total;
    fdt_ctx ctx;
    int drop, keep, len = 0;
    const void *val;

    total = build_two_child_fdt(buf, sizeof(buf));
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);

    drop = fdt_path_offset(&ctx, "/drop");
    ck_assert_int_gt(drop, 0);
    ck_assert_int_eq(fdt_del_node(&ctx, drop), 0);

    /* the blob is still well formed, and only that node is gone */
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_lt(fdt_path_offset(&ctx, "/drop"), 0);
    ck_assert_int_lt(fdt_find_node_offset(&ctx, -1, "drop"), 0);

    keep = fdt_path_offset(&ctx, "/keep");
    ck_assert_int_gt(keep, 0);
    val = fdt_getprop(&ctx, keep, "compatible", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 4);
    ck_assert_str_eq((const char *)val, "abc");

    /* the content shrank; totalsize only follows once asked to, since
     * mutations never pull it below what a consumer was promised */
    ck_assert_uint_eq(fdt_size(&ctx), total);
    ck_assert_int_eq(fdt_shrink(&ctx), 0);
    ck_assert_uint_lt(fdt_size(&ctx), total);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_gt(fdt_path_offset(&ctx, "/keep"), 0);
}
END_TEST

START_TEST(test_fdt_del_node_rejects_bad_offset)
{
    static uint8_t buf[0x400];
    fdt_ctx ctx;
    int keep;

    (void)build_two_child_fdt(buf, sizeof(buf));
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);

    keep = fdt_path_offset(&ctx, "/keep");
    ck_assert_int_gt(keep, 0);

    /* not a node token, and a wildly out-of-range offset */
    ck_assert_int_lt(fdt_del_node(&ctx, keep + 4), 0);
    ck_assert_int_lt(fdt_del_node(&ctx, 0x7000), 0);
    /* nothing was disturbed */
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_gt(fdt_path_offset(&ctx, "/keep"), 0);
}
END_TEST

/* fdt_add_subnode() is on the common boot path: every HAL that inserts
 * /chosen into a DTB that lacks one goes through it. */
START_TEST(test_fdt_add_subnode)
{
    static uint8_t buf[0x400];
    fdt_ctx ctx;
    int off, again, len = 0;
    const void *val;

    (void)build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_lt(fdt_path_offset(&ctx, "/chosen"), 0);

    off = fdt_add_subnode(&ctx, 0, "chosen");
    ck_assert_int_gt(off, 0);

    /* the new node is reachable both ways, and takes properties */
    ck_assert_int_eq(fdt_path_offset(&ctx, "/chosen"), off);
    ck_assert_int_eq(fdt_subnode_offset(&ctx, 0, "chosen"), off);
    ck_assert_int_eq(fdt_setprop(&ctx, off, "bootargs", "console=ttyS0", 14),
        0);

    /* adding it twice is refused, and the tree is unchanged */
    again = fdt_add_subnode(&ctx, 0, "chosen");
    ck_assert_int_eq(again, -FDT_ERR_EXISTS);

    /* still parses, and the root's original property survived */
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    off = fdt_path_offset(&ctx, "/chosen");
    ck_assert_int_gt(off, 0);
    val = fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_str_eq((const char *)val, "console=ttyS0");
    val = fdt_getprop(&ctx, 0, "compatible", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_str_eq((const char *)val, "abc");
}
END_TEST

START_TEST(test_fdt_add_subnode_bounded_by_capacity)
{
    static uint8_t buf[0x400];
    uint32_t total;
    fdt_ctx ctx;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);

    /* no room to grow: must fail closed and leave the tree intact */
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_eq(fdt_add_subnode(&ctx, 0, "chosen"), -FDT_ERR_NOSPACE);
    ck_assert_int_eq(fdt_open(&ctx, buf, total), 0);
    ck_assert_int_lt(fdt_path_offset(&ctx, "/chosen"), 0);
    ck_assert_uint_eq(fdt_size(&ctx), total);
}
END_TEST

/* ------------------------------------------------------------------ */
/* Property resize                                                     */
/* ------------------------------------------------------------------ */

/* Overwriting an existing property is the branch that runs on every real
 * boot (a DTB that already ships bootargs, T10xx rewriting reg/status).
 * Exercise both directions, since grow and shrink use the same splice
 * arithmetic with opposite signs. */
START_TEST(test_fdt_setprop_resizes_existing_property)
{
    static uint8_t buf[0x400];
    fdt_ctx ctx;
    int len = 0;
    const void *val;

    (void)build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_eq(fdt_setprop(&ctx, 0, "status", "okay", 5), 0);

    /* grow `compatible` past its original length */
    ck_assert_int_eq(fdt_setprop(&ctx, 0, "compatible",
        "a-much-longer-compatible-string", 32), 0);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    val = fdt_getprop(&ctx, 0, "compatible", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 32);
    ck_assert_str_eq((const char *)val, "a-much-longer-compatible-string");
    /* the sibling property moved intact */
    val = fdt_getprop(&ctx, 0, "status", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 5);
    ck_assert_str_eq((const char *)val, "okay");

    /* now shrink it back */
    ck_assert_int_eq(fdt_setprop(&ctx, 0, "compatible", "xy", 3), 0);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    val = fdt_getprop(&ctx, 0, "compatible", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 3);
    ck_assert_str_eq((const char *)val, "xy");
    val = fdt_getprop(&ctx, 0, "status", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 5);
    ck_assert_str_eq((const char *)val, "okay");

    /* a zero-length property is legal */
    ck_assert_int_eq(fdt_setprop(&ctx, 0, "compatible", NULL, 0), 0);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    val = fdt_getprop(&ctx, 0, "compatible", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 0);
}
END_TEST

/* ------------------------------------------------------------------ */
/* initrd fixup                                                        */
/* ------------------------------------------------------------------ */

static uint64_t rd_be64(const uint8_t *p)
{
    uint64_t v = 0;
    int i;

    for (i = 0; i < 8; i++) {
        v = (v << 8) | (uint64_t)p[i];
    }
    return v;
}

START_TEST(test_fdt_fixup_initrd)
{
    static uint8_t buf[0x400];
    fdt_ctx ctx;
    int off, len = 0;
    const void *val;

    /* /chosen absent: it must be created */
    (void)build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_eq(fdt_fixup_initrd(&ctx, 0x10000000ULL, 0x2000ULL), 0);

    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    off = fdt_path_offset(&ctx, "/chosen");
    ck_assert_int_gt(off, 0);

    val = fdt_getprop(&ctx, off, "linux,initrd-start", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 8);
    ck_assert_uint_eq(rd_be64((const uint8_t *)val), 0x10000000ULL);

    val = fdt_getprop(&ctx, off, "linux,initrd-end", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 8);
    ck_assert_uint_eq(rd_be64((const uint8_t *)val), 0x10002000ULL);

    /* /chosen already present: the values are replaced in place */
    ck_assert_int_eq(fdt_fixup_initrd(&ctx, 0x20000000ULL, 0x100ULL), 0);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    off = fdt_path_offset(&ctx, "/chosen");
    ck_assert_int_gt(off, 0);
    val = fdt_getprop(&ctx, off, "linux,initrd-end", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_uint_eq(rd_be64((const uint8_t *)val), 0x20000100ULL);
}
END_TEST

/* fdt_fixup_chosen_val(): creates /chosen when absent, writes the value as
 * 32-bit big-endian, and replaces an existing one in place. This is what
 * src/update_disk.c publishes /chosen/wolfboot,boot-part with. */
START_TEST(test_fdt_fixup_chosen_val)
{
    static uint8_t buf[0x400];
    fdt_ctx ctx;
    int off, len = 0;
    const void *val;

    /* /chosen absent: it must be created */
    (void)build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_eq(fdt_fixup_chosen_val(&ctx, "wolfboot,boot-part", 2), 0);

    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    off = fdt_path_offset(&ctx, "/chosen");
    ck_assert_int_gt(off, 0);
    val = fdt_getprop(&ctx, off, "wolfboot,boot-part", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_int_eq(len, 4);
    ck_assert_uint_eq(rd_be32((const uint8_t *)val), 2U);

    /* /chosen already present: the value is replaced in place */
    ck_assert_int_eq(fdt_fixup_chosen_val(&ctx, "wolfboot,boot-part", 1), 0);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    off = fdt_path_offset(&ctx, "/chosen");
    ck_assert_int_gt(off, 0);
    val = fdt_getprop(&ctx, off, "wolfboot,boot-part", &len);
    ck_assert_ptr_nonnull(val);
    ck_assert_uint_eq(rd_be32((const uint8_t *)val), 1U);

    ck_assert_int_eq(fdt_fixup_chosen_val(&ctx, NULL, 0), -FDT_ERR_BADARG);
    memset(&ctx, 0, sizeof(ctx));
    ck_assert_int_eq(fdt_fixup_chosen_val(&ctx, "wolfboot,boot-part", 0),
        -FDT_ERR_BADARG);
}
END_TEST

/* fdt_fixup_bootargs(): DTB-provided bootargs win unless force is set;
 * a missing property is always filled in. */
START_TEST(test_fdt_fixup_bootargs_keep_and_force)
{
    static uint8_t buf[0x800];
    fdt_ctx ctx;
    const char *val;
    int off, len;

    (void)build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    fdt_set_dtb_authenticated(1);

    /* absent: set regardless of force */
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "one=1", 0), 0);
    off = fdt_subnode_offset(&ctx, 0, "chosen");
    ck_assert_int_gt(off, 0);
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "one=1");

    /* present + force 0: existing value kept */
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "two=2", 0), 0);
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "one=1");

    /* present + force 1: replaced */
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "two=2", 1), 0);
    off = fdt_subnode_offset(&ctx, 0, "chosen");
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "two=2");

    /* empty (lone NUL) value counts as missing: filled even with force 0 */
    ck_assert_int_eq(fdt_fixup_str(&ctx, off, "chosen", "bootargs", ""), 0);
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "three=3", 0), 0);
    off = fdt_subnode_offset(&ctx, 0, "chosen");
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "three=3");

    /* NULL args and a closed/uninitialized context are rejected */
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, NULL, 0), -FDT_ERR_BADARG);
    {
        fdt_ctx closed;
        memset(&closed, 0, sizeof(closed));
        ck_assert_int_eq(fdt_fixup_bootargs(&closed, "x=1", 0),
            -FDT_ERR_BADARG);
    }

    /* a value with no NUL inside its declared length is malformed and is
     * replaced even with force 0 */
    ck_assert_int_eq(fdt_setprop(&ctx, off, "bootargs", "abc", 3), 0);
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "four=4", 0), 0);
    off = fdt_subnode_offset(&ctx, 0, "chosen");
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "four=4");

    /* an empty string padded to length 2 is still empty: replaced */
    ck_assert_int_eq(fdt_setprop(&ctx, off, "bootargs", "\0", 2), 0);
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "five=5", 0), 0);
    off = fdt_subnode_offset(&ctx, 0, "chosen");
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "five=5");

    /* leading NUL with trailing content is empty as a command line: replaced */
    ck_assert_int_eq(fdt_setprop(&ctx, off, "bootargs", "\0foo", 5), 0);
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "six=6", 0), 0);
    off = fdt_subnode_offset(&ctx, 0, "chosen");
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "six=6");

    /* an embedded NUL makes it a string list, not one command line: replaced */
    ck_assert_int_eq(fdt_setprop(&ctx, off, "bootargs", "a=1\0b=2", 8), 0);
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "seven=7", 0), 0);
    off = fdt_subnode_offset(&ctx, 0, "chosen");
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "seven=7");

    /* leave the process-global provenance at its default for later tests */
    fdt_set_dtb_authenticated(0);
}
END_TEST

/* An unauthenticated DTB never supplies the kernel command line, even with
 * force == 0: its bootargs are attacker-influenceable. */
START_TEST(test_fdt_fixup_bootargs_unauthenticated_is_forced)
{
    static uint8_t buf[0x800];
    fdt_ctx ctx;
    const char *val;
    int off, len;

    (void)build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    fdt_set_dtb_authenticated(1);
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "root=/dev/good", 0), 0);
    off = fdt_subnode_offset(&ctx, 0, "chosen");
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "root=/dev/good");

    /* same blob, now reported unauthenticated: the DTB value loses */
    fdt_set_dtb_authenticated(0);
    ck_assert_int_eq(fdt_fixup_bootargs(&ctx, "root=/dev/trusted", 0), 0);
    off = fdt_subnode_offset(&ctx, 0, "chosen");
    val = (const char *)fdt_getprop(&ctx, off, "bootargs", &len);
    ck_assert_str_eq(val, "root=/dev/trusted");

    /* restore for any later test in the suite */
    fdt_set_dtb_authenticated(1);
}
END_TEST

/* A start+size that wraps must be rejected: linux,initrd-end would
 * otherwise precede linux,initrd-start. */
START_TEST(test_fdt_fixup_initrd_rejects_wrapped_end)
{
    static uint8_t buf[0x800];
    fdt_ctx ctx;

    (void)build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);
    ck_assert_int_eq(fdt_open(&ctx, buf, (uint32_t)sizeof(buf)), 0);
    ck_assert_int_lt(fdt_fixup_initrd(&ctx, ~0ULL - 1U, 0x1000ULL), 0);
}
END_TEST

/* ------------------------------------------------------------------ */
/* fdt_peek_size                                                       */
/* ------------------------------------------------------------------ */

START_TEST(test_fdt_peek_size_header_only)
{
    static uint8_t buf[0x200];
    uint32_t total, peeked = 0;

    total = build_compat_fdt(buf, sizeof(buf), (const uint8_t *)"abc\0", 4);

    /* Reports the declared size from the header alone - the caller has
     * not fetched the body yet. */
    ck_assert_int_eq(fdt_peek_size(buf, FDT_HEADER_SIZE, &peeked), 0);
    ck_assert_uint_eq(peeked, total);

    /* Fewer bytes than a header is not enough to answer. */
    ck_assert_int_lt(fdt_peek_size(buf, FDT_HEADER_SIZE - 1, &peeked), 0);

    /* Bad magic and out-of-range sizes are still rejected. */
    hdr_set(buf, FDT_H_TOTALSIZE, WOLFBOOT_DTS_MAX_SIZE + 1);
    ck_assert_int_lt(fdt_peek_size(buf, FDT_HEADER_SIZE, &peeked), 0);
    hdr_set(buf, FDT_H_TOTALSIZE, total);
    hdr_set(buf, FDT_H_MAGIC, 0xDEADBEEF);
    ck_assert_int_lt(fdt_peek_size(buf, FDT_HEADER_SIZE, &peeked), 0);
}
END_TEST

/* ------------------------------------------------------------------ */
/* FIT                                                                 */
/* ------------------------------------------------------------------ */

/* FIT whose configuration `kernel` property is not NUL-terminated
 * within its declared length: fit_find_images() must still honor the
 * valid `default` but reject the malformed image name instead of
 * passing it on as a C string. */
static const uint8_t fit_cfg_unterminated_kernel[] = {
    /* header */
    0xd0, 0x0d, 0xfe, 0xed, /* magic */
    0x00, 0x00, 0x00, 0xa7, /* totalsize = 167 */
    0x00, 0x00, 0x00, 0x38, /* off_dt_struct = 56 */
    0x00, 0x00, 0x00, 0x98, /* off_dt_strings = 152 */
    0x00, 0x00, 0x00, 0x28, /* off_mem_rsvmap = 40 */
    0x00, 0x00, 0x00, 0x11, /* version = 17 */
    0x00, 0x00, 0x00, 0x10, /* last_comp_version = 16 */
    0x00, 0x00, 0x00, 0x00, /* boot_cpuid_phys */
    0x00, 0x00, 0x00, 0x0f, /* size_dt_strings = 15 */
    0x00, 0x00, 0x00, 0x60, /* size_dt_struct = 96 */
    /* mem_rsvmap terminator (offset 40) */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    /* struct block (offset 56) */
    0x00, 0x00, 0x00, 0x01,                         /* BEGIN_NODE root */
    0x00, 0x00, 0x00, 0x00,                         /* "" */
    0x00, 0x00, 0x00, 0x01,                         /* BEGIN_NODE */
    0x63, 0x6f, 0x6e, 0x66, 0x69, 0x67, 0x75, 0x72,
    0x61, 0x74, 0x69, 0x6f, 0x6e, 0x73, 0x00, 0x00, /* "configurations\0" */
    0x00, 0x00, 0x00, 0x03,                         /* FDT_PROP */
    0x00, 0x00, 0x00, 0x07,                         /* len = 7 */
    0x00, 0x00, 0x00, 0x00,                         /* nameoff = 0 ("default") */
    0x63, 0x6f, 0x6e, 0x66, 0x2d, 0x31, 0x00, 0x00, /* "conf-1\0" */
    0x00, 0x00, 0x00, 0x01,                         /* BEGIN_NODE */
    0x63, 0x6f, 0x6e, 0x66, 0x2d, 0x31, 0x00, 0x00, /* "conf-1\0" */
    0x00, 0x00, 0x00, 0x03,                         /* FDT_PROP */
    0x00, 0x00, 0x00, 0x08,                         /* len = 8 */
    0x00, 0x00, 0x00, 0x08,                         /* nameoff = 8 ("kernel") */
    0x6b, 0x65, 0x72, 0x6e, 0x65, 0x6c, 0x2d, 0x31, /* "kernel-1" -- no NUL */
    0x00, 0x00, 0x00, 0x02,                         /* END_NODE conf-1 */
    0x00, 0x00, 0x00, 0x02,                         /* END_NODE configurations */
    0x00, 0x00, 0x00, 0x02,                         /* END_NODE root */
    0x00, 0x00, 0x00, 0x09,                         /* FDT_END */
    /* strings block (offset 152) */
    0x64, 0x65, 0x66, 0x61, 0x75, 0x6c, 0x74, 0x00, /* "default\0" */
    0x6b, 0x65, 0x72, 0x6e, 0x65, 0x6c, 0x00,       /* "kernel\0" */
};

START_TEST(test_fit_find_images_rejects_unterminated_image_name)
{
    static uint8_t fit_scratch[sizeof(fit_cfg_unterminated_kernel)]
        __attribute__((aligned(4)));
    const char *conf = NULL, *kern = NULL, *dt = NULL;
    const char *rd = NULL, *fpga = NULL;
    fdt_ctx ctx;

    memcpy(fit_scratch, fit_cfg_unterminated_kernel, sizeof(fit_scratch));
    ck_assert_int_eq(fdt_open(&ctx, fit_scratch,
        (uint32_t)sizeof(fit_scratch)), 0);

    conf = fit_find_images(&ctx, &kern, &dt, &rd, &fpga);

    /* The valid `default` is still honored... */
    ck_assert_ptr_nonnull(conf);
    ck_assert_str_eq(conf, "conf-1");
    /* ...but the config's `kernel` property is not NUL-terminated
     * within its declared length, so it must be rejected rather than
     * passed on to a lookup that would strlen() it. */
    ck_assert_ptr_null(kern);
    ck_assert_ptr_null(dt);
    ck_assert_ptr_null(rd);
    ck_assert_ptr_null(fpga);
}
END_TEST

/* ------------------------------------------------------------------ */
/* fdt_parent_offset / fdt_get_alias / fdt_get_reg                     */
/* ------------------------------------------------------------------ */

/* A real dtc-compiled v17 blob, so these tests exercise the same byte
 * layout a board hands wolfBoot rather than a hand-assembled structure
 * block. The serial@80020000 node and the Chassis_Manager alias are
 * copied verbatim from a customer device tree (an AXI 16550 in the PL).
 * Regenerate with:  dtc -I dts -O dtb -o chassis.dtb chassis.dts
 *
 * /dts-v1/;
 * / {
 *     #address-cells = <0x02>;
 *     #size-cells = <0x02>;
 *     compatible = "xlnx,zynqmp";
 *     aliases {
 *         serial0 = "/axi/serial@ff000000";
 *         serial2 = "/amba_pl@0/serial@80020000";
 *         Chassis_Manager = "/amba_pl@0/serial@80020000";
 *         broken_alias = "no-leading-slash";
 *     };
 *     axi {
 *         #address-cells = <0x02>;
 *         #size-cells = <0x02>;
 *         compatible = "simple-bus";
 *         serial@ff000000 {
 *             compatible = "cdns,uart-r1p12";
 *             reg = <0x00 0xff000000 0x00 0x1000>;
 *             current-speed = <0x1c200>;
 *         };
 *     };
 *     amba_pl@0 {
 *         #address-cells = <0x02>;
 *         #size-cells = <0x02>;
 *         compatible = "simple-bus";
 *         ranges;
 *         serial@80020000 {
 *             clock-frequency = <0x5f5dd19>;
 *             clock-names = "s_axi_aclk";
 *             compatible = "xlnx,xps-uart16550-2.00.a", "ns16550a";
 *             current-speed = <0x1c200>;
 *             device_type = "serial";
 *             port-number = <0x03>;
 *             reg = <0x00 0x80020000 0x00 0x10000>;
 *             reg-offset = <0x1000>;
 *             reg-shift = <0x02>;
 *             xlnx,is-a-16550 = <0x01>;
 *         };
 *     };
 *     onecell {
 *         #address-cells = <0x01>;
 *         #size-cells = <0x01>;
 *         widget@1000 {
 *             reg = <0x1000 0x40 0x2000 0x80>;
 *         };
 *     };
 *     threecell {
 *         #address-cells = <0x03>;
 *         #size-cells = <0x01>;
 *         widget@0 {
 *             reg = <0x00 0x00 0x1000 0x40>;
 *         };
 *     };
 * };
 */
static const uint8_t chassis_dtb[] = {
    0xd0, 0x0d, 0xfe, 0xed, 0x00, 0x00, 0x04, 0x99, 0x00, 0x00, 0x00, 0x38,
    0x00, 0x00, 0x03, 0xd4, 0x00, 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x11,
    0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc5,
    0x00, 0x00, 0x03, 0x9c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x1b,
    0x78, 0x6c, 0x6e, 0x78, 0x2c, 0x7a, 0x79, 0x6e, 0x71, 0x6d, 0x70, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x61, 0x6c, 0x69, 0x61, 0x73, 0x65, 0x73, 0x00,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x26,
    0x2f, 0x61, 0x78, 0x69, 0x2f, 0x73, 0x65, 0x72, 0x69, 0x61, 0x6c, 0x40,
    0x66, 0x66, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x1b, 0x00, 0x00, 0x00, 0x2e,
    0x2f, 0x61, 0x6d, 0x62, 0x61, 0x5f, 0x70, 0x6c, 0x40, 0x30, 0x2f, 0x73,
    0x65, 0x72, 0x69, 0x61, 0x6c, 0x40, 0x38, 0x30, 0x30, 0x32, 0x30, 0x30,
    0x30, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x1b,
    0x00, 0x00, 0x00, 0x36, 0x2f, 0x61, 0x6d, 0x62, 0x61, 0x5f, 0x70, 0x6c,
    0x40, 0x30, 0x2f, 0x73, 0x65, 0x72, 0x69, 0x61, 0x6c, 0x40, 0x38, 0x30,
    0x30, 0x32, 0x30, 0x30, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x46, 0x6e, 0x6f, 0x2d, 0x6c,
    0x65, 0x61, 0x64, 0x69, 0x6e, 0x67, 0x2d, 0x73, 0x6c, 0x61, 0x73, 0x68,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
    0x61, 0x78, 0x69, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0b, 0x00, 0x00, 0x00, 0x1b,
    0x73, 0x69, 0x6d, 0x70, 0x6c, 0x65, 0x2d, 0x62, 0x75, 0x73, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x73, 0x65, 0x72, 0x69, 0x61, 0x6c, 0x40, 0x66,
    0x66, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x1b, 0x63, 0x64, 0x6e, 0x73,
    0x2c, 0x75, 0x61, 0x72, 0x74, 0x2d, 0x72, 0x31, 0x70, 0x31, 0x32, 0x00,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x53,
    0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x57, 0x00, 0x01, 0xc2, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x61, 0x6d, 0x62, 0x61,
    0x5f, 0x70, 0x6c, 0x40, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x0f,
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0b,
    0x00, 0x00, 0x00, 0x1b, 0x73, 0x69, 0x6d, 0x70, 0x6c, 0x65, 0x2d, 0x62,
    0x75, 0x73, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x65, 0x00, 0x00, 0x00, 0x01, 0x73, 0x65, 0x72, 0x69,
    0x61, 0x6c, 0x40, 0x38, 0x30, 0x30, 0x32, 0x30, 0x30, 0x30, 0x30, 0x00,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x6c,
    0x05, 0xf5, 0xdd, 0x19, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0b,
    0x00, 0x00, 0x00, 0x7c, 0x73, 0x5f, 0x61, 0x78, 0x69, 0x5f, 0x61, 0x63,
    0x6c, 0x6b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x23,
    0x00, 0x00, 0x00, 0x1b, 0x78, 0x6c, 0x6e, 0x78, 0x2c, 0x78, 0x70, 0x73,
    0x2d, 0x75, 0x61, 0x72, 0x74, 0x31, 0x36, 0x35, 0x35, 0x30, 0x2d, 0x32,
    0x2e, 0x30, 0x30, 0x2e, 0x61, 0x00, 0x6e, 0x73, 0x31, 0x36, 0x35, 0x35,
    0x30, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x57, 0x00, 0x01, 0xc2, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x88, 0x73, 0x65, 0x72, 0x69,
    0x61, 0x6c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x94, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x53, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0xa0,
    0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0xab, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0xb5, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
    0x6f, 0x6e, 0x65, 0x63, 0x65, 0x6c, 0x6c, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x0f,
    0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x77, 0x69, 0x64, 0x67,
    0x65, 0x74, 0x40, 0x31, 0x30, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x53, 0x00, 0x00, 0x10, 0x00,
    0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x80,
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
    0x74, 0x68, 0x72, 0x65, 0x65, 0x63, 0x65, 0x6c, 0x6c, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
    0x77, 0x69, 0x64, 0x67, 0x65, 0x74, 0x40, 0x30, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x53,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
    0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x09, 0x23, 0x61, 0x64, 0x64,
    0x72, 0x65, 0x73, 0x73, 0x2d, 0x63, 0x65, 0x6c, 0x6c, 0x73, 0x00, 0x23,
    0x73, 0x69, 0x7a, 0x65, 0x2d, 0x63, 0x65, 0x6c, 0x6c, 0x73, 0x00, 0x63,
    0x6f, 0x6d, 0x70, 0x61, 0x74, 0x69, 0x62, 0x6c, 0x65, 0x00, 0x73, 0x65,
    0x72, 0x69, 0x61, 0x6c, 0x30, 0x00, 0x73, 0x65, 0x72, 0x69, 0x61, 0x6c,
    0x32, 0x00, 0x43, 0x68, 0x61, 0x73, 0x73, 0x69, 0x73, 0x5f, 0x4d, 0x61,
    0x6e, 0x61, 0x67, 0x65, 0x72, 0x00, 0x62, 0x72, 0x6f, 0x6b, 0x65, 0x6e,
    0x5f, 0x61, 0x6c, 0x69, 0x61, 0x73, 0x00, 0x72, 0x65, 0x67, 0x00, 0x63,
    0x75, 0x72, 0x72, 0x65, 0x6e, 0x74, 0x2d, 0x73, 0x70, 0x65, 0x65, 0x64,
    0x00, 0x72, 0x61, 0x6e, 0x67, 0x65, 0x73, 0x00, 0x63, 0x6c, 0x6f, 0x63,
    0x6b, 0x2d, 0x66, 0x72, 0x65, 0x71, 0x75, 0x65, 0x6e, 0x63, 0x79, 0x00,
    0x63, 0x6c, 0x6f, 0x63, 0x6b, 0x2d, 0x6e, 0x61, 0x6d, 0x65, 0x73, 0x00,
    0x64, 0x65, 0x76, 0x69, 0x63, 0x65, 0x5f, 0x74, 0x79, 0x70, 0x65, 0x00,
    0x70, 0x6f, 0x72, 0x74, 0x2d, 0x6e, 0x75, 0x6d, 0x62, 0x65, 0x72, 0x00,
    0x72, 0x65, 0x67, 0x2d, 0x6f, 0x66, 0x66, 0x73, 0x65, 0x74, 0x00, 0x72,
    0x65, 0x67, 0x2d, 0x73, 0x68, 0x69, 0x66, 0x74, 0x00, 0x78, 0x6c, 0x6e,
    0x78, 0x2c, 0x69, 0x73, 0x2d, 0x61, 0x2d, 0x31, 0x36, 0x35, 0x35, 0x30,
    0x00,
};

START_TEST(test_fdt_get_alias_resolves_named_node)
{
    static uint8_t buf[sizeof(chassis_dtb) + 16] __attribute__((aligned(8)));
    fdt_ctx ctx;
    int off, pl;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(chassis_dtb)), 0);

    off = fdt_get_alias(&ctx, "Chassis_Manager");
    ck_assert_int_ge(off, 0);
    /* same node the literal path resolves to */
    ck_assert_int_eq(off, fdt_path_offset(&ctx, "/amba_pl@0/serial@80020000"));
    /* and the same node as the conventional serial2 alias */
    ck_assert_int_eq(off, fdt_get_alias(&ctx, "serial2"));

    /* it really is the PL UART, not the PS one */
    ck_assert_ptr_nonnull(fdt_getprop(&ctx, off, "xlnx,is-a-16550", NULL));
    pl = fdt_path_offset(&ctx, "/axi/serial@ff000000");
    ck_assert_int_ge(pl, 0);
    ck_assert_int_ne(off, pl);
}
END_TEST

START_TEST(test_fdt_get_alias_rejects_bad_input)
{
    static uint8_t buf[sizeof(chassis_dtb) + 16] __attribute__((aligned(8)));
    fdt_ctx ctx;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(chassis_dtb)), 0);

    ck_assert_int_eq(fdt_get_alias(&ctx, NULL), -FDT_ERR_BADARG);
    ck_assert_int_eq(fdt_get_alias(NULL, "serial2"), -FDT_ERR_BADARG);
    ck_assert_int_eq(fdt_get_alias(&ctx, "no_such_alias"), -FDT_ERR_NOTFOUND);
    /* value is not an absolute path */
    ck_assert_int_eq(fdt_get_alias(&ctx, "broken_alias"),
        -FDT_ERR_BADSTRUCTURE);
}
END_TEST

START_TEST(test_fdt_get_reg_two_address_two_size_cells)
{
    static uint8_t buf[sizeof(chassis_dtb) + 16] __attribute__((aligned(8)));
    fdt_ctx ctx;
    uint64_t addr = 0, size = 0;
    int off;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(chassis_dtb)), 0);

    off = fdt_get_alias(&ctx, "Chassis_Manager");
    ck_assert_int_ge(off, 0);

    /* the shape fdt_getprop_address() cannot decode: 2 + 2 cells */
    ck_assert_ptr_null(fdt_getprop_address(&ctx, off, "reg"));

    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0, &addr, &size), 0);
    ck_assert_uint_eq(addr, 0x80020000ULL);
    ck_assert_uint_eq(size, 0x10000ULL);

    /* both outputs are optional */
    addr = 0;
    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0, &addr, NULL), 0);
    ck_assert_uint_eq(addr, 0x80020000ULL);
    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0, NULL, NULL), 0);

    /* only one entry in this reg */
    ck_assert_int_eq(fdt_get_reg(&ctx, off, 1, &addr, &size),
        -FDT_ERR_NOTFOUND);
}
END_TEST

START_TEST(test_fdt_getprop_address_two_cells)
{
    /* A two-cell value is the only way a FIT can express an address above
     * 4 GB, so the 8-byte form has to decode whole. */
    static uint8_t buf[sizeof(chassis_dtb) + 256] __attribute__((aligned(8)));
    fdt_ctx ctx;
    uint8_t val[8];
    int off;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(buf)), 0);

    off = fdt_get_alias(&ctx, "Chassis_Manager");
    ck_assert_int_ge(off, 0);

    /* 0x00000400_08000000, big-endian, as mkimage emits it from
     * load = <0x00000400 0x08000000>; under #address-cells = <2> */
    val[0] = 0x00; val[1] = 0x00; val[2] = 0x04; val[3] = 0x00;
    val[4] = 0x08; val[5] = 0x00; val[6] = 0x00; val[7] = 0x00;
    ck_assert_int_eq(fdt_setprop(&ctx, off, "load", val, (int)sizeof(val)), 0);

#if FDT_PTR_MAX > 0xFFFFFFFFUL
    ck_assert_ptr_eq(fdt_getprop_address(&ctx, off, "load"),
        (void*)(uintptr_t)0x40008000000ULL);
#else
    /* A 32-bit target cannot represent it; truncating would yield an
     * unrelated address, so it has to come back NULL. */
    ck_assert_ptr_null(fdt_getprop_address(&ctx, off, "load"));
#endif

    /* A two-cell value that does fit must still decode: #address-cells = <2>
     * is what mkimage emits on a 64-bit host even for a low address, so
     * rejecting these would break every such FIT on a 32-bit target. */
    val[0] = 0x00; val[1] = 0x00; val[2] = 0x00; val[3] = 0x00;
    val[4] = 0x08; val[5] = 0x00; val[6] = 0x00; val[7] = 0x00;
    ck_assert_int_eq(fdt_setprop(&ctx, off, "load", val, (int)sizeof(val)), 0);
    ck_assert_ptr_eq(fdt_getprop_address(&ctx, off, "load"),
        (void*)(uintptr_t)0x08000000UL);

    /* A single cell still decodes. */
    val[0] = 0x00; val[1] = 0x20; val[2] = 0x00; val[3] = 0x00;
    ck_assert_int_eq(fdt_setprop(&ctx, off, "entry", val, 4), 0);
    ck_assert_ptr_eq(fdt_getprop_address(&ctx, off, "entry"),
        (void*)(uintptr_t)0x200000UL);
}
END_TEST

START_TEST(test_fdt_get_reg_one_cell_and_index)
{
    static uint8_t buf[sizeof(chassis_dtb) + 16] __attribute__((aligned(8)));
    fdt_ctx ctx;
    uint64_t addr = 0, size = 0;
    int off;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(chassis_dtb)), 0);

    /* parent declares 1 address + 1 size cell and the reg holds two
     * entries, so indexing has to honor the parent's cell counts. */
    off = fdt_path_offset(&ctx, "/onecell/widget@1000");
    ck_assert_int_ge(off, 0);

    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0, &addr, &size), 0);
    ck_assert_uint_eq(addr, 0x1000U);
    ck_assert_uint_eq(size, 0x40U);

    ck_assert_int_eq(fdt_get_reg(&ctx, off, 1, &addr, &size), 0);
    ck_assert_uint_eq(addr, 0x2000U);
    ck_assert_uint_eq(size, 0x80U);

    ck_assert_int_eq(fdt_get_reg(&ctx, off, 2, &addr, &size),
        -FDT_ERR_NOTFOUND);
    ck_assert_int_eq(fdt_get_reg(&ctx, off, -1, &addr, &size),
        -FDT_ERR_BADARG);

    /* An index whose (index + 1) * entry_size wraps 32 bits must still be
     * rejected: a product-based bounds check would pass it and then read
     * far outside the property. */
    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0x1FFFFFFF, &addr, &size),
        -FDT_ERR_NOTFOUND);
    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0x7FFFFFFF, &addr, &size),
        -FDT_ERR_NOTFOUND);
}
END_TEST

START_TEST(test_fdt_get_reg_rejects_uncodable_cell_count)
{
    static uint8_t buf[sizeof(chassis_dtb) + 16] __attribute__((aligned(8)));
    fdt_ctx ctx;
    uint64_t addr = 0, size = 0;
    int off;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(chassis_dtb)), 0);

    /* A 3-cell address does not fit the uint64_t output. Fail closed rather
     * than silently truncating it to the low two cells. */
    off = fdt_path_offset(&ctx, "/threecell/widget@0");
    ck_assert_int_ge(off, 0);
    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0, &addr, &size),
        -FDT_ERR_BADSTRUCTURE);
}
END_TEST

START_TEST(test_fdt_get_reg_rejects_partial_entry)
{
    static uint8_t buf[sizeof(chassis_dtb) + 64] __attribute__((aligned(8)));
    /* 1 address + 1 size cell, so entries are 8 bytes: this is one whole
     * entry plus a stray cell. */
    static const uint8_t partial[12] = {
        0x00, 0x00, 0x10, 0x00,
        0x00, 0x00, 0x00, 0x40,
        0x00, 0x00, 0x20, 0x00
    };
    fdt_ctx ctx;
    uint64_t addr = 0, size = 0;
    int off;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(buf)), 0);

    off = fdt_path_offset(&ctx, "/onecell/widget@1000");
    ck_assert_int_ge(off, 0);
    ck_assert_int_eq(fdt_setprop(&ctx, off, "reg", partial, sizeof(partial)),
        0);

    /* Even index 0, which lies entirely inside the property, is refused:
     * a reg that is not a whole number of entries is malformed. */
    off = fdt_path_offset(&ctx, "/onecell/widget@1000");
    ck_assert_int_ge(off, 0);
    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0, &addr, &size),
        -FDT_ERR_BADSTRUCTURE);
}
END_TEST

/* With no usable #address-cells/#size-cells on the parent, the Devicetree
 * spec defaults apply: two address cells and one size cell. The reg below
 * decodes to 0x1000/0x40 only under those defaults - at 1/1 it would give
 * 0x0/0x1000 instead, so this case discriminates. */
START_TEST(test_fdt_get_reg_uses_spec_default_cells)
{
    static uint8_t buf[sizeof(chassis_dtb) + 64] __attribute__((aligned(8)));
    /* <0x0 0x1000 0x40>: one entry of 2 address cells + 1 size cell. */
    static const uint8_t reg3[12] = {
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x10, 0x00,
        0x00, 0x00, 0x00, 0x40
    };
    fdt_ctx ctx;
    uint64_t addr = 0, size = 0;
    int parent;
    int off;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(buf)), 0);

    /* Strip the parent's cell declarations, leaving nothing usable. */
    parent = fdt_path_offset(&ctx, "/onecell");
    ck_assert_int_ge(parent, 0);
    ck_assert_int_eq(fdt_setprop(&ctx, parent, "#address-cells", NULL, 0), 0);
    parent = fdt_path_offset(&ctx, "/onecell");
    ck_assert_int_ge(parent, 0);
    ck_assert_int_eq(fdt_setprop(&ctx, parent, "#size-cells", NULL, 0), 0);

    off = fdt_path_offset(&ctx, "/onecell/widget@1000");
    ck_assert_int_ge(off, 0);
    ck_assert_int_eq(fdt_setprop(&ctx, off, "reg", reg3, sizeof(reg3)), 0);

    off = fdt_path_offset(&ctx, "/onecell/widget@1000");
    ck_assert_int_ge(off, 0);
    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0, &addr, &size), 0);
    ck_assert_uint_eq(addr, 0x1000U);
    ck_assert_uint_eq(size, 0x40U);

    /* Only one entry is present at that width. */
    ck_assert_int_lt(fdt_get_reg(&ctx, off, 1, &addr, &size), 0);
}
END_TEST

START_TEST(test_fdt_get_reg_missing_reg_property)
{
    static uint8_t buf[sizeof(chassis_dtb) + 16] __attribute__((aligned(8)));
    fdt_ctx ctx;
    uint64_t addr = 0;
    int off;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(chassis_dtb)), 0);

    off = fdt_path_offset(&ctx, "/aliases");
    ck_assert_int_ge(off, 0);
    ck_assert_int_eq(fdt_get_reg(&ctx, off, 0, &addr, NULL),
        -FDT_ERR_NOTFOUND);
}
END_TEST

START_TEST(test_fdt_parent_offset_walks_up)
{
    static uint8_t buf[sizeof(chassis_dtb) + 16] __attribute__((aligned(8)));
    fdt_ctx ctx;
    int uart, bus;

    memcpy(buf, chassis_dtb, sizeof(chassis_dtb));
    ck_assert_int_eq(fdt_open(&ctx, buf, sizeof(chassis_dtb)), 0);

    uart = fdt_get_alias(&ctx, "Chassis_Manager");
    ck_assert_int_ge(uart, 0);

    bus = fdt_parent_offset(&ctx, uart);
    ck_assert_int_eq(bus, fdt_path_offset(&ctx, "/amba_pl@0"));
    /* one more level up lands on the root */
    ck_assert_int_eq(fdt_parent_offset(&ctx, bus), 0);
    /* the root itself has no parent */
    ck_assert_int_eq(fdt_parent_offset(&ctx, 0), -FDT_ERR_NOTFOUND);
    ck_assert_int_eq(fdt_parent_offset(&ctx, -1), -FDT_ERR_BADARG);
}
END_TEST

static Suite *fdt_suite(void)
{
    Suite *s = suite_create("fdt");
    TCase *tc = tcase_create("fdt");
    /* Separate case with a hard timeout so a non-terminating walk is
     * reported as a failure rather than hanging the suite. */
    TCase *tc_dos = tcase_create("fdt-dos");

    tcase_add_test(tc, test_fdt_open_rejects_totalsize_beyond_capacity);
    tcase_add_test(tc, test_fdt_open_rejects_unaligned_blob);
    tcase_add_test(tc, test_fdt_open_rejects_unbounded_string_area);
    tcase_add_test(tc, test_fdt_open_rejects_overlapping_areas);
    tcase_add_test(tc, test_fdt_open_rejects_dt_strings_area_overflow);
    tcase_add_test(tc, test_fdt_open_rejects_oversized_prop_len);
    tcase_add_test(tc, test_fdt_open_accepts_empty_strings_block);
    tcase_add_test(tc, test_fdt_open_rejects_two_roots);
    tcase_add_test(tc, test_fdt_get_string_rejects_out_of_range_offset);
    tcase_add_test(tc, test_fdt_get_string_returns_string_with_valid_offset);
    tcase_add_test(tc, test_fdt_compatible_unterminated_exact_len_no_match);
    tcase_add_test(tc, test_fdt_compatible_terminated_exact_len_match);
    tcase_add_test(tc, test_fdt_compatible_multi_string_list_match);
    tcase_add_test(tc, test_fdt_compatible_prefix_entry_no_match);
    tcase_add_test(tc, test_fdt_path_offset_resolves_by_path);
    tcase_add_test(tc, test_fdt_setprop_bounded_by_capacity);
    tcase_add_test(tc, test_fdt_grow_bounded_by_capacity);
    tcase_add_test(tc, test_fdt_grow_zeroes_headroom);
    tcase_add_test(tc, test_fdt_del_node_removes_subtree);
    tcase_add_test(tc, test_fdt_del_node_rejects_bad_offset);
    tcase_add_test(tc, test_fdt_add_subnode);
    tcase_add_test(tc, test_fdt_add_subnode_bounded_by_capacity);
    tcase_add_test(tc, test_fdt_setprop_resizes_existing_property);
    tcase_add_test(tc, test_fdt_fixup_initrd);
    tcase_add_test(tc, test_fdt_fixup_chosen_val);
    tcase_add_test(tc, test_fdt_fixup_bootargs_keep_and_force);
    tcase_add_test(tc, test_fdt_fixup_bootargs_unauthenticated_is_forced);
    tcase_add_test(tc, test_fdt_fixup_initrd_rejects_wrapped_end);
    tcase_add_test(tc, test_fdt_peek_size_header_only);
    tcase_add_test(tc, test_fit_find_images_rejects_unterminated_image_name);
    tcase_add_test(tc, test_fdt_get_alias_resolves_named_node);
    tcase_add_test(tc, test_fdt_get_alias_rejects_bad_input);
    tcase_add_test(tc, test_fdt_get_reg_two_address_two_size_cells);
    tcase_add_test(tc, test_fdt_getprop_address_two_cells);
    tcase_add_test(tc, test_fdt_get_reg_one_cell_and_index);
    tcase_add_test(tc, test_fdt_get_reg_rejects_partial_entry);
    tcase_add_test(tc, test_fdt_get_reg_uses_spec_default_cells);
    tcase_add_test(tc, test_fdt_get_reg_missing_reg_property);
    tcase_add_test(tc, test_fdt_get_reg_rejects_uncodable_cell_count);
    tcase_add_test(tc, test_fdt_parent_offset_walks_up);
    suite_add_tcase(s, tc);

    tcase_set_timeout(tc_dos, 5);
    tcase_add_test(tc_dos,
        test_fdt_node_offset_by_compatible_terminates_on_unterminated_prop);
    suite_add_tcase(s, tc_dos);

    return s;
}

int main(void)
{
    int fails;
    Suite *s = fdt_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);

    return fails;
}
