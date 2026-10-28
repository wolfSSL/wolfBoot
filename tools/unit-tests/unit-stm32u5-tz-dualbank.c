/* unit-stm32u5-tz-dualbank.c
 *
 * Flash routing of hal/stm32u5.c in a TrustZone build with
 * DUALBANK_SWAP. Both banks have the same layout: the area below the
 * offset of the BOOT partition (wolfBoot and its bank 2 copy) is
 * secure and is programmed through FLASH_CR at the secure alias
 * (0x0C...); the BOOT and UPDATE partitions are non-secure and are
 * programmed through FLASH_NS_CR at the 0x08... address.
 *
 * The real flash_addr_unalias(), flash_addr_is_secure(),
 * hal_flash_clear_errors(), hal_flash_write() and hal_flash_erase(),
 * plus the DUALBANK_SWAP layout guards, are extracted by the Makefile
 * and built with TZ_SECURE() true. The secure and non-secure register
 * files are separate host arrays. The 0x08... and 0x0C... flash
 * aliases are two separate host mappings at those addresses, so a
 * program lands in the alias it was issued to and the test can tell
 * which one it was. The mock hal_flash_wait_complete() records which
 * controller had PG (write) or STRT (erase) set.
 *
 * Built twice: 4 MB (STM32U5_FLASH_SIZE_MB=4) and 2 MB.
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

#ifndef STM32U5_FLASH_SIZE_MB
#error "build with -DSTM32U5_FLASH_SIZE_MB=2 or 4"
#endif

/* Host stand-ins for the ARM primitives and the TZ build selection. */
#define RAMFUNCTION
#define ISB() do { } while (0)
#define DMB() do { } while (0)
#define TZ_SECURE() (1)
#ifndef DUALBANK_SWAP
#define DUALBANK_SWAP
#endif

/* Host FLASH register files (offsets as in hal/stm32u5.h). */
static uint32_t g_flash_s_regs[0x100 / sizeof(uint32_t)];
static uint32_t g_flash_ns_regs[0x100 / sizeof(uint32_t)];
#define FLASH_BASE    ((uintptr_t)g_flash_s_regs)
#define FLASH_NS_BASE ((uintptr_t)g_flash_ns_regs)
#define FLASH_SR      (*(volatile uint32_t *)(FLASH_BASE + 0x24))
#define FLASH_CR      (*(volatile uint32_t *)(FLASH_BASE + 0x2C))
#define FLASH_OPTR    (*(volatile uint32_t *)(FLASH_BASE + 0x40))
#define FLASH_NS_SR   (*(volatile uint32_t *)(FLASH_NS_BASE + 0x20))
#define FLASH_NS_CR   (*(volatile uint32_t *)(FLASH_NS_BASE + 0x28))
#define FLASH_SR_EOP     (1 << 0)
#define FLASH_SR_OPERR   (1 << 1)
#define FLASH_SR_PROGERR (1 << 3)
#define FLASH_SR_WRPERR  (1 << 4)
#define FLASH_SR_PGAERR  (1 << 5)
#define FLASH_SR_SIZERR  (1 << 6)
#define FLASH_SR_PGSERR  (1 << 7)
#define FLASH_SR_OPTWERR (1 << 13)
#define FLASH_SR_BSY     (1 << 16)
#define FLASH_SR_WDW     (1 << 17)
#define FLASH_SR_ERRORS  (FLASH_SR_OPERR | FLASH_SR_PROGERR | \
                          FLASH_SR_WRPERR | FLASH_SR_PGAERR | \
                          FLASH_SR_SIZERR | FLASH_SR_PGSERR)
#define FLASH_CR_PG      (1 << 0)
#define FLASH_CR_PER     (1 << 1)
#define FLASH_CR_PNB_SHIFT 3
#define FLASH_CR_PNB_MASK  0xFF
#define FLASH_CR_BKER    (1 << 11)
#define FLASH_CR_STRT    (1 << 16)
#define FLASH_OPTR_DBANK     (1 << 21)
#define FLASH_OPTR_SWAP_BANK (1 << 20)

/* Flash map (as in hal/stm32u5.h). */
#define FLASH_SECURE_MMAP_BASE (0x0C000000)
#define FLASHMEM_ADDRESS_SPACE (0x08000000)
#define ARCH_FLASH_OFFSET      FLASHMEM_ADDRESS_SPACE
#define FLASH_PAGE_SIZE        (0x2000)
/* FLASH_BANK2_BASE and FLASH_TOP from hal/stm32u5.h */
#include "stm32u5_tz_dualbank_layout.h"
#define FLASH_SZ               (STM32U5_FLASH_SIZE_MB * 0x100000)

#define BOOT     WOLFBOOT_PARTITION_BOOT_ADDRESS
#define UPDATE   WOLFBOOT_PARTITION_UPDATE_ADDRESS
#define BANK2    FLASH_BANK2_BASE
#define S_ALIAS(a) (((a) & ~FLASHMEM_ADDRESS_SPACE) | FLASH_SECURE_MMAP_BASE)

static uint8_t *g_ns_mem; /* 0x08000000 */
static uint8_t *g_s_mem;  /* 0x0C000000 */

/* Per wait for completion: which controller was programming or
 * erasing, and the CR value it held. */
#define MAX_OPS 8
static int g_s_ops, g_ns_ops;
static uint32_t g_op_cr[MAX_OPS];
static int g_op_secure[MAX_OPS];
static int g_nops;

/* Error injection: the operation numbered g_fail_op (from 1) sets
 * FLASH_SR_WRPERR in the status register of its controller. */
static int g_fail_op;

static void record(int secure, uint32_t cr)
{
    if (g_nops < MAX_OPS) {
        g_op_cr[g_nops] = cr;
        g_op_secure[g_nops] = secure;
    }
    g_nops++;
}

/* Mock hal_flash_wait_complete(): the real one only spins on BSY. The
 * controller has STRT cleared by hardware at the end of an erase. The
 * host register files cannot clear the write-1-to-clear error flags, so
 * both status registers are set to the result of this operation only. */
static void hal_flash_wait_complete(uint8_t bank)
{
    (void)bank;
    FLASH_SR = 0;
    FLASH_NS_SR = 0;
    if ((FLASH_CR & (FLASH_CR_PG | FLASH_CR_STRT)) != 0) {
        g_s_ops++;
        record(1, FLASH_CR);
        if (g_nops == g_fail_op)
            FLASH_SR = FLASH_SR_WRPERR;
    }
    if ((FLASH_NS_CR & (FLASH_CR_PG | FLASH_CR_STRT)) != 0) {
        g_ns_ops++;
        record(0, FLASH_NS_CR);
        if (g_nops == g_fail_op)
            FLASH_NS_SR = FLASH_SR_WRPERR;
    }
    FLASH_CR &= ~FLASH_CR_STRT;
    FLASH_NS_CR &= ~FLASH_CR_STRT;
}

/* The real functions and layout guards from hal/stm32u5.c. */
#include "stm32u5_tz_dualbank_extract.h"

static uint8_t g_data[32];

static void setup(void)
{
    int i;

    memset(g_flash_s_regs, 0, sizeof(g_flash_s_regs));
    memset(g_flash_ns_regs, 0, sizeof(g_flash_ns_regs));
    memset(g_ns_mem, 0xFF, FLASH_SZ);
    memset(g_s_mem, 0xFF, FLASH_SZ);
    FLASH_OPTR = FLASH_OPTR_DBANK;
    g_s_ops = g_ns_ops = g_nops = 0;
    g_fail_op = 0;
    memset(g_op_cr, 0, sizeof(g_op_cr));
    memset(g_op_secure, 0, sizeof(g_op_secure));
    for (i = 0; i < (int)sizeof(g_data); i++)
        g_data[i] = (uint8_t)(0x30 + i);
}

static void teardown(void)
{
}

static uint8_t *ns_ptr(uint32_t a)
{
    return g_ns_mem + (a - FLASHMEM_ADDRESS_SPACE);
}

static uint8_t *s_ptr(uint32_t a)
{
    return g_s_mem + (a - FLASHMEM_ADDRESS_SPACE);
}

static int is_erased(const uint8_t *p, int len)
{
    int i;

    for (i = 0; i < len; i++)
        if (p[i] != 0xFF)
            return 0;
    return 1;
}

/* Write 16 bytes at a 0x08 address that must be secure: the data lands
 * in the 0x0C alias through FLASH_CR, and the 0x08 alias is untouched. */
static void check_write_secure(uint32_t addr)
{
    ck_assert_int_eq(hal_flash_write(addr, g_data, 16), 0);
    ck_assert_int_eq(g_s_ops, 1);
    ck_assert_int_eq(g_ns_ops, 0);
    ck_assert_int_eq(memcmp(s_ptr(addr), g_data, 16), 0);
    ck_assert_int_eq(is_erased(ns_ptr(addr), 16), 1);
    ck_assert_uint_eq(FLASH_CR & FLASH_CR_PG, 0);
}

/* Write 16 bytes that must be non-secure: the data lands at the 0x08
 * address through FLASH_NS_CR, and the 0x0C alias is untouched. */
static void check_write_nonsecure(uint32_t addr, uint32_t in_addr)
{
    ck_assert_int_eq(hal_flash_write(in_addr, g_data, 16), 0);
    ck_assert_int_eq(g_ns_ops, 1);
    ck_assert_int_eq(g_s_ops, 0);
    ck_assert_int_eq(memcmp(ns_ptr(addr), g_data, 16), 0);
    ck_assert_int_eq(is_erased(s_ptr(addr), 16), 1);
    ck_assert_uint_eq(FLASH_NS_CR & FLASH_CR_PG, 0);
}

/* Write 32 bytes starting 16 bytes before a boundary: the first unit
 * goes to one interface and alias, the second to the other. */
static void check_write_across(uint32_t boundary, int first_secure)
{
    uint32_t a = boundary - 16;

    ck_assert_int_eq(hal_flash_write(a, g_data, 32), 0);
    ck_assert_int_eq(g_s_ops, 1);
    ck_assert_int_eq(g_ns_ops, 1);
    ck_assert_int_eq(g_op_secure[0], first_secure);
    ck_assert_int_eq(g_op_secure[1], !first_secure);
    ck_assert_int_eq(memcmp(first_secure ? s_ptr(a) : ns_ptr(a),
        g_data, 16), 0);
    ck_assert_int_eq(memcmp(first_secure ? ns_ptr(boundary) :
        s_ptr(boundary), g_data + 16, 16), 0);
    ck_assert_int_eq(is_erased(first_secure ? ns_ptr(a) : s_ptr(a), 16), 1);
    ck_assert_int_eq(is_erased(first_secure ? s_ptr(boundary) :
        ns_ptr(boundary), 16), 1);
}

static uint32_t pnb(uint32_t cr)
{
    return (cr >> FLASH_CR_PNB_SHIFT) & FLASH_CR_PNB_MASK;
}

/* Erase one page and check the controller, page number and bank. */
static void check_erase(uint32_t in_addr, int secure, uint32_t page,
    int bker)
{
    ck_assert_int_eq(hal_flash_erase(in_addr, FLASH_PAGE_SIZE), 0);
    ck_assert_int_eq(g_nops, 1);
    ck_assert_int_eq(g_s_ops, secure ? 1 : 0);
    ck_assert_int_eq(g_ns_ops, secure ? 0 : 1);
    ck_assert_int_eq(g_op_secure[0], secure);
    ck_assert_uint_eq(pnb(g_op_cr[0]), page);
    ck_assert_uint_ne(g_op_cr[0] & FLASH_CR_PER, 0);
    ck_assert_int_eq((g_op_cr[0] & FLASH_CR_BKER) != 0, bker);
}

/* The layout under test is the one the request specifies. */
START_TEST(test_layout)
{
#if STM32U5_FLASH_SIZE_MB == 4
    ck_assert_uint_eq(BANK2, 0x08200000);
    ck_assert_uint_eq(FLASH_TOP, 0x083FFFFF);
    ck_assert_uint_eq(BOOT, 0x08040000);
    ck_assert_uint_eq(UPDATE, 0x08240000);
#else
    ck_assert_uint_eq(BANK2, 0x08100000);
    ck_assert_uint_eq(FLASH_TOP, 0x081FFFFF);
    ck_assert_uint_eq(BOOT, 0x08040000);
    ck_assert_uint_eq(UPDATE, 0x08140000);
#endif
    ck_assert_int_eq(flash_addr_is_secure(FLASHMEM_ADDRESS_SPACE), 1);
    ck_assert_int_eq(flash_addr_is_secure(BOOT - 1), 1);
    ck_assert_int_eq(flash_addr_is_secure(BOOT), 0);
    ck_assert_int_eq(flash_addr_is_secure(BANK2 - 1), 0);
    ck_assert_int_eq(flash_addr_is_secure(BANK2), 1);
    ck_assert_int_eq(flash_addr_is_secure(UPDATE - 1), 1);
    ck_assert_int_eq(flash_addr_is_secure(UPDATE), 0);
    ck_assert_int_eq(flash_addr_is_secure(FLASH_TOP), 0);
}
END_TEST

/* Bank 1, wolfBoot area (secure). */
START_TEST(test_write_bank1_secure)
{
    check_write_secure(FLASHMEM_ADDRESS_SPACE + 0x100);
}
END_TEST

/* Secure area into BOOT, secure area into UPDATE, and the end of
 * bank 1 (non-secure BOOT) into the start of bank 2 (secure). */
START_TEST(test_write_across_boot)
{
    check_write_across(BOOT, 1);
}
END_TEST

START_TEST(test_write_across_update)
{
    check_write_across(UPDATE, 1);
}
END_TEST

START_TEST(test_write_across_bank_end)
{
    check_write_across(BANK2, 0);
}
END_TEST

/* Last unit before BOOT: still secure. */
START_TEST(test_write_bank1_secure_last_unit)
{
    check_write_secure(BOOT - 16);
}
END_TEST

/* BOOT partition (non-secure). */
START_TEST(test_write_boot_nonsecure)
{
    check_write_nonsecure(BOOT, BOOT);
}
END_TEST

/* Bank 2, secure copy of wolfBoot. */
START_TEST(test_write_bank2_secure)
{
    check_write_secure(BANK2);
}
END_TEST

/* Last unit before UPDATE: still secure. */
START_TEST(test_write_bank2_secure_last_unit)
{
    check_write_secure(UPDATE - 16);
}
END_TEST

/* UPDATE partition (non-secure). */
START_TEST(test_write_update_nonsecure)
{
    check_write_nonsecure(UPDATE, UPDATE);
}
END_TEST

/* A secure-alias input in UPDATE is unaliased and routed as non-secure:
 * programmed at the 0x08 address through FLASH_NS_CR. */
START_TEST(test_write_update_alias_unaliased)
{
    check_write_nonsecure(UPDATE + 0x10, S_ALIAS(UPDATE + 0x10));
}
END_TEST

/* A secure-alias input in BOOT, likewise. */
START_TEST(test_write_boot_alias_unaliased)
{
    check_write_nonsecure(BOOT + 0x20, S_ALIAS(BOOT + 0x20));
}
END_TEST

/* A secure-alias input in the secure area stays secure. */
START_TEST(test_write_bank2_alias_secure)
{
    check_write_secure(BANK2 + 0x40);
    memset(s_ptr(BANK2 + 0x40), 0xFF, 16);
    g_s_ops = 0;
    ck_assert_int_eq(hal_flash_write(S_ALIAS(BANK2 + 0x40), g_data, 16), 0);
    ck_assert_int_eq(g_s_ops, 1);
    ck_assert_int_eq(g_ns_ops, 0);
    ck_assert_int_eq(memcmp(s_ptr(BANK2 + 0x40), g_data, 16), 0);
}
END_TEST

/* Above FLASH_TOP (in either alias): rejected, nothing programmed. */
START_TEST(test_write_above_top_rejected)
{
    ck_assert_int_eq(hal_flash_write(FLASH_TOP + 1, g_data, 16), -1);
    ck_assert_int_eq(hal_flash_write(S_ALIAS(FLASH_TOP + 1), g_data, 16), -1);
    ck_assert_int_eq(hal_flash_write(FLASH_TOP + 1 - 16, g_data, 32), -1);
    ck_assert_int_eq(g_s_ops + g_ns_ops, 0);
    ck_assert_uint_eq(FLASH_CR & FLASH_CR_PG, 0);
    ck_assert_uint_eq(FLASH_NS_CR & FLASH_CR_PG, 0);
}
END_TEST

START_TEST(test_erase_bank1_secure)
{
    check_erase(FLASHMEM_ADDRESS_SPACE, 1, 0, 0);
}
END_TEST

START_TEST(test_erase_bank1_secure_last_page)
{
    check_erase(BOOT - FLASH_PAGE_SIZE, 1,
        ((BOOT - FLASHMEM_ADDRESS_SPACE) >> 13) - 1, 0);
}
END_TEST

START_TEST(test_erase_boot_nonsecure)
{
    check_erase(BOOT, 0, (BOOT - FLASHMEM_ADDRESS_SPACE) >> 13, 0);
}
END_TEST

/* Bank 2 pages set BKER. */
START_TEST(test_erase_bank2_secure)
{
    check_erase(BANK2, 1, 0, 1);
}
END_TEST

START_TEST(test_erase_update_nonsecure)
{
    check_erase(UPDATE, 0, (UPDATE - BANK2) >> 13, 1);
}
END_TEST

START_TEST(test_erase_last_page)
{
    check_erase(FLASH_TOP + 1 - FLASH_PAGE_SIZE, 0,
        (FLASH_TOP + 1 - FLASH_PAGE_SIZE - BANK2) >> 13, 1);
}
END_TEST

START_TEST(test_erase_update_alias_unaliased)
{
    check_erase(S_ALIAS(UPDATE), 0, (UPDATE - BANK2) >> 13, 1);
}
END_TEST

/* With the banks swapped, BKER names the physical bank: inverted. */
START_TEST(test_erase_swapped_bker)
{
    FLASH_OPTR = FLASH_OPTR_DBANK | FLASH_OPTR_SWAP_BANK;
    check_erase(UPDATE, 0, (UPDATE - BANK2) >> 13, 0);
    setup();
    FLASH_OPTR = FLASH_OPTR_DBANK | FLASH_OPTR_SWAP_BANK;
    check_erase(FLASHMEM_ADDRESS_SPACE, 1, 0, 1);
}
END_TEST

/* An erase across the BOOT boundary switches controller per page. */
START_TEST(test_erase_across_boot_boundary)
{
    ck_assert_int_eq(hal_flash_erase(BOOT - FLASH_PAGE_SIZE,
        2 * FLASH_PAGE_SIZE), 0);
    ck_assert_int_eq(g_nops, 2);
    ck_assert_int_eq(g_op_secure[0], 1);
    ck_assert_int_eq(g_op_secure[1], 0);
    ck_assert_uint_eq(pnb(g_op_cr[1]), (BOOT - FLASHMEM_ADDRESS_SPACE) >> 13);
}
END_TEST

/* An erase across the bank 2 UPDATE boundary, likewise, both BKER. */
START_TEST(test_erase_across_update_boundary)
{
    ck_assert_int_eq(hal_flash_erase(UPDATE - FLASH_PAGE_SIZE,
        2 * FLASH_PAGE_SIZE), 0);
    ck_assert_int_eq(g_nops, 2);
    ck_assert_int_eq(g_op_secure[0], 1);
    ck_assert_int_eq(g_op_secure[1], 0);
    ck_assert_uint_ne(g_op_cr[0] & FLASH_CR_BKER, 0);
    ck_assert_uint_ne(g_op_cr[1] & FLASH_CR_BKER, 0);
}
END_TEST

START_TEST(test_erase_above_top_rejected)
{
    ck_assert_int_eq(hal_flash_erase(FLASH_TOP + 1, FLASH_PAGE_SIZE), -1);
    ck_assert_int_eq(hal_flash_erase(S_ALIAS(FLASH_TOP + 1),
        FLASH_PAGE_SIZE), -1);
    ck_assert_int_eq(g_nops, 0);
}
END_TEST

/* Across the BOOT and the UPDATE boundary, the first operation is secure
 * and the second is not. An error is read from the status register of the
 * controller that ran the operation, and stops there. */
START_TEST(test_write_error_stops)
{
    static const uint32_t boundary[] = { BOOT, UPDATE };
    int b;
    int op;

    for (b = 0; b < 2; b++) {
        for (op = 1; op <= 2; op++) {
            setup();
            g_fail_op = op;
            ck_assert_int_eq(hal_flash_write(boundary[b] - 16, g_data, 32),
                -1);
            ck_assert_int_eq(g_nops, op);
            ck_assert_int_eq(g_op_secure[op - 1], op == 1);
            ck_assert_uint_eq(FLASH_CR & FLASH_CR_PG, 0);
            ck_assert_uint_eq(FLASH_NS_CR & FLASH_CR_PG, 0);
        }
    }
}
END_TEST

START_TEST(test_erase_error_stops)
{
    static const uint32_t boundary[] = { BOOT, UPDATE };
    int b;
    int op;

    for (b = 0; b < 2; b++) {
        for (op = 1; op <= 2; op++) {
            setup();
            g_fail_op = op;
            ck_assert_int_eq(hal_flash_erase(boundary[b] - FLASH_PAGE_SIZE,
                2 * FLASH_PAGE_SIZE), -1);
            ck_assert_int_eq(g_nops, op);
            ck_assert_int_eq(g_op_secure[op - 1], op == 1);
            ck_assert_uint_eq(FLASH_CR & FLASH_CR_PER, 0);
            ck_assert_uint_eq(FLASH_NS_CR & FLASH_CR_PER, 0);
        }
    }
}
END_TEST

Suite *stm32u5_tz_dualbank_suite(void)
{
    Suite *s = suite_create("stm32u5-tz-dualbank");
    TCase *tc = tcase_create("stm32u5-tz-dualbank");

    tcase_add_checked_fixture(tc, setup, teardown);
    tcase_add_test(tc, test_layout);
    tcase_add_test(tc, test_write_bank1_secure);
    tcase_add_test(tc, test_write_bank1_secure_last_unit);
    tcase_add_test(tc, test_write_boot_nonsecure);
    tcase_add_test(tc, test_write_bank2_secure);
    tcase_add_test(tc, test_write_bank2_secure_last_unit);
    tcase_add_test(tc, test_write_update_nonsecure);
    tcase_add_test(tc, test_write_update_alias_unaliased);
    tcase_add_test(tc, test_write_boot_alias_unaliased);
    tcase_add_test(tc, test_write_bank2_alias_secure);
    tcase_add_test(tc, test_write_above_top_rejected);
    tcase_add_test(tc, test_write_across_boot);
    tcase_add_test(tc, test_write_across_update);
    tcase_add_test(tc, test_write_across_bank_end);
    tcase_add_test(tc, test_erase_bank1_secure);
    tcase_add_test(tc, test_erase_bank1_secure_last_page);
    tcase_add_test(tc, test_erase_boot_nonsecure);
    tcase_add_test(tc, test_erase_bank2_secure);
    tcase_add_test(tc, test_erase_update_nonsecure);
    tcase_add_test(tc, test_erase_last_page);
    tcase_add_test(tc, test_erase_update_alias_unaliased);
    tcase_add_test(tc, test_erase_swapped_bker);
    tcase_add_test(tc, test_erase_across_boot_boundary);
    tcase_add_test(tc, test_erase_across_update_boundary);
    tcase_add_test(tc, test_erase_above_top_rejected);
    tcase_add_test(tc, test_write_error_stops);
    tcase_add_test(tc, test_erase_error_stops);
    suite_add_tcase(s, tc);

    return s;
}

static uint8_t *map_flash(uintptr_t addr)
{
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
    void *p;

#ifdef MAP_FIXED_NOREPLACE
    flags |= MAP_FIXED_NOREPLACE;
#endif
#ifdef MAP_NORESERVE
    flags |= MAP_NORESERVE;
#endif
    p = mmap((void *)addr, FLASH_SZ, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (p == MAP_FAILED)
        return NULL;
    if (p != (void *)addr) {
        munmap(p, FLASH_SZ);
        return NULL;
    }
    return p;
}

int main(void)
{
    int fails;
    Suite *s;
    SRunner *sr;

    g_ns_mem = map_flash(FLASHMEM_ADDRESS_SPACE);
    g_s_mem = map_flash(FLASH_SECURE_MMAP_BASE);
    if (g_ns_mem == NULL || g_s_mem == NULL)
        return 99;

    s = stm32u5_tz_dualbank_suite();
    sr = srunner_create(s);
    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);

    munmap(g_ns_mem, FLASH_SZ);
    munmap(g_s_mem, FLASH_SZ);

    return fails;
}
