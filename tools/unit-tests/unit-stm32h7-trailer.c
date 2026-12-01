/* unit-stm32h7-trailer.c
 *
 * Tests hal_flash_write() from hal/stm32h7.c (extracted by the Makefile) on
 * the flags page, the last sector of a partition.
 *
 * Default build: a write to the last flash word of the page erases the page
 * first, and a write to any other word is refused.
 * NVM_FLASH_JOURNAL build: writes go anywhere in the page with no erase, as
 * the journal needs (issue #1007).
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
#include <sys/mman.h>

#define RAMFUNCTION
#define ISB() do { } while (0)
#define DSB() do { } while (0)

/* Copied from config/examples/stm32h7.config, which unit tests don't read */
#define WOLFBOOT_PARTITION_BOOT_ADDRESS   0x08020000
#define WOLFBOOT_PARTITION_SIZE           0xE0000
#define WOLFBOOT_PARTITION_UPDATE_ADDRESS 0x08100000

#define MEM(addr) ((uint8_t *)(uintptr_t)(addr))

static int erase_calls;
static uint32_t erase_addr;
static int erase_len;

int hal_flash_erase(uint32_t address, int len)
{
    erase_calls++;
    erase_addr = address;
    erase_len = len;
    memset(MEM(address), 0xFF, len);
    return 0;
}

/* Flash section of hal/stm32h7.h, then the write path of hal/stm32h7.c */
#include "stm32h7_trailer_extract.h"

#define FLASH_SIZE   (FLASH_TOP + 1 - FLASHMEM_ADDRESS_SPACE)
#define BOOT_FLAGS   STM32H7_PART_BOOT_FLAGS_PAGE_ADDRESS
#define UPDATE_FLAGS STM32H7_PART_UPDATE_FLAGS_PAGE_ADDRESS

static int is_erased(uint32_t addr, uint32_t len)
{
    uint32_t i;

    for (i = 0; i < len; i++) {
        if (MEM(addr)[i] != 0xFF)
            return 0;
    }
    return 1;
}

static void setup(void)
{
    memset(MEM(FLASHMEM_ADDRESS_SPACE), 0xFF, FLASH_SIZE);
    erase_calls = 0;
}

#ifndef NVM_FLASH_JOURNAL
/* The page is erased, then the last word is written back with its old bytes
 * and the new one */
START_TEST(test_last_word_erases_page)
{
    uint32_t last = STM32H7_PART_BOOT_END - STM32H7_WORD_SIZE;
    uint8_t expect[STM32H7_WORD_SIZE];
    uint8_t state = 0x70;

    memset(MEM(BOOT_FLAGS), 0x5A, STM32H7_SECTOR_SIZE);
    memset(expect, 0x5A, sizeof(expect));
    expect[STM32H7_WORD_SIZE - 1] = state;

    ck_assert_int_eq(hal_flash_write(STM32H7_PART_BOOT_END - 1, &state, 1), 0);
    ck_assert_int_eq(erase_calls, 1);
    ck_assert_uint_eq(erase_addr, BOOT_FLAGS);
    ck_assert_int_eq(erase_len, STM32H7_SECTOR_SIZE);
    ck_assert(is_erased(BOOT_FLAGS, STM32H7_SECTOR_SIZE - STM32H7_WORD_SIZE));
    ck_assert_int_eq(memcmp(MEM(last), expect, sizeof(expect)), 0);
}
END_TEST

START_TEST(test_other_word_refused)
{
    uint8_t rec[STM32H7_WORD_SIZE];

    memset(rec, 0x11, sizeof(rec));
    ck_assert_int_eq(hal_flash_write(BOOT_FLAGS, rec, sizeof(rec)), -1);
    ck_assert_int_eq(erase_calls, 0);
    ck_assert(is_erased(BOOT_FLAGS, STM32H7_WORD_SIZE));
}
END_TEST
#else
/* Two records in each flags page: both land, and nothing is erased */
START_TEST(test_journal_records_kept)
{
    const uint32_t pages[2] = { BOOT_FLAGS, UPDATE_FLAGS };
    uint8_t rec1[STM32H7_WORD_SIZE], rec2[STM32H7_WORD_SIZE];
    int p;

    memset(rec1, 0x11, sizeof(rec1));
    memset(rec2, 0x22, sizeof(rec2));
    for (p = 0; p < 2; p++) {
        ck_assert_int_eq(hal_flash_write(pages[p], rec1, sizeof(rec1)), 0);
        ck_assert_int_eq(hal_flash_write(pages[p] + STM32H7_WORD_SIZE, rec2,
            sizeof(rec2)), 0);
        ck_assert_int_eq(memcmp(MEM(pages[p]), rec1, sizeof(rec1)), 0);
        ck_assert_int_eq(memcmp(MEM(pages[p] + STM32H7_WORD_SIZE), rec2,
            sizeof(rec2)), 0);
    }
    ck_assert_int_eq(erase_calls, 0);
}
END_TEST
#endif

int main(void)
{
    Suite *s = suite_create("stm32h7-trailer");
    TCase *tc = tcase_create("stm32h7-trailer");
    SRunner *sr;
    int fails;

    /* RAM at the real flash and flash register addresses. The registers read
     * 0, so the busy waits end. */
    if ((mmap(MEM(FLASHMEM_ADDRESS_SPACE), FLASH_SIZE, PROT_READ | PROT_WRITE,
            MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) ||
        (mmap(MEM(FLASH_BASE), 0x1000, PROT_READ | PROT_WRITE,
            MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED))
        return 99;

    tcase_add_checked_fixture(tc, setup, NULL);
#ifndef NVM_FLASH_JOURNAL
    tcase_add_test(tc, test_last_word_erases_page);
    tcase_add_test(tc, test_other_word_refused);
#else
    tcase_add_test(tc, test_journal_records_kept);
#endif
    suite_add_tcase(s, tc);

    sr = srunner_create(s);
    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
