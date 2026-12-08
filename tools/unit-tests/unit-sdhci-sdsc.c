/* unit-sdhci-sdsc.c
 *
 * Standard-capacity (SDSC, <= 2 GB) SD cards in src/sdhci.c: the block
 * length the SCR read sets with CMD16 must be put back to 512 (SDHC/SDXC
 * ignore CMD16, SDSC keeps it for every later read), and data commands
 * must carry a byte address when OCR CCS is clear. A card without CMD6
 * (SCR SD_SPEC 0) or without SDR25 must still initialize, at default
 * speed; a CMD6 that fails or stays busy must fail the init.
 *
 * The real driver is compiled from the generated sdhci_host.c (see the
 * Makefile); the controller is scripted through the host register file.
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

#include "sdhci.h"
#include "disk.h"

static uint32_t g_sdhci_regs[0x400 / sizeof(uint32_t)];

/* Every command issued: index and argument, in order. */
#define CMD_LOG_MAX 256
static uint32_t g_cmd_idx[CMD_LOG_MAX];
static uint32_t g_cmd_arg[CMD_LOG_MAX];
static uint32_t g_cmd_count;

/* Position in the command log when the stubbed SCR read ran. */
static int g_scr_at;

/* OCR the card reports once ready. */
static uint32_t g_ocr;

/* SCR SD_SPEC the card reports: 0 = SD 1.0x, 2 = SD 2.00 and up. */
static uint8_t g_sd_spec;

/* How the card answers the CMD6 check and the CMD6 switch. */
enum cmd6_answer {
    CMD6_SUPPORTED,
    CMD6_UNSUPPORTED,
    CMD6_BUSY,
    CMD6_XFER_ERROR
};
static enum cmd6_answer g_cmd6_check;
static enum cmd6_answer g_cmd6_switch;
static int g_cmd6_count;

/* First data read disk_read() issued: command and destination. */
static int g_read_cmd;
static void *g_read_dst;

uint32_t sdhci_reg_read(uint32_t offset)
{
    return g_sdhci_regs[offset / sizeof(uint32_t)];
}

void sdhci_reg_write(uint32_t offset, uint32_t val)
{
    if (offset == SDHCI_SRS12) {
        g_sdhci_regs[offset / sizeof(uint32_t)] &= ~val;
        return;
    }
    g_sdhci_regs[offset / sizeof(uint32_t)] = val;

    /* Line resets complete at once and the internal clock is stable. */
    if (offset == SDHCI_SRS11) {
        g_sdhci_regs[offset / sizeof(uint32_t)] &=
            ~(uint32_t)SDHCI_SRS11_RESET_DAT_CMD;
        g_sdhci_regs[offset / sizeof(uint32_t)] |= SDHCI_SRS11_ICS;
    }

    if (offset == SDHCI_SRS03) {
        uint32_t idx = (val & SDHCI_SRS03_CIDX_MASK) >> SDHCI_SRS03_CIDX_SHIFT;

        ck_assert_uint_lt(g_cmd_count, CMD_LOG_MAX);
        g_cmd_idx[g_cmd_count] = idx;
        g_cmd_arg[g_cmd_count] = g_sdhci_regs[SDHCI_SRS02 / sizeof(uint32_t)];
        g_cmd_count++;

        g_sdhci_regs[SDHCI_SRS12 / sizeof(uint32_t)] |= SDHCI_SRS12_CC;
        if (idx == SD_ACMD41_SEND_OP_COND)
            g_sdhci_regs[SDHCI_SRS04 / sizeof(uint32_t)] = g_ocr;
        else
            g_sdhci_regs[SDHCI_SRS04 / sizeof(uint32_t)] = (1U << 8);
        /* Data commands end at once with a data timeout: only the
         * command and its argument are under test. */
        if ((val & SDHCI_SRS03_DPS) != 0)
            g_sdhci_regs[SDHCI_SRS12 / sizeof(uint32_t)] |=
                SDHCI_SRS12_EINT | SDHCI_SRS12_EDT;
    }
}

static uint64_t g_timer_us;
uint64_t hal_get_timer_us(void)
{
    g_timer_us += 1000;
    return g_timer_us;
}

void sdhci_platform_wdt_pet(void)
{
}

void sdhci_platform_init(void)
{
}

void sdhci_platform_irq_init(void)
{
}

void sdhci_platform_set_bus_mode(int is_emmc)
{
    (void)is_emmc;
}

#include "sdhci_host.c"

/* The SCR read succeeds; CMD6 answers as g_cmd6_check and g_cmd6_switch
 * say. */
int sdhci_read(uint32_t cmd_index, uint32_t block_addr, uint32_t *dst,
    uint32_t sz)
{
    if (cmd_index == MMC_CMD17_READ_SINGLE ||
            cmd_index == MMC_CMD18_READ_MULTIPLE) {
        if (g_read_cmd < 0) {
            g_read_cmd = (int)cmd_index;
            g_read_dst = dst;
        }
        memset(dst, 0, sz);
        return 0;
    }
    if (cmd_index == SD_ACMD51_SEND_SCR) {
        memset(dst, 0, sz);
        ((uint8_t *)dst)[0] = g_sd_spec;
        g_scr_at = (int)g_cmd_count;
        return 0;
    }
    if (cmd_index == SD_CMD6_SWITCH_FUNC) {
        enum cmd6_answer answer =
            ((block_addr & SDCARD_SWITCH_FUNC_MODE_SWITCH) != 0) ?
            g_cmd6_switch : g_cmd6_check;
        uint8_t *func_status = (uint8_t *)dst;

        g_cmd6_count++;
        if (answer == CMD6_XFER_ERROR)
            return -1;
        memset(dst, 0, sz);
        if (answer != CMD6_UNSUPPORTED)
            func_status[13] = 1U << SDCARD_SWITCH_ACCESS_MODE_SDR25;
        if (answer == CMD6_BUSY) {
            func_status[17] = 1;
            func_status[29] = 1U << SDCARD_SWITCH_ACCESS_MODE_SDR25;
        }
        return 0;
    }
    return -1;
}

static void setup(void)
{
    memset(g_sdhci_regs, 0, sizeof(g_sdhci_regs));
    /* 200 MHz base clock */
    g_sdhci_regs[SDHCI_SRS16 / sizeof(uint32_t)] = SDHCI_SRS16_VS33 |
        (200U << SDHCI_SRS16_BCSDCLK_SHIFT);
    g_sdhci_regs[SDHCI_SRS09 / sizeof(uint32_t)] = SDHCI_SRS09_DAT0_LVL;
    g_cmd_count = 0;
    g_scr_at = -1;
    g_timer_us = 0;
    g_sd_byte_addr = 0;
    g_sd_spec = 2;
    g_cmd6_check = CMD6_SUPPORTED;
    g_cmd6_switch = CMD6_SUPPORTED;
    g_cmd6_count = 0;
    g_read_cmd = -1;
    g_read_dst = NULL;
}

static void teardown(void)
{
}

/* SD clock divider field: base / (2 * div) */
static uint32_t sd_clk_div(void)
{
    return (g_sdhci_regs[SDHCI_SRS11 / sizeof(uint32_t)] &
        SDHCI_SRS11_SDCFSL_MASK) >> SDHCI_SRS11_SDCFSL_SHIFT;
}

static int find_cmd(uint32_t idx, int from)
{
    int i;
    for (i = from; i < (int)g_cmd_count; i++) {
        if (g_cmd_idx[i] == idx)
            return i;
    }
    return -1;
}

START_TEST(test_sdsc_init_restores_block_length)
{
    int at;

    g_ocr = SDCARD_REG_OCR_READY | SDCARD_REG_OCR_3_3_3_4;  /* CCS clear */
    g_sd_spec = 0;
    g_cmd6_check = CMD6_XFER_ERROR;
    ck_assert_int_eq(sdcard_card_full_init(), 0);

    ck_assert_int_ge(g_scr_at, 0);
    at = find_cmd(SD_CMD16, g_scr_at);
    ck_assert_int_ge(at, 0);
    ck_assert_uint_eq(g_cmd_arg[at], SDHCI_BLOCK_SIZE);
    ck_assert_int_eq(g_sd_byte_addr, 1);
    /* SD 1.0x: no CMD6, default speed, 200 MHz / 8 = 25 MHz */
    ck_assert_int_eq(g_cmd6_count, 0);
    ck_assert_uint_eq(sd_clk_div(), 4);
}
END_TEST

START_TEST(test_high_speed_init_sets_50mhz)
{
    g_ocr = SDCARD_REG_OCR_READY | SDCARD_REG_OCR_CCS | SDCARD_REG_OCR_3_3_3_4;
    ck_assert_int_eq(sdcard_card_full_init(), 0);
    ck_assert_int_eq(g_cmd6_count, 2);
    /* 200 MHz / 4 = 50 MHz */
    ck_assert_uint_eq(sd_clk_div(), 2);
}
END_TEST

START_TEST(test_sdhc_init_block_addressed)
{
    g_ocr = SDCARD_REG_OCR_READY | SDCARD_REG_OCR_CCS | SDCARD_REG_OCR_3_3_3_4;
    ck_assert_int_eq(sdcard_card_full_init(), 0);

    ck_assert_int_ge(g_scr_at, 0);
    ck_assert_int_eq(g_sd_byte_addr, 0);
}
END_TEST

START_TEST(test_cmd6_unsupported_stays_default_speed)
{
    g_ocr = SDCARD_REG_OCR_READY | SDCARD_REG_OCR_CCS | SDCARD_REG_OCR_3_3_3_4;
    g_cmd6_check = CMD6_UNSUPPORTED;
    ck_assert_int_eq(sdcard_card_full_init(), 0);
    ck_assert_int_eq(g_cmd6_count, 1);
    ck_assert_uint_eq(sd_clk_div(), 4);
}
END_TEST

START_TEST(test_cmd6_check_transfer_error_fails_init)
{
    g_ocr = SDCARD_REG_OCR_READY | SDCARD_REG_OCR_CCS | SDCARD_REG_OCR_3_3_3_4;
    g_cmd6_check = CMD6_XFER_ERROR;
    ck_assert_int_lt(sdcard_card_full_init(), 0);
}
END_TEST

START_TEST(test_cmd6_check_busy_fails_init)
{
    g_ocr = SDCARD_REG_OCR_READY | SDCARD_REG_OCR_CCS | SDCARD_REG_OCR_3_3_3_4;
    g_cmd6_check = CMD6_BUSY;
    ck_assert_int_lt(sdcard_card_full_init(), 0);
}
END_TEST

/* The check passed, so any answer but success to the switch is an error. */
START_TEST(test_cmd6_switch_failure_fails_init)
{
    g_ocr = SDCARD_REG_OCR_READY | SDCARD_REG_OCR_CCS | SDCARD_REG_OCR_3_3_3_4;
    g_cmd6_switch = (enum cmd6_answer)_i;
    ck_assert_int_lt(sdcard_card_full_init(), 0);
}
END_TEST

/* Built with SDHCI_DMA_ALIGN=32: a buffer on a cache line goes straight
 * to the controller, one that shares a line goes through the bounce block. */
START_TEST(test_disk_read_aligned_buffer_direct)
{
    static uint8_t buf[4 * SDHCI_BLOCK_SIZE + 32] __attribute__((aligned(32)));

    ck_assert_int_eq(disk_read(0, 0, 4 * SDHCI_BLOCK_SIZE, buf), 0);
    ck_assert_int_eq(g_read_cmd, MMC_CMD18_READ_MULTIPLE);
    ck_assert_ptr_eq(g_read_dst, buf);
}
END_TEST

START_TEST(test_disk_read_unaligned_buffer_bounced)
{
    static uint8_t buf[4 * SDHCI_BLOCK_SIZE + 32] __attribute__((aligned(32)));

    ck_assert_int_eq(disk_read(0, 0, 4 * SDHCI_BLOCK_SIZE, buf + 4), 0);
    ck_assert_int_eq(g_read_cmd, MMC_CMD17_READ_SINGLE);
    ck_assert_ptr_ne(g_read_dst, buf + 4);
}
END_TEST

START_TEST(test_sdsc_read_uses_byte_address)
{
    uint32_t buf[SDHCI_BLOCK_SIZE / sizeof(uint32_t)];
    int at;

    g_sd_byte_addr = 1;
    (void)sdhci_read_hw(MMC_CMD17_READ_SINGLE, 0x1234, buf, sizeof(buf));

    at = find_cmd(MMC_CMD17_READ_SINGLE, 0);
    ck_assert_int_ge(at, 0);
    ck_assert_uint_eq(g_cmd_arg[at], 0x1234U * SDHCI_BLOCK_SIZE);
}
END_TEST

START_TEST(test_sdhc_read_uses_block_number)
{
    uint32_t buf[SDHCI_BLOCK_SIZE / sizeof(uint32_t)];
    int at;

    g_sd_byte_addr = 0;
    (void)sdhci_read_hw(MMC_CMD17_READ_SINGLE, 0x1234, buf, sizeof(buf));

    at = find_cmd(MMC_CMD17_READ_SINGLE, 0);
    ck_assert_int_ge(at, 0);
    ck_assert_uint_eq(g_cmd_arg[at], 0x1234U);
}
END_TEST

START_TEST(test_sdsc_multiblock_read_uses_byte_address)
{
    uint32_t buf[2 * SDHCI_BLOCK_SIZE / sizeof(uint32_t)];
    int at;

    g_sd_byte_addr = 1;
    (void)sdhci_read_hw(MMC_CMD18_READ_MULTIPLE, 0x1234, buf, sizeof(buf));

    at = find_cmd(MMC_CMD18_READ_MULTIPLE, 0);
    ck_assert_int_ge(at, 0);
    ck_assert_uint_eq(g_cmd_arg[at], 0x1234U * SDHCI_BLOCK_SIZE);
}
END_TEST

START_TEST(test_sdsc_write_uses_byte_address)
{
    uint32_t buf[2 * SDHCI_BLOCK_SIZE / sizeof(uint32_t)];
    int at;

    memset(buf, 0, sizeof(buf));
    g_sd_byte_addr = 1;
    (void)sdhci_write(MMC_CMD24_WRITE_SINGLE, 0x1234, buf, SDHCI_BLOCK_SIZE);
    (void)sdhci_write(MMC_CMD25_WRITE_MULTIPLE, 0x2000, buf, sizeof(buf));

    at = find_cmd(MMC_CMD24_WRITE_SINGLE, 0);
    ck_assert_int_ge(at, 0);
    ck_assert_uint_eq(g_cmd_arg[at], 0x1234U * SDHCI_BLOCK_SIZE);
    at = find_cmd(MMC_CMD25_WRITE_MULTIPLE, 0);
    ck_assert_int_ge(at, 0);
    ck_assert_uint_eq(g_cmd_arg[at], 0x2000U * SDHCI_BLOCK_SIZE);
}
END_TEST

/* The last block whose byte address fits 32 bits is still issued. */
START_TEST(test_sdsc_largest_block_accepted)
{
    uint32_t buf[SDHCI_BLOCK_SIZE / sizeof(uint32_t)];
    int at;

    g_sd_byte_addr = 1;
    (void)sdhci_read_hw(MMC_CMD17_READ_SINGLE, 0x007FFFFF, buf, sizeof(buf));

    at = find_cmd(MMC_CMD17_READ_SINGLE, 0);
    ck_assert_int_ge(at, 0);
    ck_assert_uint_eq(g_cmd_arg[at], 0xFFFFFE00U);
}
END_TEST

/* A block number whose byte address does not fit 32 bits is beyond any
 * SDSC card: it must fail without issuing a command, not wrap. */
START_TEST(test_sdsc_out_of_range_block_rejected)
{
    uint32_t buf[SDHCI_BLOCK_SIZE / sizeof(uint32_t)];
    int ret;

    g_sd_byte_addr = 1;
    ret = sdhci_read_hw(MMC_CMD17_READ_SINGLE, 0x00800000, buf, sizeof(buf));

    ck_assert_int_ne(ret, 0);
    ck_assert_int_lt(find_cmd(MMC_CMD17_READ_SINGLE, 0), 0);
}
END_TEST

Suite *sdhci_sdsc_suite(void)
{
    Suite *s = suite_create("sdhci-sdsc");
    TCase *tc = tcase_create("sdsc");

    tcase_add_checked_fixture(tc, setup, teardown);
    tcase_add_test(tc, test_sdsc_init_restores_block_length);
    tcase_add_test(tc, test_sdhc_init_block_addressed);
    tcase_add_test(tc, test_cmd6_unsupported_stays_default_speed);
    tcase_add_test(tc, test_cmd6_check_transfer_error_fails_init);
    tcase_add_test(tc, test_cmd6_check_busy_fails_init);
    tcase_add_loop_test(tc, test_cmd6_switch_failure_fails_init,
        CMD6_UNSUPPORTED, CMD6_XFER_ERROR + 1);
    tcase_add_test(tc, test_high_speed_init_sets_50mhz);
    tcase_add_test(tc, test_disk_read_aligned_buffer_direct);
    tcase_add_test(tc, test_disk_read_unaligned_buffer_bounced);
    tcase_add_test(tc, test_sdsc_read_uses_byte_address);
    tcase_add_test(tc, test_sdhc_read_uses_block_number);
    tcase_add_test(tc, test_sdsc_multiblock_read_uses_byte_address);
    tcase_add_test(tc, test_sdsc_write_uses_byte_address);
    tcase_add_test(tc, test_sdsc_largest_block_accepted);
    tcase_add_test(tc, test_sdsc_out_of_range_block_rejected);
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = sdhci_sdsc_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
