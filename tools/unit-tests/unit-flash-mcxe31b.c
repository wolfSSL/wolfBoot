/* unit-flash-mcxe31b.c
 *
 * Unit tests for the flash logic of hal/mcxe31b.c: the quad page split of
 * hal_flash_write(), its 64-bit ECC segment mask (merge partial writes,
 * skip unchanged segments), the sector rounding of hal_flash_erase(), and
 * the range checks of both. The C40ASF program and erase steps are
 * replaced by a model of the flash.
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
#include <stdlib.h>

/* Compile only the flash logic out of hal/mcxe31b.c */
#define WOLFBOOT_UNIT_TEST_FLASH

/* RAMFUNCTION must be empty on the host */
#define RAMFUNCTION

/* From hal.h and target.h in a target build (mcxe31b.config layout); the
 * HAL is built as in the test-app, which never writes wolfBoot */
typedef uint32_t haladdr_t;
#define WOLFBOOT_PARTITION_BOOT_ADDRESS 0x410000UL

static const void *mock_flash_ptr(uint32_t addr);
#define FLASH_PTR(addr) mock_flash_ptr((uint32_t)(addr))

/* Replace the C40ASF program and erase steps */
static int flash_program_qpage(uint32_t qpage, const uint32_t *words,
    uint32_t mask);
static int flash_erase_sector(uint32_t address);

#include "../../hal/mcxe31b.c"

#define CODE_SIZE   (FLASH_NUM_BLOCKS * FLASH_BLOCK_SIZE)
#define CODE_END    (FLASH_BASE + CODE_SIZE)
#define WRITE_END   FLASH_CODE_END  /* last byte the HAL writes, plus one */
#define DATA_END    (FLASH_DATA_BASE + FLASH_DATA_SIZE)
#define NUM_SEGS    ((CODE_SIZE + FLASH_DATA_SIZE) / FLASH_DWORD_SIZE)

/* Code flash, then data flash */
static uint8_t mock_flash[CODE_SIZE + FLASH_DATA_SIZE];
/* Program operations on each ECC segment since its last erase */
static uint8_t seg_programs[NUM_SEGS];

static int program_calls;
static int erase_calls;
static uint32_t erase_log[16];
static int fail_at;         /* fail the n-th program/erase call, 0: never */
static int reprograms;      /* segments programmed twice between erases */

/* Offset of a flash address in mock_flash */
static uint32_t flash_off(uint32_t addr, uint32_t len)
{
    if (addr >= FLASH_BASE && addr - FLASH_BASE <= CODE_SIZE &&
            len <= CODE_SIZE - (addr - FLASH_BASE)) {
        return addr - FLASH_BASE;
    }
    ck_assert_msg(addr >= FLASH_DATA_BASE &&
                  addr - FLASH_DATA_BASE <= FLASH_DATA_SIZE &&
                  len <= FLASH_DATA_SIZE - (addr - FLASH_DATA_BASE),
                  "access outside flash: 0x%08x + %u", addr, len);
    return CODE_SIZE + (addr - FLASH_DATA_BASE);
}

static const void *mock_flash_ptr(uint32_t addr)
{
    return &mock_flash[flash_off(addr, 1)];
}

static int flash_program_qpage(uint32_t qpage, const uint32_t *words,
    uint32_t mask)
{
    uint32_t off, cur;
    int i;

    program_calls++;
    if (fail_at != 0 && program_calls + erase_calls == fail_at)
        return -1;
    ck_assert_uint_eq(qpage % FLASH_QUAD_PAGE_SIZE, 0);
    ck_assert_uint_ne(mask, 0);
    off = flash_off(qpage, FLASH_QUAD_PAGE_SIZE);
    for (i = 0; i < FLASH_QUAD_PAGE_SIZE / 4; i += 2) {
        /* Whole ECC segments only */
        ck_assert_uint_eq((mask >> i) & 1U, (mask >> (i + 1)) & 1U);
        if (((mask >> i) & 1U) == 0U)
            continue;
        if (seg_programs[(off + i * 4) / FLASH_DWORD_SIZE]++ != 0)
            reprograms++;
    }
    for (i = 0; i < FLASH_QUAD_PAGE_SIZE / 4; i++) {
        if (((mask >> i) & 1U) == 0U)
            continue;
        /* Programming only clears bits */
        memcpy(&cur, &mock_flash[off + i * 4], sizeof(cur));
        ck_assert_uint_eq(cur & words[i], words[i]);
        memcpy(&mock_flash[off + i * 4], &words[i], sizeof(cur));
    }
    return 0;
}

static int flash_erase_sector(uint32_t address)
{
    uint32_t off;

    if (erase_calls < (int)(sizeof(erase_log) / sizeof(erase_log[0])))
        erase_log[erase_calls] = address;
    erase_calls++;
    if (fail_at != 0 && program_calls + erase_calls == fail_at)
        return -1;
    ck_assert_uint_eq(address % FLASH_SECTOR_SIZE, 0);
    off = flash_off(address, FLASH_SECTOR_SIZE);
    memset(&mock_flash[off], 0xFF, FLASH_SECTOR_SIZE);
    memset(&seg_programs[off / FLASH_DWORD_SIZE], 0,
           FLASH_SECTOR_SIZE / FLASH_DWORD_SIZE);
    return 0;
}

static void setup(void)
{
    memset(mock_flash, 0xFF, sizeof(mock_flash));
    memset(seg_programs, 0, sizeof(seg_programs));
    program_calls = 0;
    erase_calls = 0;
    fail_at = 0;
    reprograms = 0;
}

static void fill(uint8_t *buf, int len, uint8_t seed)
{
    int i;

    for (i = 0; i < len; i++)
        buf[i] = (uint8_t)(seed + i * 7);
}

static int is_erased(uint32_t addr, uint32_t len)
{
    const uint8_t *p = mock_flash_ptr(addr);
    uint32_t i;

    for (i = 0; i < len; i++) {
        if (p[i] != 0xFF)
            return 0;
    }
    return 1;
}

/* A whole aligned quad page is one program of all 16 words */
START_TEST(test_write_aligned_quad_page)
{
    uint8_t data[FLASH_QUAD_PAGE_SIZE];

    fill(data, sizeof(data), 1);
    ck_assert_int_eq(hal_flash_write(0x410000, data, sizeof(data)), 0);
    ck_assert_int_eq(program_calls, 1);
    ck_assert_mem_eq(mock_flash_ptr(0x410000), data, sizeof(data));
    ck_assert(is_erased(0x410080, 0x80));
}
END_TEST

/* An unaligned write across two quad pages is split at the boundary, and
 * the bytes around it stay erased */
START_TEST(test_write_unaligned_across_quad_pages)
{
    uint8_t data[100];

    fill(data, sizeof(data), 2);
    ck_assert_int_eq(hal_flash_write(0x410000 + 90, data, sizeof(data)), 0);
    ck_assert_int_eq(program_calls, 2);
    ck_assert_mem_eq(mock_flash_ptr(0x410000 + 90), data, sizeof(data));
    ck_assert(is_erased(0x410000, 90));
    ck_assert(is_erased(0x410000 + 190, 0x100 - 190));
    ck_assert_int_eq(reprograms, 0);
}
END_TEST

/* A write of a few bytes programs only the segments it touches, merged with
 * the erased bytes around it */
START_TEST(test_write_partial_segment_merges)
{
    const uint8_t data[3] = { 0x11, 0x22, 0x33 };

    ck_assert_int_eq(hal_flash_write(0x410000 + 6, data, sizeof(data)), 0);
    ck_assert_int_eq(program_calls, 1);
    /* Bytes 6..8 span segments 0 and 1 */
    ck_assert_uint_eq(seg_programs[(0x10000 + 0) / 8], 1);
    ck_assert_uint_eq(seg_programs[(0x10000 + 8) / 8], 1);
    ck_assert_uint_eq(seg_programs[(0x10000 + 16) / 8], 0);
    ck_assert_mem_eq(mock_flash_ptr(0x410000 + 6), data, sizeof(data));
    ck_assert(is_erased(0x410000, 6));
    ck_assert(is_erased(0x410000 + 9, 7));
}
END_TEST

/* Writing what the flash already holds programs nothing */
START_TEST(test_write_unchanged_is_skipped)
{
    uint8_t data[200];

    fill(data, sizeof(data), 3);
    ck_assert_int_eq(hal_flash_write(0x420010, data, sizeof(data)), 0);
    program_calls = 0;
    ck_assert_int_eq(hal_flash_write(0x420010, data, sizeof(data)), 0);
    ck_assert_int_eq(program_calls, 0);
    ck_assert_int_eq(reprograms, 0);
}
END_TEST

/* A rewrite that changes one segment programs that segment only */
START_TEST(test_write_skips_unchanged_segments)
{
    uint8_t data[FLASH_QUAD_PAGE_SIZE];

    memset(data, 0xFF, sizeof(data));
    data[0] = 0x00;
    ck_assert_int_eq(hal_flash_write(0x430000, data, sizeof(data)), 0);
    data[40] = 0x00;
    ck_assert_int_eq(hal_flash_write(0x430000, data, sizeof(data)), 0);
    ck_assert_int_eq(program_calls, 2);
    ck_assert_int_eq(reprograms, 0);
    ck_assert_uint_eq(seg_programs[0x30000 / 8], 1);
    ck_assert_uint_eq(seg_programs[(0x30000 + 40) / 8], 1);
}
END_TEST

/* A long write programs each quad page once */
START_TEST(test_write_many_quad_pages)
{
    static uint8_t data[FLASH_SECTOR_SIZE];

    fill(data, sizeof(data), 4);
    ck_assert_int_eq(hal_flash_write(0x5F0000, data, sizeof(data)), 0);
    ck_assert_int_eq(program_calls, FLASH_SECTOR_SIZE / FLASH_QUAD_PAGE_SIZE);
    ck_assert_mem_eq(mock_flash_ptr(0x5F0000), data, sizeof(data));
    ck_assert_int_eq(reprograms, 0);
}
END_TEST

/* The data flash is writable too */
START_TEST(test_write_data_flash)
{
    uint8_t data[16];

    fill(data, sizeof(data), 5);
    ck_assert_int_eq(hal_flash_write(DATA_END - 16, data, 16), 0);
    ck_assert_mem_eq(mock_flash_ptr(DATA_END - 16), data, 16);
}
END_TEST

/* The last bytes of the code flash are writable, one more byte is not */
START_TEST(test_write_range_limits)
{
    uint8_t data[16];

    fill(data, sizeof(data), 6);
    ck_assert_int_eq(hal_flash_write(WRITE_END - 16, data, 16), 0);
    ck_assert_int_eq(program_calls, 1);
    ck_assert_int_eq(hal_flash_write(WRITE_END - 15, data, 16), -1);
    ck_assert_int_eq(hal_flash_write(WRITE_END, data, 1), -1);
    ck_assert_int_eq(hal_flash_write(FLASH_BASE - 1, data, 1), -1);
    ck_assert_int_eq(hal_flash_write(0, data, 1), -1);
    ck_assert_int_eq(hal_flash_write(DATA_END - 15, data, 16), -1);
    ck_assert_int_eq(hal_flash_write(FLASH_DATA_BASE - 8, data, 16), -1);
    ck_assert_int_eq(hal_flash_write(0xFFFFFFF0UL, data, 16), -1);
    ck_assert_int_eq(hal_flash_write(0x410000, data, -1), -1);
    ck_assert_int_eq(program_calls, 1);
    ck_assert_int_eq(hal_flash_write(0x410000, data, 0), 0);
}
END_TEST

/* A failed program stops the write and is returned */
START_TEST(test_write_propagates_failure)
{
    uint8_t data[FLASH_QUAD_PAGE_SIZE * 3];

    fill(data, sizeof(data), 7);
    fail_at = 2;
    ck_assert_int_eq(hal_flash_write(0x410000, data, sizeof(data)), -1);
    ck_assert_int_eq(program_calls, 2);
}
END_TEST

/* Changed data over a programmed segment (e.g. after a failed erase) fails
 * the write and programs nothing */
START_TEST(test_write_programmed_segment_fails)
{
    uint8_t data[16];
    uint8_t other[16];

    fill(data, sizeof(data), 10);
    ck_assert_int_eq(hal_flash_write(0x450000, data, sizeof(data)), 0);
    ck_assert_int_eq(program_calls, 1);
    fill(other, sizeof(other), 11);
    ck_assert_int_eq(hal_flash_write(0x450000, other, sizeof(other)), -1);
    /* Second half of the first segment, programmed by the first write */
    ck_assert_int_eq(hal_flash_write(0x450000 + 4, other, 4), -1);
    ck_assert_int_eq(program_calls, 1);
    ck_assert_int_eq(reprograms, 0);
    ck_assert_mem_eq(mock_flash_ptr(0x450000), data, sizeof(data));
}
END_TEST

/* The erase covers every sector that overlaps [address, address + len) */
START_TEST(test_erase_rounds_to_sectors)
{
    ck_assert_int_eq(hal_flash_erase(0x410000 + 0x100, 1), 0);
    ck_assert_int_eq(erase_calls, 1);
    ck_assert_uint_eq(erase_log[0], 0x410000);

    erase_calls = 0;
    ck_assert_int_eq(hal_flash_erase(0x410000, FLASH_SECTOR_SIZE + 1), 0);
    ck_assert_int_eq(erase_calls, 2);
    ck_assert_uint_eq(erase_log[0], 0x410000);
    ck_assert_uint_eq(erase_log[1], 0x410000 + FLASH_SECTOR_SIZE);

    /* Unaligned start, crossing into the next sector */
    erase_calls = 0;
    ck_assert_int_eq(hal_flash_erase(0x411F00, 0x200), 0);
    ck_assert_int_eq(erase_calls, 2);
    ck_assert_uint_eq(erase_log[0], 0x410000);
    ck_assert_uint_eq(erase_log[1], 0x412000);
}
END_TEST

/* An erase clears the data and allows the segments to be programmed again */
START_TEST(test_erase_then_rewrite)
{
    uint8_t data[32];

    fill(data, sizeof(data), 8);
    ck_assert_int_eq(hal_flash_write(0x440000, data, sizeof(data)), 0);
    ck_assert_int_eq(hal_flash_erase(0x440000, FLASH_SECTOR_SIZE), 0);
    ck_assert(is_erased(0x440000, FLASH_SECTOR_SIZE));
    fill(data, sizeof(data), 9);
    ck_assert_int_eq(hal_flash_write(0x440000, data, sizeof(data)), 0);
    ck_assert_mem_eq(mock_flash_ptr(0x440000), data, sizeof(data));
    ck_assert_int_eq(reprograms, 0);
}
END_TEST

START_TEST(test_erase_range_limits)
{
    ck_assert_int_eq(hal_flash_erase(WRITE_END - FLASH_SECTOR_SIZE,
                                     FLASH_SECTOR_SIZE), 0);
    ck_assert_int_eq(hal_flash_erase(DATA_END - FLASH_SECTOR_SIZE,
                                     FLASH_SECTOR_SIZE), 0);
    ck_assert_int_eq(erase_calls, 2);
    ck_assert_int_eq(hal_flash_erase(WRITE_END - FLASH_SECTOR_SIZE,
                                     FLASH_SECTOR_SIZE + 1), -1);
    ck_assert_int_eq(hal_flash_erase(WRITE_END, FLASH_SECTOR_SIZE), -1);
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE - FLASH_SECTOR_SIZE,
                                     FLASH_SECTOR_SIZE), -1);
    ck_assert_int_eq(hal_flash_erase(DATA_END, 1), -1);
    /* Unaligned: the last sector plus the bytes below the address */
    ck_assert_int_eq(hal_flash_erase(WRITE_END - FLASH_SECTOR_SIZE + 0x100,
                                     FLASH_SECTOR_SIZE), -1);
    ck_assert_int_eq(hal_flash_erase(0x410000, 0x7FFFFFFF), -1);
    ck_assert_int_eq(hal_flash_erase(0x410000, 0), -1);
    ck_assert_int_eq(hal_flash_erase(0x410000, -1), -1);
    ck_assert_int_eq(erase_calls, 2);
}
END_TEST

START_TEST(test_erase_propagates_failure)
{
    fail_at = 2;
    ck_assert_int_eq(hal_flash_erase(0x410000, 4 * FLASH_SECTOR_SIZE), -1);
    ck_assert_int_eq(erase_calls, 2);
}
END_TEST

/* The test-app HAL refuses wolfBoot's flash; hal_flash_protect() adds a
 * range that write and erase then refuse */
START_TEST(test_protected_ranges)
{
    uint8_t data[16];

    fill(data, sizeof(data), 12);
    /* wolfBoot: IVT and bootloader */
    ck_assert_int_eq(hal_flash_write(FLASH_BASE, data, sizeof(data)), -1);
    ck_assert_int_eq(hal_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS - 8,
                                     data, sizeof(data)), -1);
    ck_assert_int_eq(hal_flash_erase(FLASH_BASE, FLASH_SECTOR_SIZE), -1);
    ck_assert_int_eq(hal_flash_erase(WOLFBOOT_PARTITION_BOOT_ADDRESS - 1, 2),
                     -1);
    /* Security firmware and Secure BAF */
    ck_assert_int_eq(hal_flash_write(WRITE_END, data, 8), -1);
    ck_assert_int_eq(hal_flash_erase(CODE_END - FLASH_SECTOR_SIZE,
                                     FLASH_SECTOR_SIZE), -1);
    ck_assert_int_eq(program_calls + erase_calls, 0);

    /* A protected sector, and the sectors on each side */
    ck_assert_int_eq(hal_flash_protect(0x452000, FLASH_SECTOR_SIZE), 0);
    ck_assert_int_eq(hal_flash_write(0x452000, data, sizeof(data)), -1);
    ck_assert_int_eq(hal_flash_write(0x451FF8, data, sizeof(data)), -1);
    ck_assert_int_eq(hal_flash_erase(0x452000, 1), -1);
    ck_assert_int_eq(program_calls + erase_calls, 0);
    ck_assert_int_eq(hal_flash_write(0x451FF0, data, sizeof(data)), 0);
    ck_assert_int_eq(hal_flash_write(0x454000, data, sizeof(data)), 0);
    ck_assert_int_eq(hal_flash_erase(0x450000, FLASH_SECTOR_SIZE), 0);

    /* Ranges outside the code flash the HAL writes */
    ck_assert_int_eq(hal_flash_protect(FLASH_BASE - 1, 2), -1);
    ck_assert_int_eq(hal_flash_protect(WRITE_END - 1, 2), -1);
    ck_assert_int_eq(hal_flash_protect(0x452000, 0), -1);
}
END_TEST

/* Lock register and bit for each kind of sector boundary */
static void check_lock(uint32_t address, uint32_t blk, int super, uint32_t bit)
{
    uint32_t got_blk = 0xFF;
    int got_super = -1;

    ck_assert_uint_eq(flash_lock_bit(address, &got_blk, &got_super), bit);
    ck_assert_uint_eq(got_blk, blk);
    ck_assert_int_eq(got_super, super);
}

START_TEST(test_lock_bit_mapping)
{
    uint32_t b, base;

    for (b = 0; b < FLASH_NUM_BLOCKS; b++) {
        base = FLASH_BASE + b * FLASH_BLOCK_SIZE;
        /* Super sectors 0 and 11, then sectors 0 and 31 */
        check_lock(base, b, 1, 1UL << 0);
        check_lock(base + 0xBFFFF, b, 1, 1UL << 11);
        check_lock(base + 0xC0000, b, 0, 1UL << 0);
        check_lock(base + FLASH_BLOCK_SIZE - 1, b, 0, 1UL << 31);
    }
    /* Inside a super sector and a sector */
    check_lock(0x410000, 0, 1, 1UL << 1);
    check_lock(0x4C2000, 0, 0, 1UL << 1);
    /* Last sector of block 3 */
    check_lock(CODE_END - FLASH_SECTOR_SIZE, 3, 0, 1UL << 31);
    /* Data flash: sectors 0 and 15 */
    check_lock(FLASH_DATA_BASE, 4, 0, 1UL << 0);
    check_lock(DATA_END - 1, 4, 0, 1UL << 15);
}
END_TEST

static Suite *mcxe31b_flash_suite(void)
{
    Suite *s = suite_create("flash-mcxe31b");
    TCase *tw = tcase_create("write");
    TCase *te = tcase_create("erase");

    tcase_add_checked_fixture(tw, setup, NULL);
    tcase_add_test(tw, test_write_aligned_quad_page);
    tcase_add_test(tw, test_write_unaligned_across_quad_pages);
    tcase_add_test(tw, test_write_partial_segment_merges);
    tcase_add_test(tw, test_write_unchanged_is_skipped);
    tcase_add_test(tw, test_write_skips_unchanged_segments);
    tcase_add_test(tw, test_write_many_quad_pages);
    tcase_add_test(tw, test_write_data_flash);
    tcase_add_test(tw, test_write_range_limits);
    tcase_add_test(tw, test_write_propagates_failure);
    tcase_add_test(tw, test_write_programmed_segment_fails);
    suite_add_tcase(s, tw);

    tcase_add_checked_fixture(te, setup, NULL);
    tcase_add_test(te, test_erase_rounds_to_sectors);
    tcase_add_test(te, test_erase_then_rewrite);
    tcase_add_test(te, test_erase_range_limits);
    tcase_add_test(te, test_erase_propagates_failure);
    tcase_add_test(te, test_lock_bit_mapping);
    tcase_add_test(te, test_protected_ranges);
    suite_add_tcase(s, te);
    return s;
}

int main(void)
{
    int failed;
    SRunner *sr = srunner_create(mcxe31b_flash_suite());

    srunner_run_all(sr, CK_NORMAL);
    failed = srunner_ntests_failed(sr);
    srunner_free(sr);
    return (failed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
