/* unit-rp2040-flash-write.c
 *
 * Unit test for the RP2040 hal_flash_write() and hal_flash_erase().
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

/* From hal/rp2040.h. */
#define RP2040_XIP_BASE             0x10000000UL
#define RP2040_FLASH_PAGE_SIZE      0x100UL
#define RP2040_FLASH_SECTOR_SIZE    0x1000UL

#define FLASH_MEM_SZ (4 * RP2040_FLASH_SECTOR_SIZE)
static uint8_t g_flash[FLASH_MEM_SZ];
static uint8_t flash_buf[RP2040_FLASH_SECTOR_SIZE];

/* Violations of the boot ROM contract: range_program wants whole pages,
 * range_erase whole sectors. */
static int g_violations;
static int g_ops;

static int flash_setup(void)
{
    return 0;
}

/* Stand-in for the RAM routine that calls the boot ROM. */
static void flash_op(uint32_t off, const uint8_t *data, uint32_t len)
{
    uint32_t align = (data == NULL) ? RP2040_FLASH_SECTOR_SIZE :
        RP2040_FLASH_PAGE_SIZE;
    uint32_t i;

    g_ops++;
    if ((off & (align - 1)) || (len & (align - 1)) || len == 0 ||
        off + len > FLASH_MEM_SZ) {
        g_violations++;
        return;
    }
    if (data == NULL) {
        memset(g_flash + off, 0xFF, len);
        return;
    }
    /* Flash can only clear bits: programmed = old & new. */
    for (i = 0; i < len; i++)
        g_flash[off + i] &= data[i];
}

/* The real functions from hal/rp2040.c (extracted). */
#include "rp2040_flash_write_extract.h"

static void setup(void)
{
    memset(g_flash, 0xFF, FLASH_MEM_SZ);
    g_violations = 0;
    g_ops = 0;
}

static void teardown(void)
{
}

/* The partition-state write: trailer_write() without NVM_FLASH_WRITEONCE
 * is hal_flash_write(addr, &val, 1). The rest of the page must survive. */
START_TEST(test_one_byte_trailer_write)
{
    uint8_t val = 0x7E;
    uint32_t page = 3 * RP2040_FLASH_PAGE_SIZE;
    uint32_t i;

    for (i = 0; i < RP2040_FLASH_PAGE_SIZE; i++)
        g_flash[page + i] = (i == 100) ? 0xFF : (uint8_t)(0xA0 ^ (i & 0x0F));

    ck_assert_int_eq(hal_flash_write(RP2040_XIP_BASE + page + 100, &val, 1),
        0);
    ck_assert_int_eq(g_violations, 0);
    for (i = 0; i < RP2040_FLASH_PAGE_SIZE; i++) {
        uint8_t expect = (i == 100) ? val : (uint8_t)(0xA0 ^ (i & 0x0F));
        ck_assert_uint_eq(g_flash[page + i], expect);
    }
    ck_assert_uint_eq(g_flash[page - 1], 0xFF);
    ck_assert_uint_eq(g_flash[page + RP2040_FLASH_PAGE_SIZE], 0xFF);
}
END_TEST

/* Unaligned start and end across several pages. */
START_TEST(test_unaligned_multi_page)
{
    uint8_t src[700];
    uint32_t off = RP2040_FLASH_PAGE_SIZE - 3;
    uint32_t i;

    for (i = 0; i < sizeof(src); i++)
        src[i] = (uint8_t)(i * 7 + 1);
    ck_assert_int_eq(hal_flash_write(RP2040_XIP_BASE + off, src,
        (int)sizeof(src)), 0);
    ck_assert_int_eq(g_violations, 0);
    ck_assert_int_eq(memcmp(g_flash + off, src, sizeof(src)), 0);
    ck_assert_uint_eq(g_flash[off - 1], 0xFF);
    ck_assert_uint_eq(g_flash[off + sizeof(src)], 0xFF);
}
END_TEST

/* Longer than the staging buffer, so it takes more than one ROM call. */
START_TEST(test_longer_than_staging_buffer)
{
    static uint8_t src[2 * RP2040_FLASH_SECTOR_SIZE + 300];
    uint32_t off = 100;
    uint32_t i;

    for (i = 0; i < sizeof(src); i++)
        src[i] = (uint8_t)(i ^ (i >> 8));
    ck_assert_int_eq(hal_flash_write(RP2040_XIP_BASE + off, src,
        (int)sizeof(src)), 0);
    ck_assert_int_eq(g_violations, 0);
    ck_assert_int_gt(g_ops, 2);
    ck_assert_int_eq(memcmp(g_flash + off, src, sizeof(src)), 0);
    ck_assert_uint_eq(g_flash[off - 1], 0xFF);
    ck_assert_uint_eq(g_flash[off + sizeof(src)], 0xFF);
}
END_TEST

/* The source may itself be in flash (a sector copy during a swap): the
 * data must be staged before the ROM call, not read during it. */
START_TEST(test_source_in_flash)
{
    uint32_t i;

    for (i = 0; i < RP2040_FLASH_SECTOR_SIZE; i++)
        g_flash[i] = (uint8_t)(i * 3);
    ck_assert_int_eq(hal_flash_write(RP2040_XIP_BASE +
        RP2040_FLASH_SECTOR_SIZE, g_flash, (int)RP2040_FLASH_SECTOR_SIZE), 0);
    ck_assert_int_eq(g_violations, 0);
    ck_assert_int_eq(memcmp(g_flash, g_flash + RP2040_FLASH_SECTOR_SIZE,
        RP2040_FLASH_SECTOR_SIZE), 0);
}
END_TEST

START_TEST(test_erase_rounds_to_sectors)
{
    memset(g_flash, 0x00, FLASH_MEM_SZ);
    ck_assert_int_eq(hal_flash_erase(RP2040_XIP_BASE +
        RP2040_FLASH_SECTOR_SIZE + 16, 32), 0);
    ck_assert_int_eq(g_violations, 0);
    ck_assert_uint_eq(g_flash[RP2040_FLASH_SECTOR_SIZE - 1], 0x00);
    ck_assert_uint_eq(g_flash[RP2040_FLASH_SECTOR_SIZE], 0xFF);
    ck_assert_uint_eq(g_flash[2 * RP2040_FLASH_SECTOR_SIZE - 1], 0xFF);
    ck_assert_uint_eq(g_flash[2 * RP2040_FLASH_SECTOR_SIZE], 0x00);
}
END_TEST

START_TEST(test_bad_arguments)
{
    uint8_t val = 0;

    ck_assert_int_eq(hal_flash_write(RP2040_XIP_BASE - 1, &val, 1), -1);
    ck_assert_int_eq(hal_flash_write(RP2040_XIP_BASE, &val, -1), -1);
    ck_assert_int_eq(hal_flash_erase(RP2040_XIP_BASE - 1, 16), -1);
    ck_assert_int_eq(hal_flash_erase(RP2040_XIP_BASE, 0), -1);
    ck_assert_int_eq(g_ops, 0);
}
END_TEST

Suite *rp2040_flash_suite(void)
{
    Suite *s = suite_create("rp2040-flash-write");
    TCase *tc = tcase_create("hal_flash");

    tcase_add_checked_fixture(tc, setup, teardown);
    tcase_add_test(tc, test_one_byte_trailer_write);
    tcase_add_test(tc, test_unaligned_multi_page);
    tcase_add_test(tc, test_longer_than_staging_buffer);
    tcase_add_test(tc, test_source_in_flash);
    tcase_add_test(tc, test_erase_rounds_to_sectors);
    tcase_add_test(tc, test_bad_arguments);
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = rp2040_flash_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
