/* unit-imx-rt-cache.c
 *
 * Runs the cache handling of hal/imx_rt.c, as built for wolfBoot, against stubs
 * of the CMSIS cache functions and of the i.MX RT ROM API. The stubs log their
 * calls, so that the order can be checked.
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

#define SCB_CCR_DC_Msk                  (1UL << 16)
#define SCB_CCR_IC_Msk                  (1UL << 17)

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

typedef struct {
    uint32_t CCR;
} SCB_Type;

#define SECTOR        0x1000U
#define PAGE          CONFIG_FLASH_PAGE_SIZE
#define WRITE_OFFSET  0x40000U

static SCB_Type scb;
#define SCB (&scb)

static flexspi_nor_config_t flexspi_config;
static bootloader_api_entry_t *g_bootloaderTree;

static char events[256];
static uint8_t flash[4 * CONFIG_FLASH_PAGE_SIZE];   /* from WRITE_OFFSET */
static status_t rom_status;

static void event(const char *name)
{
    ck_assert_uint_lt(strlen(events) + strlen(name) + 1, sizeof(events));
    strcat(events, name);
    strcat(events, " ");
}

static void SCB_EnableICache(void)
{
    event("I-on");
    SCB->CCR |= SCB_CCR_IC_Msk;
}

static void SCB_DisableICache(void)
{
    event("I-off");
    SCB->CCR &= ~SCB_CCR_IC_Msk;
}

static void SCB_InvalidateICache(void)
{
    event("I-inv");
}

static void SCB_EnableDCache(void)
{
    event("D-on");
    SCB->CCR |= SCB_CCR_DC_Msk;
}

static void SCB_DisableDCache(void)
{
    event("D-off");
    SCB->CCR &= ~SCB_CCR_DC_Msk;
}

static void SCB_CleanInvalidateDCache(void)
{
    event("D-inv");
}

void ARM_MPU_Disable(void)
{
}

static void clock_init(void)
{
}

int wc_dcp_init(void)
{
    event("dcp");
    return 0;
}

static status_t rom_get_config(uint32_t instance, flexspi_nor_config_t *config,
    serial_nor_config_option_t *option)
{
    (void)instance;
    (void)config;
    (void)option;
    event("config");
    return kStatus_Success;
}

static status_t rom_init(uint32_t instance, flexspi_nor_config_t *config)
{
    (void)instance;
    (void)config;
    event("init");
    return kStatus_Success;
}

static void rom_clear_cache(uint32_t instance)
{
    (void)instance;
}

static status_t rom_program(uint32_t instance, flexspi_nor_config_t *config,
    uint32_t dst_addr, const uint32_t *src)
{
    (void)instance;
    (void)config;
    event("program");
    ck_assert_uint_ge(dst_addr, WRITE_OFFSET);
    ck_assert_uint_le(dst_addr - WRITE_OFFSET, sizeof(flash) - PAGE);
    memcpy(flash + (dst_addr - WRITE_OFFSET), src, PAGE);
    return rom_status;
}

static status_t rom_erase(uint32_t instance, flexspi_nor_config_t *config,
    uint32_t start, uint32_t lengthInBytes)
{
    (void)instance;
    (void)config;
    ck_assert_uint_eq(start, WRITE_OFFSET);
    ck_assert_uint_eq(lengthInBytes, SECTOR);
    event("erase");
    return rom_status;
}

static const flexspi_nor_driver_interface_t rom_driver = {
    .init = rom_init,
    .program = rom_program,
    .erase = rom_erase,
    .clear_cache = rom_clear_cache,
    .get_config = rom_get_config
};
static bootloader_api_entry_t rom_tree = { &rom_driver };

static void *copy_source(void *dst, const void *src, size_t len)
{
    event("copy");
    return memcpy(dst, src, len);
}

static int hal_flash_init(void);

#define memcpy copy_source
#include "imx_rt_cache_extract.h"
#undef memcpy

#ifdef WOLFSSL_IMXRT_DCP
#define INIT_EVENTS "dcp config init I-on "
#define INIT_CCR    SCB_CCR_IC_Msk
#else
#define INIT_EVENTS "config init I-on D-on "
#define INIT_CCR    (SCB_CCR_IC_Msk | SCB_CCR_DC_Msk)
#endif

static const struct {
    uint32_t ccr;
    const char *disable;
    const char *invalidate;
} cache_states[] = {
    { 0,                               "I-off ",       "I-inv " },
    { SCB_CCR_IC_Msk,                  "I-off ",       "I-inv " },
    { SCB_CCR_DC_Msk,                  "D-off I-off ", "I-inv D-inv " },
    { SCB_CCR_IC_Msk | SCB_CCR_DC_Msk, "D-off I-off ", "I-inv D-inv " }
};
#define CACHE_STATES (int)(sizeof(cache_states) / sizeof(cache_states[0]))

static void setup(void)
{
    memset(flash, 0, sizeof(flash));
    memset(events, 0, sizeof(events));
    g_bootloaderTree = &rom_tree;
    rom_status = kStatus_Success;
    SCB->CCR = 0;
}

START_TEST(test_init)
{
    char expected[sizeof(events)];

    g_bootloaderTree = NULL;
    SCB->CCR = cache_states[_i].ccr;
    hal_init();
    strcpy(expected, cache_states[_i].disable);
    strcat(expected, INIT_EVENTS);
    ck_assert_str_eq(events, expected);
    ck_assert_uint_eq(SCB->CCR, INIT_CCR);
}
END_TEST

START_TEST(test_prepare_boot)
{
    SCB->CCR = cache_states[_i].ccr;
    hal_prepare_boot();
    ck_assert_str_eq(events, cache_states[_i].disable);
    ck_assert_uint_eq(SCB->CCR, 0);
}
END_TEST

START_TEST(test_erase)
{
    char expected[sizeof(events)];

    SCB->CCR = cache_states[_i].ccr;
    strcpy(expected, "erase ");
    strcat(expected, cache_states[_i].invalidate);
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE + WRITE_OFFSET, SECTOR), 0);
    ck_assert_str_eq(events, expected);

    events[0] = '\0';
    rom_status = kStatus_Fail;
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE + WRITE_OFFSET, SECTOR), -1);
    ck_assert_str_eq(events, expected);
    ck_assert_uint_eq(SCB->CCR, cache_states[_i].ccr);
}
END_TEST

START_TEST(test_write)
{
    char expected[sizeof(events)];
    uint8_t data[3 * CONFIG_FLASH_PAGE_SIZE];
    const uint32_t len = 2 * PAGE + 100;
    uint32_t i;

    for (i = 0; i < sizeof(data); i++)
        data[i] = (uint8_t)(i % 251);
    SCB->CCR = cache_states[_i].ccr;
    expected[0] = '\0';
    for (i = 0; i < 3; i++) {
        strcat(expected, "copy program ");
        strcat(expected, cache_states[_i].invalidate);
    }
    ck_assert_int_eq(hal_flash_write(FLASH_BASE + WRITE_OFFSET, data,
        (int)len), 0);
    ck_assert_str_eq(events, expected);
    ck_assert_uint_eq(SCB->CCR, cache_states[_i].ccr);

    ck_assert_mem_eq(flash, data, len);
    for (i = len; i < 3 * PAGE; i++)
        ck_assert_uint_eq(flash[i], 0xFF);
    for (; i < sizeof(flash); i++)
        ck_assert_uint_eq(flash[i], 0);
}
END_TEST

START_TEST(test_write_error)
{
    char expected[sizeof(events)];
    uint8_t data[2 * CONFIG_FLASH_PAGE_SIZE] = { 0 };

    SCB->CCR = cache_states[_i].ccr;
    strcpy(expected, "copy program ");
    strcat(expected, cache_states[_i].invalidate);
    rom_status = kStatus_Fail;
    ck_assert_int_eq(hal_flash_write(FLASH_BASE + WRITE_OFFSET, data,
        (int)sizeof(data)), -1);
    ck_assert_str_eq(events, expected);
}
END_TEST

Suite *imx_rt_cache_suite(void)
{
    Suite *s = suite_create("imx-rt-cache");
    TCase *tc = tcase_create("imx-rt-cache");

    tcase_add_checked_fixture(tc, setup, NULL);
    tcase_add_loop_test(tc, test_init, 0, CACHE_STATES);
    tcase_add_loop_test(tc, test_prepare_boot, 0, CACHE_STATES);
    tcase_add_loop_test(tc, test_erase, 0, CACHE_STATES);
    tcase_add_loop_test(tc, test_write, 0, CACHE_STATES);
    tcase_add_loop_test(tc, test_write_error, 0, CACHE_STATES);

    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = imx_rt_cache_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);

    return fails;
}
