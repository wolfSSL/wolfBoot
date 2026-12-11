/* unit-zynqmp-sec-bl33.c
 *
 * Coverage for the ZynqMP eFuse security state read as BL33, where the eFuse
 * cache comes through the PMU firmware (PM_EFUSE_ACCESS). The firmware
 * reports success for SEC_CTRL whether or not its build grants the field,
 * writing the word only when it does, so an unwritten word must fail the
 * read rather than pass as "no fuses set". The functions under test are
 * extracted verbatim from hal/zynq.c by the Makefile.
 *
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
#include <stddef.h>
#include <string.h>

#define WOLFBOOT_ZYNQMP_SEC_STATE

#include "hal/zynq.h"

#define wolfBoot_printf(...) do {} while (0)

#define PM_ARGS_CNT        8
#define PM_EFUSE_ACCESS    0x35
typedef struct pmu_efuse {
    uint64_t src;
    uint32_t size;
    uint32_t offset;
    uint32_t flag;
    uint32_t pufUserFuse;
} pmu_efuse;

static uint8_t efuseBuf[sizeof(pmu_efuse) + 48];

/* What the fake PMU firmware does for a SEC_CTRL read */
enum { FW_FULL, FW_MASKED, FW_UNGRANTED, FW_DENIED, FW_WRITE_STATUS };
static int fw_mode;
static uint32_t fuse_sec_ctrl;
static int sec_ctrl_reads;
/* USER_0..USER_7 as the fake firmware returns them, in the same modes; a
 * write ORs bits in, as programming a fuse does */
static uint32_t fuse_user[8];
static int user_writes;
static int last_write_row;
static uint32_t last_write_bits;

static void flush_dcache_range(unsigned long start, unsigned long end)
{
    (void)start;
    (void)end;
}

static int pmu_request(uint32_t api_id, uint32_t arg0, uint32_t arg1,
    uint32_t arg2, uint32_t arg3, uint32_t *ret_payload)
{
    pmu_efuse *cmd = (pmu_efuse *)(uintptr_t)(((uint64_t)arg0 << 32) | arg1);
    uint32_t *data = (uint32_t *)(uintptr_t)cmd->src;

    (void)arg2;
    (void)arg3;
    ck_assert_uint_eq(api_id, PM_EFUSE_ACCESS);
#ifdef ZYNQMP_EFUSE_BURN
    ck_assert_uint_le(cmd->flag, 1);
#else
    ck_assert_uint_eq(cmd->flag, 0);
#endif
    ret_payload[0] = 0;
    ret_payload[1] = 0;
    if (cmd->offset == ((ZYNQMP_EFUSE_SEC_CTRL - ZYNQMP_EFUSE_BASE) & 0xFF)) {
        sec_ctrl_reads++;
        ck_assert_uint_eq(cmd->size, 1);
        if (fw_mode == FW_FULL) {
            data[0] = fuse_sec_ctrl;
        }
        else if (fw_mode == FW_MASKED) {
            /* XSK_ACCESS_SECURE_CRITICAL_EFUSE alone */
            data[0] = fuse_sec_ctrl & 0x5FFFFFFFU;
        }
        else if (fw_mode == FW_DENIED) {
            ret_payload[0] = 30;
        }
        /* FW_UNGRANTED: success, word left as it was */
        return 0;
    }
    if ((cmd->offset >= 0x20U) && (cmd->offset < 0x40U)) {
        int row = (int)(cmd->offset - 0x20U) / 4;
        ck_assert_uint_eq(cmd->size, 1);
        if (fw_mode == FW_DENIED) {
            ret_payload[0] = 30;
        }
        else if (cmd->flag == 1U) {
            user_writes++;
            last_write_row = row;
            last_write_bits = data[0];
            if (fw_mode == FW_WRITE_STATUS)
                ret_payload[1] = 5;
            else
                fuse_user[row] |= data[0];
        }
        else if ((fw_mode == FW_FULL) || (fw_mode == FW_WRITE_STATUS)) {
            data[0] = fuse_user[row];
        }
        return 0;
    }
    /* PUF and PPK0 fields are not granted by the fake firmware */
    ret_payload[0] = 30;
    return 0;
}

#include "sec_bl33_extract.h"
#ifdef ZYNQMP_EFUSE_BURN
#include "sec_bl33_burn_extract.h"
#endif

static void fw_reset(int mode, uint32_t sec_ctrl)
{
    fw_mode = mode;
    fuse_sec_ctrl = sec_ctrl;
    sec_ctrl_reads = 0;
    memset(fuse_user, 0, sizeof(fuse_user));
    user_writes = 0;
    last_write_row = -1;
    last_write_bits = 0;
}

START_TEST(test_full_read)
{
    zynqmp_sec_state state;

    fw_reset(FW_FULL, ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS);
    ck_assert_int_eq(zynqmp_sec_state_get(&state), 0);
    ck_assert_uint_eq(state.sec_ctrl, ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS);
    ck_assert_uint_eq(state.puf_chash, 0);
    ck_assert_uint_eq(state.puf_misc, 0);
    ck_assert_int_eq(sec_ctrl_reads, 1);
    ck_assert_int_eq(zynqmp_sec_policy_check(ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS),
        0);
    ck_assert_int_eq(zynqmp_sec_policy_check(ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS |
        ZYNQMP_EFUSE_SEC_CTRL_ENC_ONLY), -1);
}
END_TEST

START_TEST(test_virgin_part)
{
    fw_reset(FW_FULL, 0);
    ck_assert_int_eq(zynqmp_sec_policy_check(ZYNQMP_EFUSE_SEC_CTRL_RSA_EN), -1);
}
END_TEST

START_TEST(test_ungranted_fails)
{
    zynqmp_sec_state state;

    /* The firmware says success but never wrote SEC_CTRL. */
    fw_reset(FW_UNGRANTED, ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS);
    ck_assert_int_eq(zynqmp_sec_state_get(&state), -1);
    ck_assert_uint_eq(state.sec_ctrl, 0);
    ck_assert_int_eq(zynqmp_sec_policy_check(ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS),
        -1);
}
END_TEST

START_TEST(test_denied_fails)
{
    zynqmp_sec_state state;

    fw_reset(FW_DENIED, ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS);
    ck_assert_int_eq(zynqmp_sec_state_get(&state), -1);
    ck_assert_int_eq(zynqmp_sec_policy_check(ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS),
        -1);
}
END_TEST

START_TEST(test_masked_only_clears)
{
    /* A masked read hides PPK1_WRLK: the policy fails, it never passes a
     * part that lacks a required bit. */
    fw_reset(FW_MASKED, ZYNQMP_EFUSE_SEC_CTRL_PPK1_WRLK |
        ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS);
    ck_assert_int_eq(zynqmp_sec_policy_check(ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS),
        0);
    ck_assert_int_eq(zynqmp_sec_policy_check(ZYNQMP_EFUSE_SEC_CTRL_PPK1_WRLK),
        -1);
}
END_TEST

START_TEST(test_user_row_read)
{
    uint32_t v = 0;

    /* A fully programmed row is a real value, not an unwritten one */
    fw_reset(FW_FULL, 0);
    fuse_user[0] = 0xFFFFFFFFU;
    ck_assert_int_eq(zynqmp_user_efuse_read(0, &v), 0);
    ck_assert_uint_eq(v, 0xFFFFFFFFU);
    fuse_user[0] = 0x00000005U;
    ck_assert_int_eq(zynqmp_user_efuse_read(0, &v), 0);
    ck_assert_uint_eq(v, 0x00000005U);

    /* Success without a write must not read as a fully set row */
    fw_reset(FW_UNGRANTED, 0);
    ck_assert_int_eq(zynqmp_user_efuse_read(0, &v), -1);
    fw_reset(FW_DENIED, 0);
    ck_assert_int_eq(zynqmp_user_efuse_read(0, &v), -1);
}
END_TEST

START_TEST(test_cache_read_bounds)
{
    uint32_t v[13];

    fw_reset(FW_FULL, 0);
    ck_assert_int_eq(zynqmp_efuse_cache_read(0x58, v, 0), -1);
    ck_assert_int_eq(zynqmp_efuse_cache_read(0x58, v, 13), -1);
    ck_assert_int_eq(sec_ctrl_reads, 0);
}
END_TEST

#ifdef ZYNQMP_EFUSE_BURN
/* Only the bits not yet set go to the PMU, and only to the policy row */
START_TEST(test_burn_revocation_row)
{
    fw_reset(FW_FULL, 0);
    fuse_user[ZYNQMP_EFUSE_REVOKE_ROW] = 0x1U;
    ck_assert_int_eq(hal_revoke_keys(0x5U), 0);
    ck_assert_int_eq(user_writes, 1);
    ck_assert_int_eq(last_write_row, ZYNQMP_EFUSE_REVOKE_ROW);
    ck_assert_uint_eq(last_write_bits, 0x4U);
    ck_assert_uint_eq(hal_get_revoked_keys(), 0x5U);

    /* Nothing new: no PMU write at all */
    ck_assert_int_eq(hal_revoke_keys(0x5U), 0);
    ck_assert_int_eq(user_writes, 1);
}
END_TEST

START_TEST(test_burn_security_version_rows)
{
    uint32_t svn = 0;

    fw_reset(FW_FULL, 0);
    ck_assert_int_eq(hal_raise_security_version(3), 0);
    ck_assert_int_eq(user_writes, 1);
    ck_assert_int_eq(last_write_row, ZYNQMP_EFUSE_SVN_ROW);
    ck_assert_uint_eq(last_write_bits, 0x7U);
    ck_assert_int_eq(hal_get_security_version(&svn), 0);
    ck_assert_uint_eq(svn, 3U);

    /* Crossing into the second counter row writes only that row's bits */
    user_writes = 0;
    ck_assert_int_eq(hal_raise_security_version(34), 0);
    ck_assert_int_eq(user_writes, 2);
    ck_assert_int_eq(last_write_row, ZYNQMP_EFUSE_SVN_ROW + 1);
    ck_assert_uint_eq(last_write_bits, 0x3U);
    ck_assert_int_eq(hal_get_security_version(&svn), 0);
    ck_assert_uint_eq(svn, 34U);

    /* A floor the rows cannot hold is refused without a write */
    user_writes = 0;
    ck_assert_int_eq(
        hal_raise_security_version(ZYNQMP_EFUSE_SVN_NROWS * 32 + 1), -1);
    ck_assert_int_eq(user_writes, 0);
}
END_TEST

/* Either PMU status word failing the write fails the setter */
START_TEST(test_burn_pmu_errors)
{
    fw_reset(FW_WRITE_STATUS, 0);
    ck_assert_int_eq(hal_revoke_keys(0x2U), -1);
    ck_assert_int_eq(hal_raise_security_version(1), -1);
    ck_assert_int_eq(user_writes, 2);

    fw_reset(FW_DENIED, 0);
    ck_assert_int_eq(hal_revoke_keys(0x2U), -1);
    ck_assert_int_eq(user_writes, 0);
    ck_assert_int_eq(zynqmp_user_efuse_program(ZYNQMP_EFUSE_REVOKE_ROW, 0x2U),
        -1);
    ck_assert_int_eq(zynqmp_user_efuse_program(ZYNQMP_EFUSE_REVOKE_ROW, 0U),
        0);
}
END_TEST
#endif

static Suite *sec_bl33_suite(void)
{
    Suite *s = suite_create("zynqmp-sec-bl33");
    TCase *tc = tcase_create("sec_state");

    tcase_add_test(tc, test_full_read);
    tcase_add_test(tc, test_virgin_part);
    tcase_add_test(tc, test_ungranted_fails);
    tcase_add_test(tc, test_denied_fails);
    tcase_add_test(tc, test_masked_only_clears);
    tcase_add_test(tc, test_cache_read_bounds);
    tcase_add_test(tc, test_user_row_read);
#ifdef ZYNQMP_EFUSE_BURN
    tcase_add_test(tc, test_burn_revocation_row);
    tcase_add_test(tc, test_burn_security_version_rows);
    tcase_add_test(tc, test_burn_pmu_errors);
#endif
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = sec_bl33_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
