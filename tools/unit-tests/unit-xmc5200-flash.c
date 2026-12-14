/* unit-xmc5200-flash.c
 *
 * Unit tests for the XMC5200 code flash driver in hal/xmc5200.c, against a
 * model that rejects programming an 8-byte word twice, built against the
 * Infineon mtb-pdl-cat1 headers.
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

/* XMC5200 layout (config/examples/xmc5200.config) */
#define H_TARGETS_TARGET_
#define WOLFBOOT_FIXED_PARTITIONS
#define WOLFBOOT_SECTOR_SIZE                 0x8000
#define WOLFBOOT_PARTITION_SIZE              0x70000
#define WOLFBOOT_PARTITION_BOOT_ADDRESS      0x10010000
#define WOLFBOOT_PARTITION_UPDATE_ADDRESS    0x10080000
#define WOLFBOOT_PARTITION_SWAP_ADDRESS      0x100F0000

#include "cy_device_headers.h"

const void *mock_flash_ptr(uint32_t address);
#define XMC5200_FLASH_PTR(a) mock_flash_ptr(a)

#include "../../hal/xmc5200.c"

#define MOCK_MAX_OPS   64
#define PAGE           XMC5200_FLASH_PAGE
#define WORD           XMC5200_FLASH_WORD
#define LG             XMC5200_FLASH_LG_SECTOR
#define SM             XMC5200_FLASH_SM_SECTOR
#define SMALL_BASE     (XMC5200_FLASH_BASE + XMC5200_FLASH_LG_SIZE)
#define FLASH_END      (XMC5200_FLASH_BASE + XMC5200_FLASH_SIZE)
#define TEST_PAGE      0x10080000U

uint32_t mock_primask;
int mock_barriers;
int mock_wfi;
NVIC_Type mock_nvic;
SCB_Type mock_scb;
SysTick_Type mock_systick;
const uint32_t _start_text[1];
cy_israddress __ramVectors[XMC5200_CM0P_VECTORS];

static uint8_t mock_main[XMC5200_FLASH_SIZE];
/* 1 once the 8-byte word has been programmed since its last erase */
static uint8_t programmed[XMC5200_FLASH_SIZE / XMC5200_FLASH_WORD];
static struct {
    uint32_t addr;
    uint32_t size;
} ops[MOCK_MAX_OPS];
static int n_ops;
static int cache_clears;
static int fail_at_op;
static int write_enabled;

void mock_wfi_hook(void)
{
}

void CY_ASSERT_HANDLER(void)
{
    ck_abort_msg("PDL assert");
}

void NVIC_SystemReset(void)
{
}

void SystemInit(void)
{
}

static uint8_t *mock_phys(uint32_t address)
{
    if ((address < XMC5200_FLASH_BASE) || (address >= FLASH_END)) {
        ck_abort_msg("flash access outside the model: 0x%08x", address);
    }
    return &mock_main[address - XMC5200_FLASH_BASE];
}

const void *mock_flash_ptr(uint32_t address)
{
    return mock_phys(address);
}

static int mock_op(uint32_t addr, uint32_t size)
{
    ck_assert_int_lt(n_ops, MOCK_MAX_OPS);
    ck_assert_uint_eq(addr % size, 0);
    ops[n_ops].addr = addr;
    ops[n_ops].size = size;
    n_ops++;
    return (n_ops == fail_at_op) ? -1 : 0;
}

cy_en_flashdrv_status_t Cy_Flash_Program(
    const cy_stc_flash_programrow_config_t* config,
    cy_en_flash_driver_blocking_t block)
{
    uint32_t addr = (uint32_t)(uintptr_t)config->destAddr;
    uint32_t size = 0;
    uint32_t i;

    ck_assert_int_eq(block, CY_FLASH_DRIVER_BLOCKING);
    ck_assert_int_eq(config->blocking, CY_FLASH_PROGRAMROW_BLOCKING);
    ck_assert_int_eq(config->dataLoc, CY_FLASH_PROGRAMROW_DATA_LOCATION_SRAM);
    ck_assert_uint_eq((uintptr_t)config->dataAddr % 32U, 0);
    if (config->dataSize == CY_FLASH_PROGRAMROW_DATA_SIZE_64BIT) {
        size = WORD;
    }
    else if (config->dataSize == CY_FLASH_PROGRAMROW_DATA_SIZE_256BIT) {
        size = PAGE;
    }
    else {
        ck_abort_msg("program size the code flash does not support");
    }
    if (mock_op(addr, size) != 0) {
        return CY_FLASH_DRV_ERR_UNC;
    }
    for (i = 0; i < size; i += WORD) {
        uint8_t *done = &programmed[(addr - XMC5200_FLASH_BASE + i) / WORD];

        ck_assert_msg(*done == 0, "0x%08x programmed twice", addr + i);
        *done = 1;
    }
    memcpy(mock_phys(addr), config->dataAddr, size);
    return CY_FLASH_DRV_SUCCESS;
}

cy_en_flashdrv_status_t Cy_Flash_EraseSector(uint32_t sectorAddr)
{
    uint32_t size = (sectorAddr < SMALL_BASE) ? LG : SM;

    if (mock_op(sectorAddr, size) != 0) {
        return CY_FLASH_DRV_ERR_UNC;
    }
    memset(mock_phys(sectorAddr), 0xFF, size);
    memset(&programmed[(sectorAddr - XMC5200_FLASH_BASE) / WORD], 0,
        size / WORD);
    return CY_FLASH_DRV_SUCCESS;
}

void Cy_Flashc_MainWriteEnable_Base(FLASHC_Type *base)
{
    (void)base;
    write_enabled = 1;
}

void Cy_Flashc_MainWriteDisable_Base(FLASHC_Type *base)
{
    (void)base;
    write_enabled = 0;
}

void Cy_SysLib_ClearFlashCacheAndBuffer(void)
{
    cache_clears++;
}

static void fill(uint8_t *p, uint8_t seed, uint32_t len)
{
    uint32_t i;

    for (i = 0; i < len; i++) {
        p[i] = (uint8_t)(seed + i);
    }
}

static void setup(void)
{
    memset(mock_main, 0xFF, sizeof(mock_main));
    memset(programmed, 0, sizeof(programmed));
    memset(ops, 0, sizeof(ops));
    n_ops = 0;
    cache_clears = 0;
    fail_at_op = 0;
    write_enabled = 0;
}

START_TEST(test_range_ok)
{
    ck_assert_int_eq(xmc5200_flash_range_ok(XMC5200_FLASH_BASE, 1), 1);
    ck_assert_int_eq(xmc5200_flash_range_ok(XMC5200_FLASH_BASE,
        XMC5200_FLASH_SIZE), 1);
    ck_assert_int_eq(xmc5200_flash_range_ok(FLASH_END - PAGE, PAGE), 1);
    ck_assert_int_eq(xmc5200_flash_range_ok(FLASH_END - PAGE, PAGE + 1U), 0);
    ck_assert_int_eq(xmc5200_flash_range_ok(FLASH_END, 1), 0);
    ck_assert_int_eq(xmc5200_flash_range_ok(XMC5200_FLASH_BASE - PAGE, PAGE),
        0);
    ck_assert_int_eq(xmc5200_flash_range_ok(XMC5200_FLASH_BASE, 0), 0);
    ck_assert_int_eq(xmc5200_flash_range_ok(XMC5200_FLASH_BASE + PAGE,
        0xFFFFFFFFU), 0);
    ck_assert_int_eq(xmc5200_flash_range_ok(0xFFFFFE00U, 0x400U), 0);
}
END_TEST

START_TEST(test_write_blank_page)
{
    uint8_t data[PAGE];

    fill(data, 1, sizeof(data));
    ck_assert_int_eq(hal_flash_write(TEST_PAGE, data, sizeof(data)), 0);
    ck_assert_int_eq(n_ops, 1);
    ck_assert_uint_eq(ops[0].size, PAGE);
    ck_assert_int_eq(cache_clears, 1);
    ck_assert_mem_eq(mock_phys(TEST_PAGE), data, sizeof(data));
}
END_TEST

START_TEST(test_write_unaligned)
{
    uint8_t data[2U * PAGE];
    uint32_t i;

    fill(data, 1, sizeof(data));
    ck_assert_int_eq(hal_flash_write(TEST_PAGE + 5U, data, sizeof(data)), 0);
    ck_assert_int_eq(n_ops, 3);
    for (i = 0; i < 3U; i++) {
        ck_assert_uint_eq(ops[i].addr, TEST_PAGE + (i * PAGE));
    }
    ck_assert_mem_eq(mock_phys(TEST_PAGE + 5U), data, sizeof(data));
    ck_assert_uint_eq(*mock_phys(TEST_PAGE + 4U), 0xFF);
    ck_assert_uint_eq(*mock_phys(TEST_PAGE + 5U + sizeof(data)), 0xFF);
}
END_TEST

START_TEST(test_write_words_of_one_page)
{
    uint8_t data[PAGE];
    uint32_t i;

    fill(data, 1, sizeof(data));
    for (i = 0; i < PAGE; i += WORD) {
        ck_assert_int_eq(hal_flash_write(TEST_PAGE + i, data + i, WORD), 0);
    }
    ck_assert_mem_eq(mock_phys(TEST_PAGE), data, sizeof(data));
}
END_TEST

START_TEST(test_write_page_with_programmed_word)
{
    uint8_t data[PAGE];

    fill(data, 1, sizeof(data));
    ck_assert_int_eq(hal_flash_write(TEST_PAGE + WORD, data + WORD, 1), 0);
    /* The programmed word differs from the new data: refused, not rewritten */
    n_ops = 0;
    ck_assert_int_lt(hal_flash_write(TEST_PAGE + WORD, data + WORD, WORD), 0);
    ck_assert_int_eq(n_ops, 0);
    /* The other words of the page are still writable */
    ck_assert_int_eq(hal_flash_write(TEST_PAGE + (2U * WORD),
        data + (2U * WORD), 2U * WORD), 0);
    ck_assert_int_eq(n_ops, 2);
    ck_assert_uint_eq(ops[0].size, WORD);
}
END_TEST

START_TEST(test_write_unchanged_skipped)
{
    uint8_t data[PAGE];

    fill(data, 1, sizeof(data));
    ck_assert_int_eq(hal_flash_write(TEST_PAGE, data, sizeof(data)), 0);
    n_ops = 0;
    ck_assert_int_eq(hal_flash_write(TEST_PAGE, data, sizeof(data)), 0);
    memset(data, 0xFF, sizeof(data));
    ck_assert_int_eq(hal_flash_write(TEST_PAGE + PAGE, data, sizeof(data)), 0);
    ck_assert_int_eq(n_ops, 0);
}
END_TEST

START_TEST(test_write_bad_args)
{
    uint8_t data[PAGE];

    memset(data, 0, sizeof(data));
    ck_assert_int_lt(hal_flash_write(TEST_PAGE, NULL, PAGE), 0);
    ck_assert_int_lt(hal_flash_write(TEST_PAGE, data, 0), 0);
    ck_assert_int_lt(hal_flash_write(TEST_PAGE, data, -1), 0);
    ck_assert_int_lt(hal_flash_write(FLASH_END - 1U, data, 2), 0);
    ck_assert_int_lt(hal_flash_write(0x14000000U, data, PAGE), 0);
    ck_assert_int_eq(n_ops, 0);
}
END_TEST

START_TEST(test_write_failure_stops)
{
    uint8_t data[4U * PAGE];

    fill(data, 1, sizeof(data));
    fail_at_op = 2;
    ck_assert_int_lt(hal_flash_write(TEST_PAGE, data, sizeof(data)), 0);
    ck_assert_int_eq(n_ops, 2);
    ck_assert_int_eq(cache_clears, 1);
}
END_TEST

START_TEST(test_erase_large_sectors)
{
    memset(mock_main, 0, sizeof(mock_main));
    ck_assert_int_eq(hal_flash_erase(TEST_PAGE, (int)LG + 1), 0);
    ck_assert_int_eq(n_ops, 2);
    ck_assert_uint_eq(ops[0].addr, TEST_PAGE);
    ck_assert_uint_eq(ops[1].addr, TEST_PAGE + LG);
    ck_assert_uint_eq(*mock_phys(TEST_PAGE - 1U), 0);
    ck_assert_uint_eq(*mock_phys(TEST_PAGE + (2U * LG)), 0);
    ck_assert_int_eq(cache_clears, 1);
}
END_TEST

START_TEST(test_erase_swap_uses_small_sectors)
{
    memset(mock_main, 0, sizeof(mock_main));
    ck_assert_int_eq(hal_flash_erase(WOLFBOOT_PARTITION_SWAP_ADDRESS,
        WOLFBOOT_SECTOR_SIZE), 0);
    ck_assert_int_eq(n_ops, 4);
    ck_assert_uint_eq(ops[0].addr, SMALL_BASE);
    ck_assert_uint_eq(ops[3].addr, SMALL_BASE + (3U * SM));
    ck_assert_uint_eq(*mock_phys(SMALL_BASE + LG), 0);
}
END_TEST

START_TEST(test_erase_across_sector_sizes)
{
    ck_assert_int_eq(hal_flash_erase(SMALL_BASE - LG, (int)(LG + SM)), 0);
    ck_assert_int_eq(n_ops, 2);
    ck_assert_uint_eq(ops[0].size, LG);
    ck_assert_uint_eq(ops[1].size, SM);
    ck_assert_uint_eq(ops[1].addr, SMALL_BASE);
}
END_TEST

START_TEST(test_erase_bad_args)
{
    ck_assert_int_lt(hal_flash_erase(TEST_PAGE + SM, (int)SM), 0);
    ck_assert_int_lt(hal_flash_erase(SMALL_BASE + PAGE, (int)SM), 0);
    ck_assert_int_lt(hal_flash_erase(TEST_PAGE, 0), 0);
    ck_assert_int_lt(hal_flash_erase(FLASH_END, (int)SM), 0);
    ck_assert_int_lt(hal_flash_erase(FLASH_END - SM, (int)(2U * SM)), 0);
    ck_assert_int_eq(n_ops, 0);
    fail_at_op = 1;
    ck_assert_int_lt(hal_flash_erase(TEST_PAGE, (int)(2U * LG)), 0);
    ck_assert_int_eq(n_ops, 1);
}
END_TEST

START_TEST(test_lock_gates_writes)
{
    hal_flash_unlock();
    ck_assert_int_eq(write_enabled, 1);
    hal_flash_lock();
    ck_assert_int_eq(write_enabled, 0);
}
END_TEST

static Suite *xmc5200_flash_suite(void)
{
    Suite *s = suite_create("xmc5200-flash");
    TCase *tc = tcase_create("flash");

    tcase_add_checked_fixture(tc, setup, NULL);
    tcase_add_test(tc, test_range_ok);
    tcase_add_test(tc, test_write_blank_page);
    tcase_add_test(tc, test_write_unaligned);
    tcase_add_test(tc, test_write_words_of_one_page);
    tcase_add_test(tc, test_write_page_with_programmed_word);
    tcase_add_test(tc, test_write_unchanged_skipped);
    tcase_add_test(tc, test_write_bad_args);
    tcase_add_test(tc, test_write_failure_stops);
    tcase_add_test(tc, test_erase_large_sectors);
    tcase_add_test(tc, test_erase_swap_uses_small_sectors);
    tcase_add_test(tc, test_erase_across_sector_sizes);
    tcase_add_test(tc, test_erase_bad_args);
    tcase_add_test(tc, test_lock_gates_writes);
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    SRunner *sr = srunner_create(xmc5200_flash_suite());

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
