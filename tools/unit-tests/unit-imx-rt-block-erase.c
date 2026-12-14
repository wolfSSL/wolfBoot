/* unit-imx-rt-block-erase.c
 *
 * Runs the flash functions from hal/imx_rt.c against a model of the i.MX RT ROM
 * API and a serial NOR flash with 4 KB sectors and 64 KB blocks. The ROM model
 * follows NXP's fsl_romapi.h: the erase call aligns the range to sectorSize
 * and sends LUT sequence 5 once per sector.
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

#include "../../hal/imx_rt.h"

#define RAMFUNCTION
#define USE_GET_CONFIG
#define FLASH_BASE                      0x60000000UL
#define CONFIG_FLASH_FLEXSPI_INSTANCE   0
#define CONFIG_FLASH_PAGE_SIZE          256UL
#define CONFIG_SERIAL_CLK_FREQ          7
#define NOR_CMD_LUT_SEQ_IDX_ERASESECTOR 5
#define NOR_CMD_LUT_SEQ_IDX_ERASEBLOCK  8
#define FLEXSPI_CONFIG                  &flexspi_config

typedef int32_t status_t;
enum { kStatus_Success = 0, kStatus_Fail = 1 };

typedef struct {
    struct {
        uint8_t lutCustomSeqEnable;
        uint32_t lookupTable[64];
    } memConfig;
    uint32_t sectorSize;
    uint32_t blockSize;
} flexspi_nor_config_t;

typedef struct {
    struct {
        uint32_t U;
    } option0, option1;
} serial_nor_config_option_t;

typedef struct {
    status_t (*init)(uint32_t instance, flexspi_nor_config_t *config);
    status_t (*program)(uint32_t instance, flexspi_nor_config_t *config,
        uint32_t dst_addr, const uint32_t *src);
    status_t (*erase)(uint32_t instance, flexspi_nor_config_t *config,
        uint32_t start, uint32_t lengthInBytes);
    void (*clear_cache)(uint32_t instance);
    status_t (*update_lut)(uint32_t instance, uint32_t seqIndex,
        const uint32_t *lutBase, uint32_t seqNumber);
    status_t (*get_config)(uint32_t instance, flexspi_nor_config_t *config,
        serial_nor_config_option_t *option);
} flexspi_nor_driver_interface_t;

typedef struct {
    const flexspi_nor_driver_interface_t *flexSpiNorDriver;
} bootloader_api_entry_t;

#define SECTOR        0x1000U
#define BLOCK         0x10000U
#define FLASH_SECTORS 128U
#define LUT_ERASE     (4 * NOR_CMD_LUT_SEQ_IDX_ERASESECTOR)
#define LUT_BLOCK     (4 * NOR_CMD_LUT_SEQ_IDX_ERASEBLOCK)

static flexspi_nor_config_t flexspi_config;
static bootloader_api_entry_t *g_bootloaderTree;

static flexspi_nor_config_t rom_config;  /* what get_config() returns */
static uint32_t flexspi_lut[64];         /* LUT registers of the controller */
static uint8_t erased[FLASH_SECTORS];
static uint32_t cmd_count;
static uint32_t cmd_lut;                 /* LUT word of the last command */
static uint32_t cmd_seq[4];              /* LUT sequence of the last command */
static uint32_t program_count;
static uint32_t lut_updates;
static uint32_t lut_update_fail;         /* number of the update to fail */
static status_t erase_status, get_config_status, init_status;
static uint32_t invalidated_addr, invalidated_len;

static status_t rom_get_config(uint32_t instance, flexspi_nor_config_t *config,
    serial_nor_config_option_t *option)
{
    ck_assert_uint_eq(instance, CONFIG_FLASH_FLEXSPI_INSTANCE);
    ck_assert_uint_eq(option->option0.U, 0xC0000000 | CONFIG_SERIAL_CLK_FREQ);
    ck_assert_uint_eq(option->option1.U, 0);
    if (get_config_status == kStatus_Success)
        *config = rom_config;
    return get_config_status;
}

static status_t rom_init(uint32_t instance, flexspi_nor_config_t *config)
{
    ck_assert_uint_eq(instance, CONFIG_FLASH_FLEXSPI_INSTANCE);
    if (init_status == kStatus_Success) {
        memcpy(flexspi_lut, config->memConfig.lookupTable,
            sizeof(flexspi_lut));
    }
    return init_status;
}

static void rom_clear_cache(uint32_t instance)
{
    ck_assert_uint_eq(instance, CONFIG_FLASH_FLEXSPI_INSTANCE);
}

static status_t rom_program(uint32_t instance, flexspi_nor_config_t *config,
    uint32_t dst_addr, const uint32_t *src)
{
    (void)instance;
    (void)config;
    (void)dst_addr;
    (void)src;
    program_count++;
    return kStatus_Success;
}

static status_t rom_update_lut(uint32_t instance, uint32_t seqIndex,
    const uint32_t *lutBase, uint32_t seqNumber)
{
    ck_assert_uint_eq(instance, CONFIG_FLASH_FLEXSPI_INSTANCE);
    ck_assert_uint_eq(seqIndex, NOR_CMD_LUT_SEQ_IDX_ERASESECTOR);
    ck_assert_uint_eq(seqNumber, 1);
    if (++lut_updates == lut_update_fail)
        return kStatus_Fail;
    memcpy(&flexspi_lut[4 * seqIndex], lutBase, 4 * sizeof(uint32_t));
    return kStatus_Success;
}

static status_t rom_erase(uint32_t instance, flexspi_nor_config_t *config,
    uint32_t start, uint32_t lengthInBytes)
{
    uint32_t addr = start - (start % config->sectorSize);
    uint32_t end = start + lengthInBytes;
    uint32_t size, i;

    ck_assert_uint_eq(instance, CONFIG_FLASH_FLEXSPI_INSTANCE);
    /* Whichever copy of the LUT the ROM goes by, the command is the same */
    ck_assert_mem_eq(&flexspi_lut[LUT_ERASE],
        &config->memConfig.lookupTable[LUT_ERASE], 4 * sizeof(uint32_t));

    for (; addr < end; addr += config->sectorSize) {
        cmd_lut = flexspi_lut[LUT_ERASE];
        memcpy(cmd_seq, &flexspi_lut[LUT_ERASE], sizeof(cmd_seq));
        cmd_count++;
        size = memcmp(&flexspi_lut[LUT_ERASE],
            &rom_config.memConfig.lookupTable[LUT_ERASE],
            4 * sizeof(uint32_t)) == 0 ? SECTOR : BLOCK;
        for (i = 0; i < size / SECTOR; i++) {
            ck_assert_uint_lt((addr - (addr % size)) / SECTOR + i,
                FLASH_SECTORS);
            erased[(addr - (addr % size)) / SECTOR + i] = 1;
        }
    }
    return erase_status;
}

static const flexspi_nor_driver_interface_t rom_driver = {
    .init = rom_init,
    .program = rom_program,
    .erase = rom_erase,
    .clear_cache = rom_clear_cache,
    .update_lut = rom_update_lut,
    .get_config = rom_get_config
};
static bootloader_api_entry_t rom_tree = { &rom_driver };

static void DCACHE_InvalidateByRange(uint32_t address, uint32_t size_byte)
{
    invalidated_addr = address;
    invalidated_len = size_byte;
}

#include "imx_rt_erase_extract.h"

static void setup(void)
{
    memset(&flexspi_config, 0, sizeof(flexspi_config));
    memset(&rom_config, 0, sizeof(rom_config));
    rom_config.memConfig.lookupTable[LUT_ERASE] = 0x08180420;
    rom_config.memConfig.lookupTable[LUT_BLOCK] = 0x081804D8;
    rom_config.sectorSize = SECTOR;
    rom_config.blockSize = BLOCK;
    g_bootloaderTree = NULL;
    memset(erased, 0, sizeof(erased));
    cmd_count = 0;
    cmd_lut = 0;
    program_count = 0;
    lut_updates = 0;
    lut_update_fail = 0;
    erase_status = kStatus_Success;
    get_config_status = kStatus_Success;
    init_status = kStatus_Success;
}

/* Erase and check the number of commands, the command, that exactly the
 * sectors from "first" to "first + count" are erased, and that the
 * configuration from the ROM is in place afterwards */
static void check_erase(uint32_t offset, uint32_t len, uint32_t commands,
    uint32_t lut, uint32_t first, uint32_t count)
{
    uint32_t i;

    cmd_count = 0;
    memset(erased, 0, sizeof(erased));
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE + offset, (int)len), 0);
    ck_assert_uint_eq(cmd_count, commands);
    ck_assert_uint_eq(cmd_lut, lut);
    for (i = 0; i < FLASH_SECTORS; i++)
        ck_assert_uint_eq(erased[i], (i >= first && i < first + count));
    ck_assert_mem_eq(&rom_config, &flexspi_config, sizeof(rom_config));
    ck_assert_mem_eq(flexspi_lut, flexspi_config.memConfig.lookupTable,
        sizeof(flexspi_lut));
    ck_assert_uint_le(invalidated_addr, FLASH_BASE + offset);
    ck_assert_uint_ge(invalidated_addr + invalidated_len,
        FLASH_BASE + offset + len);
}

START_TEST(test_one_block)
{
    check_erase(0x40000, BLOCK, 1, 0x081804D8, 64, 16);
}
END_TEST

START_TEST(test_multi_block)
{
    check_erase(0x20000, 3 * BLOCK, 3, 0x081804D8, 32, 48);
}
END_TEST

START_TEST(test_one_sector)
{
    check_erase(0x40000, SECTOR, 1, 0x08180420, 64, 1);
    check_erase(0x4F000, SECTOR, 1, 0x08180420, 79, 1);
    ck_assert_uint_eq(lut_updates, 0);
}
END_TEST

START_TEST(test_sector_after_block)
{
    check_erase(0x40000, BLOCK, 1, 0x081804D8, 64, 16);
    check_erase(0x50000, SECTOR, 1, 0x08180420, 80, 1);
}
END_TEST

/* WOLFBOOT_FLASH_ERASE_UNIT may be smaller than a sector */
START_TEST(test_sub_sector)
{
    check_erase(0x40000, 256, 1, 0x08180420, 64, 1);
    check_erase(0x40100, 256, 1, 0x08180420, 64, 1);
}
END_TEST

START_TEST(test_unaligned)
{
    /* Block length, not block aligned */
    check_erase(0x41000, BLOCK, 16, 0x08180420, 65, 16);
    /* Block aligned, not a multiple of a block */
    check_erase(0x40000, BLOCK + SECTOR, 17, 0x08180420, 64, 17);
    check_erase(0x40000, BLOCK - SECTOR, 15, 0x08180420, 64, 15);
    ck_assert_uint_eq(lut_updates, 0);
}
END_TEST

START_TEST(test_empty)
{
    check_erase(0x40000, 0, 0, 0, 0, 0);
    ck_assert_uint_eq(lut_updates, 0);
}
END_TEST

START_TEST(test_4byte_address)
{
    rom_config.memConfig.lookupTable[LUT_ERASE] = 0x08200421;
    rom_config.memConfig.lookupTable[LUT_BLOCK] = 0x082004DC;
    check_erase(0x40000, BLOCK, 1, 0x082004DC, 64, 16);
    check_erase(0x40000, SECTOR, 1, 0x08200421, 64, 1);
}
END_TEST

START_TEST(test_configured_command)
{
    uint32_t i;

    rom_config.memConfig.lookupTable[LUT_BLOCK] = 0x08180452;
    check_erase(0x40000, BLOCK, 1, 0x08180452, 64, 16);
    check_erase(0x50000, SECTOR, 1, 0x08180420, 80, 1);

    /* All four words of the sequences are used and restored */
    for (i = 1; i < 4; i++) {
        rom_config.memConfig.lookupTable[LUT_ERASE + i] = 0x50 + i;
        rom_config.memConfig.lookupTable[LUT_BLOCK + i] = 0x80 + i;
    }
    g_bootloaderTree = NULL;
    check_erase(0x40000, BLOCK, 1, 0x08180452, 64, 16);
    ck_assert_mem_eq(cmd_seq, &rom_config.memConfig.lookupTable[LUT_BLOCK],
        sizeof(cmd_seq));
    check_erase(0x50000, SECTOR, 1, 0x08180420, 80, 1);
}
END_TEST

static const uint32_t unusable_luts[] = {
    0,              /* empty sequence */
    0x08180420,     /* sector erase command */
    0x00000460,     /* command without an address */
    0x082004DC      /* 32-bit address, sector erase has 24-bit */
};

START_TEST(test_unusable_command)
{
    rom_config.memConfig.lookupTable[LUT_BLOCK] = unusable_luts[_i];
    check_erase(0x40000, BLOCK, 16, 0x08180420, 64, 16);
    ck_assert_uint_eq(lut_updates, 0);
}
END_TEST

START_TEST(test_unknown_config)
{
    rom_config.memConfig.lutCustomSeqEnable = 1;
    check_erase(0x40000, BLOCK, 16, 0x08180420, 64, 16);
    rom_config.memConfig.lutCustomSeqEnable = 0;

    rom_config.blockSize = 0;
    g_bootloaderTree = NULL;
    check_erase(0x40000, BLOCK, 16, 0x08180420, 64, 16);
    rom_config.blockSize = 0x8000;
    g_bootloaderTree = NULL;
    check_erase(0x40000, BLOCK, 16, 0x08180420, 64, 16);
    rom_config.blockSize = 0x40000;
    g_bootloaderTree = NULL;
    check_erase(0x40000, 4 * BLOCK, 64, 0x08180420, 64, 64);
    ck_assert_uint_eq(lut_updates, 0);

    /* Uniform 64 KB sectors */
    rom_config.sectorSize = BLOCK;
    rom_config.blockSize = BLOCK;
    g_bootloaderTree = NULL;
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE + 0x40000, BLOCK), 0);
    ck_assert_uint_eq(cmd_lut, 0x08180420);
    ck_assert_uint_eq(lut_updates, 0);
}
END_TEST

START_TEST(test_erase_error)
{
    erase_status = kStatus_Fail;
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE + 0x40000, BLOCK), -1);
    ck_assert_uint_eq(cmd_count, 1);
    erase_status = kStatus_Success;
    check_erase(0x50000, SECTOR, 1, 0x08180420, 80, 1);
}
END_TEST

START_TEST(test_lut_update_error)
{
    /* Block command not loaded: erase by sector */
    lut_update_fail = 1;
    check_erase(0x40000, BLOCK, 16, 0x08180420, 64, 16);

    /* Sector command not restored: fail, and reload before the next erase */
    lut_updates = 0;
    lut_update_fail = 2;
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE + 0x40000, BLOCK), -1);
    check_erase(0x40000, SECTOR, 1, 0x08180420, 64, 1);
}
END_TEST

/* Neither an erase nor a write reaches the flash until hal_flash_init() works */
static void check_init_error(status_t *status)
{
    uint8_t data = 0;

    *status = kStatus_Fail;
    cmd_count = 0;
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE + 0x40000, SECTOR), -1);
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE + 0x40000, BLOCK), -1);
    ck_assert_int_eq(hal_flash_write(FLASH_BASE + 0x40000, &data, 1), -1);
    ck_assert_uint_eq(cmd_count, 0);
    ck_assert_uint_eq(program_count, 0);

    *status = kStatus_Success;
    check_erase(0x40000, SECTOR, 1, 0x08180420, 64, 1);
    ck_assert_int_eq(hal_flash_write(FLASH_BASE + 0x40000, &data, 1), 0);
    ck_assert_uint_eq(program_count, 1);
    check_erase(0x40000, BLOCK, 1, 0x081804D8, 64, 16);
}

START_TEST(test_init_error)
{
    check_init_error(_i == 0 ? &get_config_status : &init_status);
}
END_TEST

START_TEST(test_lut_restore_and_init_error)
{
    lut_update_fail = 2;
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE + 0x40000, BLOCK), -1);
    ck_assert_uint_eq(cmd_count, 1);
    check_init_error(_i == 0 ? &get_config_status : &init_status);
}
END_TEST

Suite *imx_rt_block_erase_suite(void)
{
    Suite *s = suite_create("imx-rt-block-erase");
    TCase *tc = tcase_create("imx-rt-block-erase");

    tcase_add_checked_fixture(tc, setup, NULL);
    tcase_add_test(tc, test_one_block);
    tcase_add_test(tc, test_multi_block);
    tcase_add_test(tc, test_one_sector);
    tcase_add_test(tc, test_sector_after_block);
    tcase_add_test(tc, test_sub_sector);
    tcase_add_test(tc, test_unaligned);
    tcase_add_test(tc, test_empty);
    tcase_add_test(tc, test_4byte_address);
    tcase_add_test(tc, test_configured_command);
    tcase_add_loop_test(tc, test_unusable_command, 0,
        (int)(sizeof(unusable_luts) / sizeof(unusable_luts[0])));
    tcase_add_test(tc, test_unknown_config);
    tcase_add_test(tc, test_erase_error);
    tcase_add_test(tc, test_lut_update_error);
    tcase_add_loop_test(tc, test_init_error, 0, 2);
    tcase_add_loop_test(tc, test_lut_restore_and_init_error, 0, 2);

    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = imx_rt_block_erase_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);

    return fails;
}
