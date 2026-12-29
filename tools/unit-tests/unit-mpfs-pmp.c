/* unit-mpfs-pmp.c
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
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA
  *
 * The S-mode deny list of the PolarFire SoC M-mode hand-off, evaluated the way
 * a hart does: the lowest-numbered entry that matches decides.
 */

#include <check.h>
#include <stdint.h>

#include "riscv_pmp.h"
#include "../../hal/mpfs250_amp.h"

/* SEG values of two board designs: SEG1_* reach DDR offset 0 in the first and
 * 0x70000000 through the 32-bit windows only in the second. */
#ifdef TEST_SEG_HIGH
#define LIBERO_SETTING_SEG0_0 0x80007F80UL
#define LIBERO_SETTING_SEG0_1 0x80007000UL
#define LIBERO_SETTING_SEG1_2 0x80007FB0UL
#define LIBERO_SETTING_SEG1_3 0x80000000UL
#define LIBERO_SETTING_SEG1_4 0x80007FA0UL
#define LIBERO_SETTING_SEG1_5 0x80000000UL
#else
#define LIBERO_SETTING_SEG0_0 0x80007F80UL
#define LIBERO_SETTING_SEG0_1 0x80007000UL
#define LIBERO_SETTING_SEG1_2 0x80007F40UL
#define LIBERO_SETTING_SEG1_3 0x80006C00UL
#define LIBERO_SETTING_SEG1_4 0x80007F30UL
#define LIBERO_SETTING_SEG1_5 0x80006800UL
#endif

#define L2_CTRL_VA   0xFFFFFFC800010000UL
#define L2_CONFIG_VAL 0x06090C04UL

static uint64_t l2_config = 0xFFFFFFFF00000000ULL | L2_CONFIG_VAL;
static uint64_t l2_flushed;
static uint32_t guest_config;
static int guest_faults;
#define L2_CONFIG  l2_config
#define L2_FLUSH64 l2_flushed

static int sbi_read32_from_smode(uint32_t *dst, unsigned long src)
{
    ck_assert_uint_eq(src, L2_CTRL_VA);
    if (guest_faults != 0) {
        return -1;
    }
    *dst = guest_config;
    return 0;
}

#include "mpfs250_pmp_extract.h"

#define SCB_BASE    0x37020000ULL
#define SCB_SIZE    0x1000ULL

static uint64_t pmp_addr[RISCV_PMP_ENTRIES];
static uint64_t pmp_cfg[RISCV_PMP_CFG_REGS];

/* R/W/X bits S-mode has at `a`. */
static int smode_perm(uint64_t a)
{
    uint64_t cfg, mask;
    int i;

    for (i = 0; i < RISCV_PMP_ENTRIES; i++) {
        cfg = (pmp_cfg[i / 8] >> ((i % 8) * 8)) & 0xFFU;
        if (((cfg >> 3) & 3U) != 3U) {
            ck_assert_uint_eq(cfg, 0);
            continue;
        }
        /* The trailing ones and the zero above them are the offset bits. */
        mask = pmp_addr[i] ^ (pmp_addr[i] + 1);
        if ((((a >> 2) ^ pmp_addr[i]) & ~mask) == 0) {
            return (int)(cfg & 7U);
        }
    }
    return 0;
}

/* 1 for full access, 0 for none, -1 for anything between. */
static int smode_ok(uint64_t a)
{
    int perm = smode_perm(a);

    return (perm == 7) ? 1 : ((perm == 0) ? 0 : -1);
}

static void check_denied(uint64_t base, uint64_t size)
{
    ck_assert_int_eq(smode_ok(base - 4), 1);
    ck_assert_int_eq(smode_ok(base), 0);
    ck_assert_int_eq(smode_ok(base + size / 2), 0);
    ck_assert_int_eq(smode_ok(base + size - 4), 0);
    ck_assert_int_eq(smode_ok(base + size), 1);
}

static int build_mpfs(void)
{
    riscv_pmp_region_t r[RISCV_PMP_ENTRIES];
    int n;

    r[0].base = SCB_BASE;
    r[0].size = SCB_SIZE;
    r[0].perm = 0;
    n = hal_smode_pmp_regions(&r[1], RISCV_PMP_ENTRIES - 1);
    ck_assert_int_gt(n, 0);
    return riscv_pmp_build(r, n + 1, pmp_addr, pmp_cfg);
}

START_TEST(test_mpfs_regions)
{
    int used = build_mpfs();

    /* SCB window, four fixed entries, stacks per window, the last entry. */
#if defined(MPFS_AMP_HART) && defined(TEST_SEG_HIGH)
    ck_assert_int_gt(used, 8);
#elif defined(MPFS_AMP_HART)
    ck_assert_int_eq(used, 16);
#elif defined(TEST_SEG_HIGH)
    ck_assert_int_eq(used, 8);
#else
    ck_assert_int_eq(used, 10);
#endif
    check_denied(SCB_BASE, SCB_SIZE);
    check_denied(0x0A000000ULL, 0x80000ULL);
    /* E51 DTIM, CLINT, L2 way masks, platform DMA controller. */
    ck_assert_int_eq(smode_ok(0x01000000ULL), 0);
    ck_assert_int_eq(smode_ok(0x01001FFCULL), 0);
    ck_assert_int_eq(smode_ok(0x02000000ULL), 0);
    ck_assert_int_eq(smode_ok(0x0200BFF8ULL), 0);
    ck_assert_int_eq(smode_ok(0x0200FFFCULL), 0);
    ck_assert_int_eq(smode_ok(0x02010800ULL), 0);
    ck_assert_int_eq(smode_ok(0x02010870ULL), 0);
    ck_assert_int_eq(smode_ok(0x03000000ULL), 0);
    ck_assert_int_eq(smode_ok(0x03003020ULL), 0);
    ck_assert_int_eq(smode_ok(0x03007FFCULL), 0);
    ck_assert_int_eq(smode_ok(0x03FFFFFCULL), 0);
    ck_assert_int_eq(smode_ok(0x04000000ULL), 1);
    check_denied(0x20005000ULL, 0x1000ULL);
    check_denied(0xBFC00000ULL, 0x8000ULL);
    check_denied(0x103FC00000ULL, 0x8000ULL);
#ifdef TEST_SEG_HIGH
    ck_assert_int_eq(smode_ok(0x143FC00000ULL), 1);
#else
    check_denied(0x143FC00000ULL, 0x8000ULL);
    check_denied(0x183FC00000ULL, 0x8000ULL);
#endif
    /* What the OS needs: DDR, PLIC, UART, reads of the L2 registers. */
    ck_assert_int_eq(smode_ok(0x80200000ULL), 1);
    ck_assert_int_eq(smode_ok(0x1022000000ULL), 1);
    ck_assert_int_eq(smode_perm(0x02010000ULL), RISCV_PMP_R);
    ck_assert_int_eq(smode_perm(0x02010200ULL), RISCV_PMP_R);
    ck_assert_int_eq(smode_perm(0x02010240ULL), RISCV_PMP_R);
    ck_assert_int_eq(smode_perm(0x020107FCULL), RISCV_PMP_R);
    ck_assert_int_eq(smode_ok(0x0C000000ULL), 1);
    ck_assert_int_eq(smode_ok(0x20100000ULL), 1);
}
END_TEST

#ifdef MPFS_AMP_HART
START_TEST(test_mpfs_amp_image)
{
    uint64_t off = MPFS_AMP_MEM_BASE - 0x80000000ULL;

    ck_assert_int_gt(build_mpfs(), 0);
    check_denied(MPFS_AMP_MEM_BASE, MPFS_AMP_MEM_SIZE);
    check_denied(0x1000000000ULL + off, MPFS_AMP_MEM_SIZE);
#ifndef TEST_SEG_HIGH
    check_denied(0xC0000000ULL + off, MPFS_AMP_MEM_SIZE);
    check_denied(0xD0000000ULL + off, MPFS_AMP_MEM_SIZE);
    check_denied(0x1400000000ULL + off, MPFS_AMP_MEM_SIZE);
    check_denied(0x1800000000ULL + off, MPFS_AMP_MEM_SIZE);
    ck_assert_int_eq(build_mpfs(), RISCV_PMP_ENTRIES);
#endif
}
END_TEST
#endif

static int flush(unsigned long va, unsigned long target, unsigned long n)
{
    l2_flushed = 0;
    return sbi_hal_guest_store(va, target, n);
}

START_TEST(test_l2_flush)
{
    static const uint64_t ddr[] = { 0x80000000ULL, 0xBFFFFFC0ULL,
        0xC0000000ULL, 0x1000000000ULL, 0x103FC00000ULL, 0x1400000000ULL };
    static const uint64_t other[] = { 0ULL, 0x01000000ULL, 0x08000000ULL,
        0x0A000000ULL, 0x0A07FFC0ULL, 0x7FFFFFC0ULL, 0xE0000000ULL,
        0x0FFFFFFFC0ULL, 0x1C00000000ULL, 0x800000000A000000ULL,
        0xFFFFFFFFFFFFFFC0ULL };
    const unsigned long va = L2_CTRL_VA + 0x200UL;
    unsigned int i;

    guest_config = L2_CONFIG_VAL;
    guest_faults = 0;
    for (i = 0; i < sizeof(ddr) / sizeof(ddr[0]); i++) {
        ck_assert_int_eq(flush(va, ddr[i], 8), 0);
        ck_assert_uint_eq(l2_flushed, ddr[i]);
    }
    for (i = 0; i < sizeof(other) / sizeof(other[0]); i++) {
        ck_assert_int_ne(flush(va, other[i], 8), 0);
        ck_assert_uint_eq(l2_flushed, 0);
    }
    /* Way enable, ECC injection, Flush32, a narrower store. */
    ck_assert_int_ne(flush(L2_CTRL_VA + 0x008UL, ddr[0], 8), 0);
    ck_assert_int_ne(flush(L2_CTRL_VA + 0x040UL, ddr[0], 8), 0);
    ck_assert_int_ne(flush(L2_CTRL_VA + 0x240UL, ddr[0], 4), 0);
    ck_assert_int_ne(flush(va, ddr[0], 4), 0);
    /* Another page that S-mode cannot read, or that holds something else. */
    guest_faults = 1;
    ck_assert_int_ne(flush(va, ddr[0], 8), 0);
    guest_faults = 0;
    guest_config = 0;
    ck_assert_int_ne(flush(va, ddr[0], 8), 0);
    ck_assert_uint_eq(l2_flushed, 0);
}
END_TEST

START_TEST(test_split_unaligned_region)
{
    riscv_pmp_region_t r = { 0x91D00000ULL, 0x500000ULL, 0 };

    /* 1 MB, 2 MB, 2 MB, then the rest of the address space. */
    ck_assert_int_eq(riscv_pmp_build(&r, 1, pmp_addr, pmp_cfg), 4);
    check_denied(r.base, r.size);
}
END_TEST

START_TEST(test_rejects)
{
    riscv_pmp_region_t r[RISCV_PMP_ENTRIES];
    int i;

    for (i = 0; i < RISCV_PMP_ENTRIES; i++) {
        r[i].base = 0x10000ULL * (uint64_t)(i + 1);
        r[i].size = 0x1000ULL;
        r[i].perm = 0;
    }
    ck_assert_int_eq(riscv_pmp_build(r, RISCV_PMP_ENTRIES - 1, pmp_addr,
                                     pmp_cfg), RISCV_PMP_ENTRIES);
    ck_assert_int_eq(riscv_pmp_build(r, RISCV_PMP_ENTRIES, pmp_addr,
                                     pmp_cfg), -1);
    r[0].size = 0;
    ck_assert_int_eq(riscv_pmp_build(r, 1, pmp_addr, pmp_cfg), -1);
    r[0].size = 0x1002ULL;
    ck_assert_int_eq(riscv_pmp_build(r, 1, pmp_addr, pmp_cfg), -1);
    ck_assert_int_lt(hal_smode_pmp_regions(r, 3), 0);
    ck_assert_int_lt(hal_smode_pmp_regions(r, 5), 0);
    /* Room for exactly the regions there are. */
    i = hal_smode_pmp_regions(r, RISCV_PMP_ENTRIES);
    ck_assert_int_gt(i, 0);
    ck_assert_int_eq(hal_smode_pmp_regions(r, i), i);
    ck_assert_int_lt(hal_smode_pmp_regions(r, i - 1), 0);
}
END_TEST

START_TEST(test_no_regions)
{
    ck_assert_int_eq(riscv_pmp_build(NULL, 0, pmp_addr, pmp_cfg), 1);
    ck_assert_uint_eq(pmp_addr[0], ~0ULL);
    ck_assert_uint_eq(pmp_cfg[0], RISCV_PMP_NAPOT_RWX);
    ck_assert_uint_eq(pmp_cfg[1], 0);
}
END_TEST

int main(void)
{
    Suite *s = suite_create("mpfs-pmp");
    TCase *tc = tcase_create("pmp");
    SRunner *sr;
    int fails;

    tcase_add_test(tc, test_mpfs_regions);
#ifdef MPFS_AMP_HART
    tcase_add_test(tc, test_mpfs_amp_image);
#endif
    tcase_add_test(tc, test_l2_flush);
    tcase_add_test(tc, test_split_unaligned_region);
    tcase_add_test(tc, test_rejects);
    tcase_add_test(tc, test_no_regions);
    suite_add_tcase(s, tc);
    sr = srunner_create(s);
    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
