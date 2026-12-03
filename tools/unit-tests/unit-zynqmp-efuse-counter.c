/* unit-zynqmp-efuse-counter.c
 *
 * Coverage for the ZynqMP user-eFuse security version counter encoding: the
 * value is the number of set bits across the counter rows, and raising it
 * programs the lowest clear bits. The functions under test are extracted
 * verbatim from hal/zynq.c by the Makefile.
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

#include <check.h>
#include <stdint.h>
#include <string.h>

#include "efuse_counter_extract.h"

START_TEST(test_counter_value)
{
    uint32_t rows[3] = { 0, 0, 0 };

    ck_assert_uint_eq(zynqmp_efuse_counter_value(rows, 3), 0);
    rows[0] = 0x7;
    ck_assert_uint_eq(zynqmp_efuse_counter_value(rows, 3), 3);
    rows[0] = 0xFFFFFFFFU;
    rows[1] = 0x1;
    ck_assert_uint_eq(zynqmp_efuse_counter_value(rows, 3), 33);
    /* A stray bit anywhere still counts: fuses only add, never subtract. */
    rows[2] = 0x80000000U;
    ck_assert_uint_eq(zynqmp_efuse_counter_value(rows, 3), 34);
}
END_TEST

START_TEST(test_counter_bits_from_zero)
{
    uint32_t rows[2] = { 0, 0 };
    uint32_t add[2];

    ck_assert_int_eq(zynqmp_efuse_counter_bits(rows, add, 2, 3), 0);
    ck_assert_uint_eq(add[0], 0x7);
    ck_assert_uint_eq(add[1], 0);
}
END_TEST

START_TEST(test_counter_bits_crosses_row)
{
    uint32_t rows[2] = { 0x3FFFFFFFU, 0 };
    uint32_t add[2];

    ck_assert_int_eq(zynqmp_efuse_counter_bits(rows, add, 2, 33), 0);
    ck_assert_uint_eq(add[0], 0xC0000000U);
    ck_assert_uint_eq(add[1], 0x1);
}
END_TEST

START_TEST(test_counter_bits_fills_gaps)
{
    /* A failed earlier program can leave a hole; the hole is filled first. */
    uint32_t rows[1] = { 0x5 };
    uint32_t add[1];

    ck_assert_int_eq(zynqmp_efuse_counter_bits(rows, add, 1, 3), 0);
    ck_assert_uint_eq(add[0], 0x2);
    rows[0] |= add[0];
    ck_assert_uint_eq(zynqmp_efuse_counter_value(rows, 1), 3);
}
END_TEST

START_TEST(test_counter_bits_never_lowers)
{
    uint32_t rows[1] = { 0xFF };
    uint32_t add[1];

    ck_assert_int_eq(zynqmp_efuse_counter_bits(rows, add, 1, 2), 0);
    ck_assert_uint_eq(add[0], 0);
    ck_assert_int_eq(zynqmp_efuse_counter_bits(rows, add, 1, 8), 0);
    ck_assert_uint_eq(add[0], 0);
}
END_TEST

START_TEST(test_counter_bits_capacity)
{
    uint32_t rows[2] = { 0, 0 };
    uint32_t add[2];

    ck_assert_int_eq(zynqmp_efuse_counter_bits(rows, add, 2, 64), 0);
    ck_assert_uint_eq(add[0], 0xFFFFFFFFU);
    ck_assert_uint_eq(add[1], 0xFFFFFFFFU);
    ck_assert_int_eq(zynqmp_efuse_counter_bits(rows, add, 2, 65), -1);
    ck_assert_uint_eq(add[0], 0);
    ck_assert_uint_eq(add[1], 0);
}
END_TEST

static Suite *wolfboot_suite(void)
{
    Suite *s = suite_create("wolfBoot");
    TCase *tc = tcase_create("zynqmp-efuse-counter");

    tcase_add_test(tc, test_counter_value);
    tcase_add_test(tc, test_counter_bits_from_zero);
    tcase_add_test(tc, test_counter_bits_crosses_row);
    tcase_add_test(tc, test_counter_bits_fills_gaps);
    tcase_add_test(tc, test_counter_bits_never_lowers);
    tcase_add_test(tc, test_counter_bits_capacity);
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int failed;
    Suite *s = wolfboot_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    failed = srunner_ntests_failed(sr);
    srunner_free(sr);

    return (failed == 0) ? 0 : 1;
}
