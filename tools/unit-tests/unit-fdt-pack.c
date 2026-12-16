/* unit-fdt-pack.c
 *
 * fdt_pack_copy(): the packed form of a DTB must not depend on the free
 * space or the gaps in the source buffer, must equal the layout libfdt's
 * fdt_pack() writes, and must reject a header whose blocks do not fit.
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

#include "fdt.h"

#define BUF_SIZE 1024

/* Root node with one 4-byte "model" property */
static const uint8_t tree_struct[] = {
    0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, /* BEGIN_NODE "" */
    0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x04, /* PROP len 4 */
    0x00, 0x00, 0x00, 0x00, 'o',  'r',  'i',  'n',  /* nameoff 0 */
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x09  /* END_NODE, END */
};
static const char tree_strings[] = "model";

static uint8_t src[BUF_SIZE];
static uint8_t out[BUF_SIZE];
static uint8_t ref[BUF_SIZE];

static void put32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t* p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

/* Lay the tree out in `buf` with the given reservation map offset, gaps
 * after the map and after the structure block, and `tail` bytes of free
 * space; every byte not part of a block is `fill`. Returns totalsize. */
static uint32_t build(uint8_t* buf, uint32_t off_rsv, uint32_t nrsv,
    uint32_t gap_rsv, uint32_t gap_struct, uint32_t tail, uint8_t fill)
{
    uint32_t off_struct, off_strings, total, i;

    memset(buf, fill, BUF_SIZE);
    off_struct = off_rsv + (nrsv + 1) * 16 + gap_rsv;
    off_strings = off_struct + sizeof(tree_struct) + gap_struct;
    total = off_strings + sizeof(tree_strings) + tail;
    ck_assert_uint_le(total, BUF_SIZE);

    put32(buf, FDT_MAGIC);
    put32(buf + 4, total);
    put32(buf + 8, off_struct);
    put32(buf + 12, off_strings);
    put32(buf + 16, off_rsv);
    put32(buf + 20, 17);
    put32(buf + 24, 16);
    put32(buf + 28, 0);
    put32(buf + 32, sizeof(tree_strings));
    put32(buf + 36, sizeof(tree_struct));
    for (i = 0; i < nrsv; i++) {
        memset(buf + off_rsv + i * 16, 0, 16);
        put32(buf + off_rsv + i * 16 + 4, 0x80000000U + i * 0x1000U);
        put32(buf + off_rsv + i * 16 + 12, 0x1000U);
    }
    memset(buf + off_rsv + nrsv * 16, 0, 16);
    memcpy(buf + off_struct, tree_struct, sizeof(tree_struct));
    memcpy(buf + off_strings, tree_strings, sizeof(tree_strings));
    return total;
}

START_TEST (test_packed_ignores_free_space)
{
    uint32_t total;
    int len, ref_len;

    build(ref, 40, 1, 0, 0, 0, 0);
    ref_len = (int)get32(ref + 4);

    total = build(src, 40, 1, 0, 0, 300, 0xA5);
    len = fdt_pack_copy(src, total, out, sizeof(out));
    ck_assert_int_eq(len, ref_len);
    ck_assert_mem_eq(out, ref, (size_t)ref_len);

    total = build(src, 40, 1, 0, 0, 500, 0x5A);
    len = fdt_pack_copy(src, total, out, sizeof(out));
    ck_assert_int_eq(len, ref_len);
    ck_assert_mem_eq(out, ref, (size_t)ref_len);
}
END_TEST

START_TEST (test_packed_closes_gaps)
{
    uint32_t total;
    int len, ref_len;

    build(ref, 40, 2, 0, 0, 0, 0);
    ref_len = (int)get32(ref + 4);

    total = build(src, 48, 2, 24, 12, 64, 0xEE);
    len = fdt_pack_copy(src, total, out, sizeof(out));
    ck_assert_int_eq(len, ref_len);
    ck_assert_mem_eq(out, ref, (size_t)ref_len);
    ck_assert_uint_eq(get32(out + 16), 40);
    ck_assert_uint_eq(get32(out + 8), 40 + 3 * 16);
    ck_assert_uint_eq(get32(out + 12), 40 + 3 * 16 + sizeof(tree_struct));
}
END_TEST

START_TEST (test_size_query_and_nospace)
{
    uint32_t total = build(src, 40, 0, 0, 0, 100, 0xA5);
    int need = fdt_pack_copy(src, total, NULL, 0);

    ck_assert_int_eq(need, 40 + 16 + (int)sizeof(tree_struct) +
        (int)sizeof(tree_strings));
    ck_assert_int_eq(fdt_pack_copy(src, total, out, (uint32_t)need - 1),
        -FDT_ERR_NOSPACE);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, (uint32_t)need), need);
}
END_TEST

START_TEST (test_bad_headers_rejected)
{
    uint32_t total = build(src, 40, 1, 0, 0, 16, 0);

    ck_assert_int_eq(fdt_pack_copy(NULL, total, out, sizeof(out)),
        -FDT_ERR_BADARG);
    ck_assert_int_eq(fdt_pack_copy(src, 39, out, sizeof(out)),
        -FDT_ERR_BADARG);
    /* totalsize past the readable window */
    ck_assert_int_eq(fdt_pack_copy(src, total - 1, out, sizeof(out)),
        -FDT_ERR_BADLAYOUT);

    put32(src, 0xD00DFEEEU);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, sizeof(out)),
        -FDT_ERR_BADMAGIC);

    total = build(src, 40, 1, 0, 0, 16, 0);
    put32(src + 20, 16);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, sizeof(out)),
        -FDT_ERR_BADVERSION);

    /* misaligned reservation map */
    total = build(src, 40, 1, 0, 0, 16, 0);
    put32(src + 16, 44);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, sizeof(out)),
        -FDT_ERR_BADLAYOUT);

    /* structure block runs past totalsize */
    total = build(src, 40, 1, 0, 0, 16, 0);
    put32(src + 36, total);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, sizeof(out)),
        -FDT_ERR_BADLAYOUT);

    /* strings block overlaps the structure block */
    total = build(src, 40, 1, 0, 0, 16, 0);
    put32(src + 12, get32(src + 8) + 4);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, sizeof(out)),
        -FDT_ERR_BADLAYOUT);

    /* strings block runs past totalsize */
    total = build(src, 40, 1, 0, 0, 0, 0);
    put32(src + 32, sizeof(tree_strings) + 1);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, sizeof(out)),
        -FDT_ERR_BADLAYOUT);
}
END_TEST

START_TEST (test_newer_version_packed_as_v17)
{
    uint32_t total;
    int len, ref_len;

    build(ref, 40, 1, 0, 0, 0, 0);
    ref_len = (int)get32(ref + 4);

    total = build(src, 40, 1, 0, 0, 32, 0xA5);
    put32(src + 20, 18);
    len = fdt_pack_copy(src, total, out, sizeof(out));
    ck_assert_int_eq(len, ref_len);
    ck_assert_mem_eq(out, ref, (size_t)ref_len);

    put32(src + 24, 18);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, sizeof(out)),
        -FDT_ERR_BADVERSION);
    put32(src + 24, 16);
    put32(src + 20, 15);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, sizeof(out)),
        -FDT_ERR_BADVERSION);
}
END_TEST

START_TEST (test_rsvmap_ends_at_zero_size)
{
    uint32_t total;
    int len;

    /* a zero-size entry ends the map even with a non-zero address; it is
     * the terminator and is copied as is, like libfdt */
    build(ref, 40, 1, 0, 0, 0, 0);
    put32(ref + 40 + 4, 0x12345678U);
    put32(ref + 40 + 12, 0);
    total = build(src, 40, 1, 0, 0, 64, 0xA5);
    put32(src + 40 + 4, 0x12345678U);
    put32(src + 40 + 12, 0);
    len = fdt_pack_copy(src, total, out, sizeof(out));
    ck_assert_int_eq(len, (int)get32(ref + 4) - 16);
    ck_assert_mem_eq(out + 40, ref + 40, 16);
    ck_assert_uint_eq(get32(out + 8), 40 + 16);
}
END_TEST

START_TEST (test_unterminated_rsvmap_rejected)
{
    uint32_t total = build(src, 40, 1, 0, 0, 16, 0);

    /* overwrite the terminator: the map then runs into the struct block */
    put32(src + 40 + 16 + 12, 1);
    ck_assert_int_eq(fdt_pack_copy(src, total, out, sizeof(out)),
        -FDT_ERR_BADLAYOUT);
}
END_TEST

static Suite* fdt_pack_suite(void)
{
    Suite *s  = suite_create("fdt pack copy");
    TCase *tc = tcase_create("pack");

    tcase_add_test(tc, test_packed_ignores_free_space);
    tcase_add_test(tc, test_packed_closes_gaps);
    tcase_add_test(tc, test_size_query_and_nospace);
    tcase_add_test(tc, test_bad_headers_rejected);
    tcase_add_test(tc, test_newer_version_packed_as_v17);
    tcase_add_test(tc, test_rsvmap_ends_at_zero_size);
    tcase_add_test(tc, test_unterminated_rsvmap_rejected);
    tcase_set_timeout(tc, 10);
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = fdt_pack_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
