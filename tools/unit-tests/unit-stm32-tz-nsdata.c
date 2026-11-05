/* unit-stm32-tz-nsdata.c
 *
 * Unit tests for the non-secure data window of the STM32 TrustZone HAL
 * (hal/stm32_tz.c): SAU region 5 over WOLFBOOT_NS_DATA_ADDRESS for
 * WOLFBOOT_NS_DATA_SIZE bytes. Built once per configuration in the
 * Makefile; test-stm32-tz-nsdata-config.sh checks the placement rules.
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

#define TARGET_stm32h5
#define TZEN
#define __WOLFBOOT
#define WOLFBOOT_HASH_SHA256
#define WOLFBOOT_SIGN_ECC256
/* Replace hal/armv8m_tz.h with a recording SAU */
#define TZ_INCLUDED

#define STM32_SAU_REGIONS 8

struct sau_region {
    uint32_t start;
    uint32_t end;
    int nsc;
    int set;
};

static struct sau_region sau[STM32_SAU_REGIONS];
static int sau_bad_region;
static uint32_t mock_sau_ctrl;
static uint32_t mock_shcsr;

#define SAU_CTRL                 mock_sau_ctrl
#define SAU_INIT_CTRL_ENABLE     (1U << 0)
#define SCB_SHCSR                mock_shcsr
#define SCB_SHCSR_SECUREFAULT_EN (1U << 19)

static void sau_init_region(uint32_t region, uint32_t start_addr,
        uint32_t end_addr, int secure)
{
    if (region >= STM32_SAU_REGIONS) {
        sau_bad_region = 1;
        return;
    }
    sau[region].start = start_addr;
    sau[region].end = end_addr;
    sau[region].nsc = secure;
    sau[region].set = 1;
}

/* stm32h5-tz.config layout, in place of target.h; the partitions are given
 * in the secure alias, as the example configuration does */
#define H_TARGETS_TARGET_
#define WOLFBOOT_FIXED_PARTITIONS
#define WOLFBOOT_SECTOR_SIZE                 0x2000
#define WOLFBOOT_PARTITION_SIZE              0xA0000
#define WOLFBOOT_PARTITION_BOOT_ADDRESS      0x08060000
#define WOLFBOOT_PARTITION_UPDATE_ADDRESS    0x0C100000
#define WOLFBOOT_PARTITION_SWAP_ADDRESS      0x0C1A0000
#ifndef WOLFBOOT_PARTITION_UPDATE_SIZE
#define WOLFBOOT_PARTITION_UPDATE_SIZE       WOLFBOOT_PARTITION_SIZE
#endif
#define WOLFBOOT_NSC_ADDRESS                 0x0C05C000
#define WOLFBOOT_NSC_SIZE                    0x4000
#define ARCH_FLASH_OFFSET                    0x08000000

#include "../../hal/stm32_tz.c"

#if defined(WOLFBOOT_NS_DATA_ADDRESS) && !defined(WOLFBOOT_SECURE_APP)
    #define EXPECT_WINDOW 1
    #define EXPECT_START  ((uint32_t)(WOLFBOOT_NS_DATA_ADDRESS) & 0xFBFFFFFFU)
    #define EXPECT_END    (EXPECT_START + (WOLFBOOT_NS_DATA_SIZE) - 1U)
#else
    #define EXPECT_WINDOW 0
#endif

static void reset_sau(void)
{
    memset(sau, 0, sizeof(sau));
    sau_bad_region = 0;
    mock_sau_ctrl = 0;
    mock_shcsr = 0;
}

START_TEST(test_ns_data_window)
{
    reset_sau();
    hal_tz_sau_init();

    ck_assert_int_eq(sau_bad_region, 0);
    ck_assert_uint_eq(mock_sau_ctrl, SAU_INIT_CTRL_ENABLE);
    ck_assert_int_eq(sau[5].set, EXPECT_WINDOW);
#if EXPECT_WINDOW
    /* the non-secure alias, whichever alias the address was given in */
    ck_assert_uint_eq(sau[5].start, EXPECT_START);
    ck_assert_uint_eq(sau[5].end, EXPECT_END);
    ck_assert_uint_eq(sau[5].start & 0x04000000U, 0);
    ck_assert_int_eq(sau[5].nsc, 0);
#endif
}
END_TEST

START_TEST(test_other_regions_unchanged)
{
    reset_sau();
    hal_tz_sau_init();

    ck_assert(sau[0].set);
    ck_assert_uint_eq(sau[0].start, WOLFBOOT_NSC_ADDRESS);
    ck_assert_int_eq(sau[0].nsc, 1);
#if defined(WOLFBOOT_SECURE_APP)
    ck_assert(!sau[1].set);
#else
    ck_assert(sau[1].set);
    ck_assert_uint_eq(sau[1].start, WOLFBOOT_PARTITION_BOOT_ADDRESS);
#endif
    ck_assert(sau[4].set);
    ck_assert_uint_eq(sau[4].start, 0x08FFF000U);
    ck_assert(!sau[6].set);
    ck_assert(!sau[7].set);
}
END_TEST

static Suite *stm32_tz_nsdata_suite(void)
{
    Suite *s = suite_create("stm32-tz-nsdata");
    TCase *tc = tcase_create("sau");

    tcase_add_test(tc, test_ns_data_window);
    tcase_add_test(tc, test_other_regions_unchanged);
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = stm32_tz_nsdata_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);

    return fails;
}
