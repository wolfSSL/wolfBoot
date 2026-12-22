/* unit-versal2-resume.c
 *
 * Exercise the VEK385 handoff and resume with the CPU jumps stubbed.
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


#include "versal2.h"

#define TEST_BL31 0x1600000
#define TEST_APP  0x24000000

static int panics, jumps, boots;
static int published;
static uint32_t dtb;

#define wolfBoot_printf(...) ((void)0)
#define wolfBoot_panic() (panics++)

static void *wolfBoot_get_dts_address(void)
{
    return &dtb;
}

void flush_dcache_range(uintptr_t start, uintptr_t end)
{
    ck_assert_uint_eq(start, WOLFBOOT_ORIGIN);
    ck_assert_uint_eq(end, 0x40054000);
    published++;
}

void el3_jump_to_entry(uintptr_t entry)
{
    ck_assert_int_eq(published, 1);
    ck_assert_uint_eq(entry, TEST_BL31);
    jumps++;
}

static void do_boot(const uint32_t *app, const uint32_t *tree)
{
    ck_assert_ptr_eq(app, (const uint32_t *)TEST_APP);
    ck_assert_ptr_eq(tree, &dtb);
    boots++;
}

#include "versal2_resume_extract.h"

static void reset_counts(void)
{
    panics = 0;
    published = 0;
    jumps = 0;
    boots = 0;
}

START_TEST(test_resume_once)
{
    versal2_bl31_handoff(TEST_BL31, TEST_APP);
    ck_assert_int_eq(jumps, 1);
    ck_assert_int_eq(boots, 0);
    versal2_el2_resume();
    ck_assert_int_eq(boots, 1);
    ck_assert_int_eq(panics, 0);
    versal2_el2_resume();
    ck_assert_int_eq(panics, 1);
    ck_assert_int_eq(boots, 1);
}
END_TEST

START_TEST(test_resume_without_app)
{
    if (_i == 1) {
        versal2_bl31_handoff(0, TEST_APP);
        ck_assert_int_eq(panics, 1);
    }
    versal2_el2_resume();
    ck_assert_int_eq(panics, _i + 1);
    ck_assert_int_eq(jumps, 0);
    ck_assert_int_eq(published, 0);
    ck_assert_int_eq(boots, 0);
}
END_TEST

int main(void)
{
    Suite *s = suite_create("versal2-resume");
    TCase *tc = tcase_create("handoff");
    SRunner *sr;
    int fails;

    tcase_add_checked_fixture(tc, reset_counts, NULL);
    tcase_add_test(tc, test_resume_once);
    tcase_add_loop_test(tc, test_resume_without_app, 0, 2);
    suite_add_tcase(s, tc);
    sr = srunner_create(s);
    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
