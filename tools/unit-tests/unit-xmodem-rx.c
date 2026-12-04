/* unit-xmodem-rx.c
 *
 * Unit tests for the XMODEM-CRC receiver of the S32K1xx / MCX E247 test-app
 * (test-app/xmodem_rx.c): image size limits, blocks past the image,
 * duplicate blocks after a lost ACK, CRC errors and flash write failures.
 * The UART, the LED, the tick counter and the flash are mocks; each test
 * queues what the sender transmits and checks the receiver's answers and
 * what it wrote.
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

/* A small update partition: 8 KB, its last 1 KB sector for the trailer,
 * so images up to 7 KB (56 blocks) fit */
#define WOLFBOOT_PARTITION_SIZE             0x2000U
#define WOLFBOOT_SECTOR_SIZE                0x400U
#define WOLFBOOT_TRAILER_SECTORS            1U
#define WOLFBOOT_PARTITION_UPDATE_ADDRESS   0x10000U
#define IMAGE_HEADER_SIZE                   256U
#define APP_RAMFUNCTION

#define MAX_BLOCKS  ((WOLFBOOT_PARTITION_SIZE - \
    WOLFBOOT_TRAILER_SECTORS * WOLFBOOT_SECTOR_SIZE) / 128U)

static volatile uint32_t jiffies;

static uint8_t mock_in[(MAX_BLOCKS + 8U) * 133U];
static uint32_t mock_in_len;
static uint32_t mock_in_pos;
static int mock_idle;                   /* reads in a row with no data */
static uint8_t mock_out[1024];
static uint32_t mock_out_len;
static uint8_t mock_flash[WOLFBOOT_PARTITION_SIZE];
static int mock_writes;
static int mock_fail_write;             /* fail this write (1-based), 0 never */

static void APP_RAMFUNCTION led_red_on(void)
{
}

static void APP_RAMFUNCTION led_red_off(void)
{
}

void uart_tx(uint8_t byte)
{
    if (mock_out_len < sizeof(mock_out))
        mock_out[mock_out_len++] = byte;
}

/* What the sender transmitted, at most 17 bytes per read like a UART FIFO.
 * With nothing left, time out: the tick jumps past the receiver's timeout. */
static int uart_rx_isr(uint8_t *buf, int max_len)
{
    int n = 0;

    if (mock_in_pos >= mock_in_len) {
        mock_idle++;
        ck_assert_msg(mock_idle < 4, "receiver waits for more input");
        jiffies += 1001U;
        return 0;
    }
    mock_idle = 0;
    while (n < max_len && n < 17 && mock_in_pos < mock_in_len)
        buf[n++] = mock_in[mock_in_pos++];
    return n;
}

int hal_flash_write(uint32_t address, const uint8_t *data, int len)
{
    mock_writes++;
    if (mock_writes == mock_fail_write)
        return -1;
    ck_assert_uint_ge(address, WOLFBOOT_PARTITION_UPDATE_ADDRESS);
    ck_assert_uint_le(address - WOLFBOOT_PARTITION_UPDATE_ADDRESS + (uint32_t)len,
        WOLFBOOT_PARTITION_SIZE);
    memcpy(mock_flash + (address - WOLFBOOT_PARTITION_UPDATE_ADDRESS), data,
        (size_t)len);
    return 0;
}

#include "../../test-app/xmodem_rx.c"

/* ---- helpers ---- */

static void setup(void)
{
    jiffies = 0;
    mock_in_len = 0;
    mock_in_pos = 0;
    mock_idle = 0;
    mock_out_len = 0;
    memset(mock_flash, 0xFF, sizeof(mock_flash));
    mock_writes = 0;
    mock_fail_write = 0;
}

/* Content of block n (1-based) of an image of img_size bytes after its
 * header */
static void block_data(uint8_t *d, uint32_t n, uint32_t img_size)
{
    uint32_t i;

    for (i = 0; i < 128U; i++)
        d[i] = (uint8_t)(n * 31U + i);
    if (n == 1U)
        memcpy(d + 4, &img_size, sizeof(img_size));  /* header size field */
}

/* Queue block n as the sender transmits it */
static void send_block(uint32_t n, uint32_t img_size, int bad_crc)
{
    uint8_t *p = mock_in + mock_in_len;
    uint16_t crc;

    ck_assert_uint_le(mock_in_len + 133U, sizeof(mock_in));
    p[0] = XSOH;
    p[1] = (uint8_t)n;
    p[2] = (uint8_t)~n;
    block_data(p + 3, n, img_size);
    crc = crc16_ccitt(p + 3, 128);
    if (bad_crc)
        crc ^= 1U;
    p[131] = (uint8_t)(crc >> 8);
    p[132] = (uint8_t)crc;
    mock_in_len += 133U;
}

static void send_eot(void)
{
    mock_in[mock_in_len++] = XEOT;
}

static int count_out(uint8_t c)
{
    uint32_t i;
    int n = 0;

    for (i = 0; i < mock_out_len; i++) {
        if (mock_out[i] == c)
            n++;
    }
    return n;
}

/* Blocks 1..blocks are in flash */
static void check_flash(uint32_t blocks, uint32_t img_size)
{
    uint8_t d[128];
    uint32_t n;

    for (n = 1; n <= blocks; n++) {
        block_data(d, n, img_size);
        ck_assert_int_eq(memcmp(mock_flash + (n - 1U) * 128U, d, 128), 0);
    }
    for (n = blocks * 128U; n < sizeof(mock_flash); n++)
        ck_assert_uint_eq(mock_flash[n], 0xFF);
}

static int run(xmodem_state_t *st)
{
    int ret = xmodem_receive_ram(st);

    ck_assert_int_eq(st->result, ret);
    return ret;
}

/* ---- tests ---- */

/* An image that fills the partition up to its trailer */
START_TEST(test_image_at_max_size)
{
    xmodem_state_t st;
    uint32_t img = MAX_BLOCKS * 128U - IMAGE_HEADER_SIZE;
    uint32_t n;

    setup();
    for (n = 1; n <= MAX_BLOCKS; n++)
        send_block(n, img, 0);
    send_eot();
    ck_assert_int_eq(run(&st), 0);
    ck_assert_uint_eq(st.dst_offset, MAX_BLOCKS * 128U);
    ck_assert_int_eq(count_out(XACK), (int)MAX_BLOCKS + 1);
    ck_assert_int_eq(count_out(XCAN), 0);
    check_flash(MAX_BLOCKS, img);
}
END_TEST

/* A header one byte too large is refused before anything is written */
START_TEST(test_oversized_header)
{
    xmodem_state_t st;
    uint32_t img = MAX_BLOCKS * 128U - IMAGE_HEADER_SIZE + 1U;

    setup();
    send_block(1, img, 0);
    send_eot();
    ck_assert_int_eq(run(&st), -1);
    ck_assert_int_eq(mock_writes, 0);
    ck_assert_int_eq(count_out(XACK), 0);
    ck_assert_int_eq(count_out(XCAN), 10);
}
END_TEST

/* A block after the last one of the image is refused */
START_TEST(test_block_past_image)
{
    xmodem_state_t st;
    uint32_t img = 2U * 128U - IMAGE_HEADER_SIZE + 100U;   /* 3 blocks */

    setup();
    send_block(1, img, 0);
    send_block(2, img, 0);
    send_block(3, img, 0);
    send_block(4, img, 0);
    send_eot();
    ck_assert_int_eq(run(&st), -1);
    ck_assert_uint_eq(st.dst_offset, 3U * 128U);
    ck_assert_int_eq(count_out(XCAN), 10);
    check_flash(3, img);
}
END_TEST

/* A block repeated after a lost ACK is ACKed again, not written again */
START_TEST(test_duplicate_block)
{
    xmodem_state_t st;
    uint32_t img = 4U * 128U - IMAGE_HEADER_SIZE;

    setup();
    send_block(1, img, 0);
    send_block(2, img, 0);
    send_block(2, img, 0);
    send_block(3, img, 0);
    send_block(4, img, 0);
    send_eot();
    ck_assert_int_eq(run(&st), 0);
    ck_assert_int_eq(mock_writes, 4);
    ck_assert_uint_eq(st.dst_offset, 4U * 128U);
    ck_assert_int_eq(count_out(XACK), 6);
    check_flash(4, img);
}
END_TEST

/* The last block repeated once the image is complete: ACKed, not refused */
START_TEST(test_duplicate_final_block)
{
    xmodem_state_t st;
    uint32_t img = 3U * 128U - IMAGE_HEADER_SIZE;

    setup();
    send_block(1, img, 0);
    send_block(2, img, 0);
    send_block(3, img, 0);
    send_block(3, img, 0);
    send_eot();
    ck_assert_int_eq(run(&st), 0);
    ck_assert_int_eq(mock_writes, 3);
    ck_assert_int_eq(count_out(XCAN), 0);
    ck_assert_int_eq(count_out(XACK), 5);
    check_flash(3, img);
}
END_TEST

/* A repeat with a bad CRC is NAKed and changes nothing */
START_TEST(test_bad_crc_duplicate)
{
    xmodem_state_t st;
    uint32_t img = 2U * 128U - IMAGE_HEADER_SIZE;

    setup();
    send_block(1, img, 0);
    send_block(1, img, 1);
    send_block(2, img, 0);
    send_eot();
    ck_assert_int_eq(run(&st), 0);
    ck_assert_uint_eq(st.pkts_crc_fail, 1);
    ck_assert_int_eq(count_out(XNAK), 1);
    ck_assert_int_eq(mock_writes, 2);
    check_flash(2, img);
}
END_TEST

/* A block out of sequence is NAKed */
START_TEST(test_out_of_sequence)
{
    xmodem_state_t st;
    uint32_t img = 2U * 128U - IMAGE_HEADER_SIZE;

    setup();
    send_block(1, img, 0);
    send_block(3, img, 0);
    send_block(2, img, 0);
    send_eot();
    ck_assert_int_eq(run(&st), 0);
    ck_assert_int_eq(count_out(XNAK), 1);
    check_flash(2, img);
}
END_TEST

/* A failed flash write cancels the transfer */
START_TEST(test_flash_write_failure)
{
    xmodem_state_t st;
    uint32_t img = 4U * 128U - IMAGE_HEADER_SIZE;

    setup();
    mock_fail_write = 2;
    send_block(1, img, 0);
    send_block(2, img, 0);
    send_block(3, img, 0);
    send_eot();
    ck_assert_int_ne(run(&st), 0);
    ck_assert_uint_eq(st.dst_offset, 128U);
    ck_assert_int_eq(count_out(XCAN), 10);
}
END_TEST

/* EOT before the image size in the header has been received is refused */
START_TEST(test_early_eot)
{
    xmodem_state_t st;
    uint32_t img = 3U * 128U - IMAGE_HEADER_SIZE;

    setup();
    send_block(1, img, 0);
    send_block(2, img, 0);
    send_eot();
    ck_assert_int_eq(run(&st), -1);
    ck_assert_uint_eq(st.dst_offset, 2U * 128U);
    ck_assert_int_eq(count_out(XACK), 2);
    ck_assert_int_eq(count_out(XCAN), 10);
}
END_TEST

/* EOT before any block is refused */
START_TEST(test_eot_without_blocks)
{
    xmodem_state_t st;

    setup();
    send_eot();
    ck_assert_int_eq(run(&st), -1);
    ck_assert_int_eq(mock_writes, 0);
    ck_assert_int_eq(count_out(XACK), 0);
    ck_assert_int_eq(count_out(XCAN), 10);
}
END_TEST

static Suite *xmodem_suite(void)
{
    Suite *s = suite_create("XMODEM receiver");
    TCase *tc = tcase_create("xmodem");

    tcase_add_test(tc, test_image_at_max_size);
    tcase_add_test(tc, test_oversized_header);
    tcase_add_test(tc, test_block_past_image);
    tcase_add_test(tc, test_duplicate_block);
    tcase_add_test(tc, test_duplicate_final_block);
    tcase_add_test(tc, test_bad_crc_duplicate);
    tcase_add_test(tc, test_out_of_sequence);
    tcase_add_test(tc, test_flash_write_failure);
    tcase_add_test(tc, test_early_eot);
    tcase_add_test(tc, test_eot_without_blocks);
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = xmodem_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
