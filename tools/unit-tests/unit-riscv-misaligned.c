/* unit-riscv-misaligned.c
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
 * The SBI misaligned load/store emulation, against a guest memory in which one
 * range faults.  The fault has to reach the OS with its own cause and address.
 */

#include <check.h>
#include <stdint.h>
#include <string.h>

#define MSTATUS_MPRV_BIT (1UL << 17)
#define MSTATUS_MXR_BIT  (1UL << 19)

#define GUEST_PC   0x10000UL
#define GUEST_DATA 0x20000UL
#define GUEST_LEN  0x100UL
#define OS_VECTOR  0x5000UL
#define FAULT_LEN  0x40UL

static uint8_t guest_text[GUEST_LEN];
static uint8_t guest_data[GUEST_LEN];
static unsigned long fault_base;     /* 0: nothing faults */
static unsigned long fault_cause;
static unsigned long mock_mcause;
static unsigned long mock_mtval;
static unsigned long os_cause;
static unsigned long os_epc;
static unsigned long os_tval;
static int os_faults;
static unsigned long regs[32];

#define csr_read(csr) (mock_##csr)

static uint8_t *guest_ptr(unsigned long a)
{
    if (fault_base != 0 && a >= fault_base && a < fault_base + FAULT_LEN) {
        mock_mcause = fault_cause;
        mock_mtval = a;
        return NULL;
    }
    if (a >= GUEST_PC && a < GUEST_PC + GUEST_LEN) {
        return &guest_text[a - GUEST_PC];
    }
    ck_assert_uint_ge(a, GUEST_DATA);
    ck_assert_uint_lt(a, GUEST_DATA + GUEST_LEN);
    return &guest_data[a - GUEST_DATA];
}

static int guest_load(unsigned long a, unsigned long bits, void *v,
    unsigned long n)
{
    uint8_t *p = guest_ptr(a);

    ck_assert_uint_eq(a % n, 0);
    if (p != NULL) {
        p = guest_ptr(a + n - 1);
    }
    ck_assert_uint_ne(bits & MSTATUS_MPRV_BIT, 0);
    /* Only instruction fetches may read execute-only pages. */
    ck_assert_int_eq((bits & MSTATUS_MXR_BIT) != 0,
                     a >= GUEST_PC && a < GUEST_PC + GUEST_LEN);
    if (p == NULL) {
        return -1;
    }
    memcpy(v, p - (n - 1), n);
    return 0;
}

static int sbi_mprv_load16(unsigned long a, unsigned long bits, uint16_t *v)
{
    return guest_load(a, bits, v, sizeof(*v));
}

static int sbi_mprv_load32(unsigned long a, unsigned long bits, uint32_t *v)
{
    return guest_load(a, bits, v, sizeof(*v));
}

static int sbi_mprv_lb(unsigned long a, uint8_t *v)
{
    return guest_load(a, MSTATUS_MPRV_BIT, v, sizeof(*v));
}

static int sbi_mprv_sb(unsigned long a, uint8_t v)
{
    uint8_t *p = guest_ptr(a);

    if (p == NULL) {
        return -1;
    }
    *p = v;
    return 0;
}

static unsigned long sbi_redirect_trap(unsigned long cause, unsigned long epc,
    unsigned long tval)
{
    os_cause = cause;
    os_epc = epc;
    os_tval = tval;
    os_faults++;
    return OS_VECTOR;
}

static unsigned long hal_va;
static unsigned long hal_val;
static unsigned long hal_n;
static int hal_ret;

static int sbi_hal_guest_store(unsigned long va, unsigned long val,
    unsigned long n)
{
    hal_va = va;
    hal_val = val;
    hal_n = n;
    return hal_ret;
}

#include "riscv_misaligned_extract.h"

static void setup(void)
{
    unsigned int i;

    memset(guest_text, 0, sizeof(guest_text));
    for (i = 0; i < GUEST_LEN; i++) {
        guest_data[i] = (uint8_t)(0x80U + i);
    }
    for (i = 0; i < 32; i++) {
        regs[i] = 0x1111111111111111UL * (i & 0xFU);
    }
    fault_base = 0;
    fault_cause = 0;
    os_faults = 0;
    hal_n = 0;
    hal_ret = 0;
}

static void put_insn(unsigned long pc, uint32_t insn, unsigned int len)
{
    memcpy(&guest_text[pc - GUEST_PC], &insn, len);
}

#define LD_X10   0x0005B503U  /* ld x10, 0(x11) */
#define LW_X10   0x0005A503U  /* lw x10, 0(x11) */
#define SD_X10   0x00A5B023U  /* sd x10, 0(x11) */
#define C_LD_X10 0x6188U      /* c.ld x10, 0(x11) */
#define SD_X0    0x0005B023U  /* sd x0, 0(x11) */
#define C_SD_X10 0xE188U      /* c.sd x10, 0(x11) */
#define AMOADD_X10 0x00A5B02FU  /* amoadd.d x0, x10, (x11) */
#define FLD_F10  0x0005B507U  /* fld f10, 0(x11) */

START_TEST(test_load)
{
    put_insn(GUEST_PC, LD_X10, 4);
    ck_assert_uint_eq(sbi_misaligned_ldst(regs, GUEST_PC, GUEST_DATA + 1, 4),
                      GUEST_PC + 4);
    ck_assert_uint_eq(regs[10], 0x8887868584838281UL);
    put_insn(GUEST_PC, LW_X10, 4);
    ck_assert_uint_eq(sbi_misaligned_ldst(regs, GUEST_PC, GUEST_DATA + 1, 4),
                      GUEST_PC + 4);
    ck_assert_uint_eq(regs[10], 0xFFFFFFFF84838281UL);
    put_insn(GUEST_PC, C_LD_X10, 2);
    ck_assert_uint_eq(sbi_misaligned_ldst(regs, GUEST_PC, GUEST_DATA + 3, 4),
                      GUEST_PC + 2);
    ck_assert_uint_eq(regs[10], 0x8A89888786858483UL);
    ck_assert_int_eq(os_faults, 0);
}
END_TEST

START_TEST(test_store)
{
    unsigned long v;

    put_insn(GUEST_PC, SD_X10, 4);
    regs[10] = 0x0123456789ABCDEFUL;
    ck_assert_uint_eq(sbi_misaligned_ldst(regs, GUEST_PC, GUEST_DATA + 5, 6),
                      GUEST_PC + 4);
    memcpy(&v, &guest_data[5], sizeof(v));
    ck_assert_uint_eq(v, 0x0123456789ABCDEFUL);
    ck_assert_uint_eq(guest_data[4], 0x84);
    ck_assert_uint_eq(guest_data[13], 0x8D);
    ck_assert_int_eq(os_faults, 0);
}
END_TEST

/* The second page of a straddling load is missing. */
START_TEST(test_load_fault)
{
    unsigned long before = regs[10];

    put_insn(GUEST_PC, LD_X10, 4);
    fault_base = GUEST_DATA + 0x40;
    fault_cause = 13;
    ck_assert_uint_eq(sbi_misaligned_ldst(regs, GUEST_PC, GUEST_DATA + 0x3D, 4),
                      OS_VECTOR);
    ck_assert_int_eq(os_faults, 1);
    ck_assert_uint_eq(os_cause, 13);
    ck_assert_uint_eq(os_epc, GUEST_PC);
    ck_assert_uint_eq(os_tval, GUEST_DATA + 0x40);
    ck_assert_uint_eq(regs[10], before);
}
END_TEST

START_TEST(test_store_fault)
{
    put_insn(GUEST_PC, SD_X10, 4);
    fault_base = GUEST_DATA + 0x40;
    fault_cause = 7;
    ck_assert_uint_eq(sbi_misaligned_ldst(regs, GUEST_PC, GUEST_DATA + 0x3D, 6),
                      OS_VECTOR);
    ck_assert_int_eq(os_faults, 1);
    ck_assert_uint_eq(os_cause, 7);
    ck_assert_uint_eq(os_tval, GUEST_DATA + 0x40);
}
END_TEST

/* M-mode reads the instruction with a load, the OS must see a fetch fault. */
START_TEST(test_fetch_fault)
{
    const unsigned long pc = GUEST_PC + 0x3E;

    put_insn(pc, LD_X10, 4);
    fault_base = GUEST_PC + 0x40;
    fault_cause = 13;
    ck_assert_uint_eq(sbi_misaligned_ldst(regs, pc, GUEST_DATA + 1, 4),
                      OS_VECTOR);
    ck_assert_uint_eq(os_cause, 12);
    ck_assert_uint_eq(os_epc, pc);
    ck_assert_uint_eq(os_tval, GUEST_PC + 0x40);
    fault_base = pc;
    fault_cause = 5;
    ck_assert_uint_eq(sbi_misaligned_ldst(regs, pc, GUEST_DATA + 1, 4),
                      OS_VECTOR);
    ck_assert_uint_eq(os_cause, 1);
    ck_assert_uint_eq(os_tval, pc);
    ck_assert_int_eq(os_faults, 2);
}
END_TEST

START_TEST(test_unhandled)
{
    put_insn(GUEST_PC, FLD_F10, 4);
    ck_assert_uint_eq(sbi_misaligned_ldst(regs, GUEST_PC, GUEST_DATA + 1, 4),
                      0);
    ck_assert_int_eq(os_faults, 0);
}
END_TEST

/* A denied store reaches the platform hook with its value and size; what the
 * hook or the decoder declines is left to the caller. */
START_TEST(test_denied_store)
{
    regs[10] = 0x0123456789ABCDEFUL;
    put_insn(GUEST_PC, SD_X10, 4);
    ck_assert_uint_eq(sbi_denied_store(regs, GUEST_PC, 0x200), GUEST_PC + 4);
    ck_assert_uint_eq(hal_va, 0x200);
    ck_assert_uint_eq(hal_val, 0x0123456789ABCDEFUL);
    ck_assert_uint_eq(hal_n, 8);
    put_insn(GUEST_PC, C_SD_X10, 2);
    ck_assert_uint_eq(sbi_denied_store(regs, GUEST_PC, 0x200), GUEST_PC + 2);
    ck_assert_uint_eq(hal_val, 0x0123456789ABCDEFUL);
    put_insn(GUEST_PC, SD_X0, 4);
    ck_assert_uint_eq(sbi_denied_store(regs, GUEST_PC, 0x200), GUEST_PC + 4);
    ck_assert_uint_eq(hal_val, 0);
    hal_ret = -1;
    ck_assert_uint_eq(sbi_denied_store(regs, GUEST_PC, 0x200), 0);
    hal_ret = 0;
    hal_n = 0;
    put_insn(GUEST_PC, AMOADD_X10, 4);
    ck_assert_uint_eq(sbi_denied_store(regs, GUEST_PC, 0x200), 0);
    put_insn(GUEST_PC, SD_X10, 4);
    fault_base = GUEST_PC;
    fault_cause = 13;
    ck_assert_uint_eq(sbi_denied_store(regs, GUEST_PC, 0x200), 0);
    ck_assert_uint_eq(hal_n, 0);
    ck_assert_int_eq(os_faults, 0);
}
END_TEST

int main(void)
{
    Suite *s = suite_create("riscv-misaligned");
    TCase *tc = tcase_create("ldst");
    SRunner *sr;
    int fails;

    tcase_add_checked_fixture(tc, setup, NULL);
    tcase_add_test(tc, test_load);
    tcase_add_test(tc, test_store);
    tcase_add_test(tc, test_load_fault);
    tcase_add_test(tc, test_store_fault);
    tcase_add_test(tc, test_fetch_fault);
    tcase_add_test(tc, test_unhandled);
    tcase_add_test(tc, test_denied_store);
    suite_add_tcase(s, tc);
    sr = srunner_create(s);
    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
