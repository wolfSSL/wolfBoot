/* unit-mcxn-flash.c
 *
 * Unit tests for the MCX N flash driver and the MCXN947T core voltage change in
 * hal/mcxn.c, against a model of the ROM flash API, built against the NXP MCUXpresso SDK headers.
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
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

/* config/examples/mcxn.config */
#define H_TARGETS_TARGET_
#define WOLFBOOT_FIXED_PARTITIONS
#define WOLFBOOT_SECTOR_SIZE                 0x2000
#define WOLFBOOT_PARTITION_SIZE              0xC000
#define WOLFBOOT_PARTITION_BOOT_ADDRESS      0xA000
#define WOLFBOOT_PARTITION_UPDATE_ADDRESS    0x16000
#define WOLFBOOT_PARTITION_SWAP_ADDRESS      0x22000

#include "fsl_common.h"

NVIC_Type mock_nvic;
SysTick_Type mock_systick;
uint32_t mock_primask;
int mock_barriers;
static SYSCON_Type mock_syscon;
#undef SYSCON
#define SYSCON (&mock_syscon)
static ITRC_Type mock_itrc;
#undef ITRC0
#define ITRC0 (&mock_itrc)

#include "../../hal/mcxn.c"

/* hal_flash_write() reads the flash at its real address, so the mock is mapped
 * there. */
#define FLASH_BASE_ADDR   0x100000U
#define FLASH_TEST_SIZE   (2U * WOLFBOOT_SECTOR_SIZE)
#define PAGE              MCXN_FLASH_PAGE_SIZE
#define PHRASE            MCXN_FLASH_PHRASE_SIZE

#define ERR_ALIGNMENT     101
#define ERR_NOT_BLANK     154

static uint8_t *flash = (uint8_t *)(uintptr_t)FLASH_BASE_ADDR;
/* A phrase that holds data: programming it again corrupts it */
static uint8_t programmed[FLASH_TEST_SIZE / PHRASE];
static int reprogrammed;
static int program_calls;
static status_t program_status, erase_status, verify_status;

/* As measured on the part: the start must be page aligned, all-ones leave a
 * phrase blank, and reprogramming a phrase reports success. */
status_t FLASH_Program(flash_config_t *config, uint32_t start, uint8_t *src,
        uint32_t len)
{
    uint32_t off = start - FLASH_BASE_ADDR;
    uint32_t i, j;

    (void)config;
    program_calls++;
    ck_assert_uint_eq(mock_primask, 1);
    if (program_status != kStatus_Success)
        return program_status;
    if ((start % PAGE) != 0U || (len % PHRASE) != 0U)
        return ERR_ALIGNMENT;
    ck_assert_uint_le(off + len, FLASH_TEST_SIZE);
    for (i = 0; i < len; i += PHRASE) {
        for (j = 0; j < PHRASE && src[i + j] == 0xFF; j++)
            ;
        if (j == PHRASE)
            continue;
        if (programmed[(off + i) / PHRASE])
            reprogrammed++;
        programmed[(off + i) / PHRASE] = 1;
        for (j = 0; j < PHRASE; j++)
            flash[off + i + j] &= src[i + j];
    }
    return kStatus_Success;
}

status_t FLASH_Erase(flash_config_t *config, uint32_t start, uint32_t len,
        uint32_t key)
{
    uint32_t off = start - FLASH_BASE_ADDR;

    (void)config;
    ck_assert_uint_eq(key, kFLASH_ApiEraseKey);
    ck_assert_uint_eq(mock_primask, 1);
    if (erase_status != kStatus_Success)
        return erase_status;
    if ((start % WOLFBOOT_SECTOR_SIZE) != 0U ||
            (len % WOLFBOOT_SECTOR_SIZE) != 0U)
        return ERR_ALIGNMENT;
    ck_assert_uint_le(off + len, FLASH_TEST_SIZE);
    memset(flash + off, 0xFF, len);
    memset(programmed + off / PHRASE, 0, len / PHRASE);
    return kStatus_Success;
}

status_t FLASH_VerifyErase(flash_config_t *config, uint32_t start, uint32_t len)
{
    uint32_t i;

    (void)config;
    if (verify_status != kStatus_Success)
        return verify_status;
    if ((start % PAGE) != 0U)
        return ERR_ALIGNMENT;
    for (i = 0; i < len; i++) {
        if (flash[start - FLASH_BASE_ADDR + i] != 0xFF)
            return ERR_NOT_BLANK;
    }
    return kStatus_Success;
}

status_t FLASH_Init(flash_config_t *config)
{
    (void)config;
    return kStatus_Success;
}

status_t FLASH_GetProperty(flash_config_t *config,
        flash_property_tag_t property, uint32_t *value)
{
    (void)config;
    (void)property;
    *value = WOLFBOOT_SECTOR_SIZE;
    return kStatus_Success;
}

#define ITRC_SEL(i, j)  (0x55555555U ^ (((i) * 2U + (j)) << 8))
#define ITRC_IN0_OFF    2U

/* The SPC and GDET changes raise the event, so no response may be routed */
static void check_itrc_masked(void)
{
    uint32_t i, j;

    for (i = 0; i < ITRC_OUTX_SEL_COUNT; i++) {
        for (j = 0; j < ITRC_OUTX_SEL_OUTX_SELY_COUNT; j++)
            ck_assert_uint_eq(mock_itrc.OUT_SEL[i][j],
                    (ITRC_SEL(i, j) & ~ITRC_OUT_SEL_IN0_SELn_MASK) |
                    ITRC_OUT_SEL_IN0_SELn(ITRC_IN0_OFF));
    }
}

static int spc_calls;
static int gdet_calls;

status_t SPC_SetActiveModeDCDCRegulatorConfig(SPC_Type *base,
        const spc_active_mode_dcdc_option_t *option)
{
    (void)base;
    check_itrc_masked();
    ck_assert_int_eq(option->DCDCVoltage, kSPC_DCDC_OverdriveVoltage);
    ck_assert_int_eq(spc_calls++, 0);
    return kStatus_Success;
}

status_t SPC_SetActiveModeCoreLDORegulatorConfig(SPC_Type *base,
        const spc_active_mode_core_ldo_option_t *option)
{
    (void)base;
    check_itrc_masked();
    ck_assert_int_eq(option->CoreLDOVoltage, kSPC_CoreLDO_OverDriveVoltage);
    ck_assert_int_eq(spc_calls++, 1);
    return kStatus_Success;
}

void SPC_SetSRAMOperateVoltage(SPC_Type *base,
        const spc_sram_voltage_config_t *config)
{
    (void)base;
    check_itrc_masked();
    ck_assert_int_eq(config->operateVoltage, kSPC_sramOperateAt1P2V);
    ck_assert_int_eq(spc_calls++, 2);
}

status_t GDET_ReconfigureVoltageMode(GDET_Type *base,
        gdet_core_voltage_t voltage)
{
    check_itrc_masked();
    ck_assert_int_eq(spc_calls, 3);
    ck_assert_ptr_eq(base, gdet_calls == 0 ? GDET0 : GDET1);
    ck_assert_uint_eq((uint32_t)voltage, MCXN_GDET_1V2);
    gdet_calls++;
    return kStatus_Success;
}

static uint8_t data[3 * PAGE];

static void setup(void)
{
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
    uint32_t i;
    void *p;

#ifdef MAP_FIXED_NOREPLACE
    flags |= MAP_FIXED_NOREPLACE;
#else
    flags |= MAP_FIXED;
#endif
    p = mmap(flash, FLASH_TEST_SIZE, PROT_READ | PROT_WRITE, flags, -1, 0);
    ck_assert_ptr_eq(p, flash);
    memset(flash, 0xFF, FLASH_TEST_SIZE);
    memset(programmed, 0, sizeof(programmed));
    memset(&mock_syscon, 0, sizeof(mock_syscon));
    mock_primask = 0;
    mock_barriers = 0;
    program_status = erase_status = verify_status = kStatus_Success;
    reprogrammed = 0;
    program_calls = 0;
    for (i = 0; i < sizeof(data); i++)
        data[i] = (uint8_t)(i * 7U + 1U);
}

static void teardown(void)
{
    ck_assert_int_eq(reprogrammed, 0);
    ck_assert_uint_eq(mock_primask, 0);
    ck_assert_uint_eq(mock_syscon.LPCAC_CTRL &
            SYSCON_LPCAC_CTRL_CLR_LPCAC_MASK, 0);
    munmap(flash, FLASH_TEST_SIZE);
}

static void check_blank(uint32_t from, uint32_t to)
{
    for (; from < to; from++)
        ck_assert_uint_eq(flash[from], 0xFF);
}

/* Records smaller than a page, as the flash journal writes them */
START_TEST(test_write_records_in_page)
{
    uint32_t i;

    for (i = 0; i < 2 * PAGE; i += PHRASE)
        ck_assert_int_eq(hal_flash_write(FLASH_BASE_ADDR + i, data + i,
                    PHRASE), 0);
    ck_assert_mem_eq(flash, data, 2 * PAGE);
    check_blank(2 * PAGE, FLASH_TEST_SIZE);
}
END_TEST

START_TEST(test_write_across_pages)
{
    ck_assert_int_eq(hal_flash_write(FLASH_BASE_ADDR + PHRASE, data, 300), 0);
    check_blank(0, PHRASE);
    ck_assert_mem_eq(flash + PHRASE, data, 300);
    check_blank(PHRASE + 300, FLASH_TEST_SIZE);
}
END_TEST

START_TEST(test_write_unaligned)
{
    ck_assert_int_eq(hal_flash_write(FLASH_BASE_ADDR + PAGE + 5, data, 20), 0);
    check_blank(0, PAGE + 5);
    ck_assert_mem_eq(flash + PAGE + 5, data, 20);
    check_blank(PAGE + 25, FLASH_TEST_SIZE);
}
END_TEST

START_TEST(test_write_programmed_phrase)
{
    ck_assert_int_eq(hal_flash_write(FLASH_BASE_ADDR + PHRASE, data, 4), 0);
    program_calls = 0;
    ck_assert_int_eq(hal_flash_write(FLASH_BASE_ADDR + PHRASE + 4, data, 4),
            -1);
    ck_assert_int_eq(program_calls, 0);
    ck_assert_mem_eq(flash + PHRASE, data, 4);
    check_blank(PHRASE + 4, 2 * PHRASE);
}
END_TEST

START_TEST(test_write_secure_alias)
{
    ck_assert_uint_eq(mcxn_flash_offset(MCXN_FLASH_S_ALIAS + FLASH_BASE_ADDR),
            FLASH_BASE_ADDR);
}
END_TEST

START_TEST(test_erase)
{
    ck_assert_int_eq(hal_flash_write(FLASH_BASE_ADDR, data, PAGE), 0);
    ck_assert_int_eq(hal_flash_write(FLASH_BASE_ADDR + WOLFBOOT_SECTOR_SIZE,
                data, PAGE), 0);
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE_ADDR, WOLFBOOT_SECTOR_SIZE), 0);
    check_blank(0, WOLFBOOT_SECTOR_SIZE);
    ck_assert_mem_eq(flash + WOLFBOOT_SECTOR_SIZE, data, PAGE);
    ck_assert_int_eq(hal_flash_write(FLASH_BASE_ADDR, data, PAGE), 0);
    ck_assert_mem_eq(flash, data, PAGE);
}
END_TEST

/* A ROM error is reported with the cache dropped and the caller's interrupt
 * state restored */
START_TEST(test_rom_errors)
{
    status_t *status[] = { &program_status, &erase_status, &verify_status };
    uint32_t primask;
    int ret;

    for (primask = 0; primask < 2; primask++) {
        mock_primask = primask;
        mock_barriers = 0;
        *status[_i] = kStatus_Fail;
        if (_i == 0)
            ret = hal_flash_write(FLASH_BASE_ADDR, data, PAGE);
        else
            ret = hal_flash_erase(FLASH_BASE_ADDR, WOLFBOOT_SECTOR_SIZE);
        ck_assert_int_eq(ret, -1);
        ck_assert_uint_eq(mock_primask, primask);
        ck_assert_int_gt(mock_barriers, 0);
    }
    mock_primask = 0;
}
END_TEST

START_TEST(test_core_overdrive)
{
    uint32_t i, j;

    memset(&mock_itrc, 0, sizeof(mock_itrc));
    for (i = 0; i < ITRC_OUTX_SEL_COUNT; i++) {
        for (j = 0; j < ITRC_OUTX_SEL_OUTX_SELY_COUNT; j++)
            mock_itrc.OUT_SEL[i][j] = ITRC_SEL(i, j);
    }
    spc_calls = 0;
    gdet_calls = 0;
    mcxn_core_overdrive();
    ck_assert_int_eq(gdet_calls, 2);
    ck_assert_uint_eq(mock_itrc.STATUS, ITRC_STATUS_IN0_STATUS_MASK);
    for (i = 0; i < ITRC_OUTX_SEL_COUNT; i++) {
        for (j = 0; j < ITRC_OUTX_SEL_OUTX_SELY_COUNT; j++)
            ck_assert_uint_eq(mock_itrc.OUT_SEL[i][j], ITRC_SEL(i, j));
    }
}
END_TEST

int main(void)
{
    int fails;
    Suite *s = suite_create("mcxn-flash");
    TCase *tc = tcase_create("mcxn-flash");
    SRunner *sr;

    tcase_add_checked_fixture(tc, setup, teardown);
    tcase_add_test(tc, test_write_records_in_page);
    tcase_add_test(tc, test_write_across_pages);
    tcase_add_test(tc, test_write_unaligned);
    tcase_add_test(tc, test_write_programmed_phrase);
    tcase_add_test(tc, test_write_secure_alias);
    tcase_add_test(tc, test_erase);
    tcase_add_loop_test(tc, test_rom_errors, 0, 3);
    tcase_add_test(tc, test_core_overdrive);
    suite_add_tcase(s, tc);
    sr = srunner_create(s);
    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
