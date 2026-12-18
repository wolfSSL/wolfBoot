/* unit-tpm-policy-nv.c
 *
 * Unit tests for the TPM policy NV platform hierarchy lock.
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

#define WOLFBOOT_TPM_POLICY_NV
#define WOLFBOOT_KEY_REVOCATION

#include "wolfboot/wolfboot.h"
#include "tpm.h"

WOLFTPM2_DEV wolftpm_dev;

static int hc_calls;
static TPM_RC hc_ret;
static HierarchyControl_In hc_last;
static int auth_set;

TPM_RC TPM2_HierarchyControl(HierarchyControl_In* in)
{
    hc_calls++;
    hc_last = *in;
    /* The empty platform password must be in slot 0 for the call */
    ck_assert_int_eq(auth_set, 1);
    return hc_ret;
}

int wolfTPM2_SetAuthPassword(WOLFTPM2_DEV* dev, int index,
    const TPM2B_AUTH* auth)
{
    (void)dev;
    (void)auth;
    if (index == 0)
        auth_set = 1;
    return 0;
}

int wolfTPM2_UnsetAuth(WOLFTPM2_DEV* dev, int index)
{
    (void)dev;
    if (index == 0)
        auth_set = 0;
    return 0;
}

/* The NV value paths are covered by the TPM simulator job */
int wolfTPM2_NVOpen(WOLFTPM2_DEV* dev, WOLFTPM2_NV* nv, word32 nvIndex,
    const byte* auth, word32 authSz)
{
    (void)dev; (void)nv; (void)nvIndex; (void)auth; (void)authSz;
    return TPM_RC_FAILURE;
}

int wolfTPM2_SetAuthHandle(WOLFTPM2_DEV* dev, int index,
    const WOLFTPM2_HANDLE* handle)
{
    (void)dev; (void)index; (void)handle;
    return 0;
}

int wolfTPM2_NVReadAuth(WOLFTPM2_DEV* dev, WOLFTPM2_NV* nv, word32 nvIndex,
    byte* dataBuf, word32* pDataSz, word32 offset)
{
    (void)dev; (void)nv; (void)nvIndex; (void)dataBuf; (void)pDataSz;
    (void)offset;
    return TPM_RC_FAILURE;
}

int wolfTPM2_GetNvAttributesTemplate(TPM_HANDLE auth, word32* nvAttributes)
{
    (void)auth;
    *nvAttributes = 0;
    return 0;
}

int wolfTPM2_NVCreateAuth(WOLFTPM2_DEV* dev, WOLFTPM2_HANDLE* parent,
    WOLFTPM2_NV* nv, word32 nvIndex, word32 nvAttributes, word32 maxSize,
    const byte* auth, int authSz)
{
    (void)dev; (void)parent; (void)nv; (void)nvIndex; (void)nvAttributes;
    (void)maxSize; (void)auth; (void)authSz;
    return TPM_RC_FAILURE;
}

TPM_RC TPM2_NV_SetBits(NV_SetBits_In* in)
{
    (void)in;
    return TPM_RC_FAILURE;
}

#include "../../src/tpm_policy_nv.c"

/* Runs in a forked process per test, so the cached lock state starts clear */
static void reset(void)
{
    hc_calls = 0;
    hc_ret = TPM_RC_SUCCESS;
    auth_set = 0;
    memset(&hc_last, 0xA5, sizeof(hc_last));
}

START_TEST(test_lock_disables_platform_hierarchy)
{
    reset();
    ck_assert_int_eq(wolfBoot_tpm_policy_nv_lock(), 0);
    ck_assert_int_eq(hc_calls, 1);
    ck_assert_uint_eq(hc_last.authHandle, TPM_RH_PLATFORM);
    ck_assert_uint_eq(hc_last.enable, TPM_RH_PLATFORM);
    ck_assert_uint_eq(hc_last.state, 0);
    ck_assert_int_eq(auth_set, 0);

    /* Platform auth is gone after the first call: no second request */
    ck_assert_int_eq(wolfBoot_tpm_policy_nv_lock(), 0);
    ck_assert_int_eq(hc_calls, 1);
}
END_TEST

START_TEST(test_lock_failure_is_not_cached)
{
    reset();
    hc_ret = TPM_RC_FAILURE;
    ck_assert_int_eq(wolfBoot_tpm_policy_nv_lock(), -1);
    ck_assert_int_eq(auth_set, 0);
    ck_assert_int_eq(wolfBoot_tpm_policy_nv_lock(), -1);
    ck_assert_int_eq(hc_calls, 2);

    hc_ret = TPM_RC_SUCCESS;
    ck_assert_int_eq(wolfBoot_tpm_policy_nv_lock(), 0);
    ck_assert_int_eq(hc_calls, 3);
}
END_TEST

/* An unreadable revocation index revokes every key */
START_TEST(test_unreadable_index_revokes_all)
{
    reset();
    ck_assert_uint_eq(hal_get_revoked_keys(), 0xFFFFFFFFU);
}
END_TEST

static Suite *policy_nv_suite(void)
{
    Suite *s = suite_create("tpm-policy-nv");
    TCase *tc = tcase_create("lock");

    tcase_add_test(tc, test_lock_disables_platform_hierarchy);
    tcase_add_test(tc, test_lock_failure_is_not_cached);
    tcase_add_test(tc, test_unreadable_index_revokes_all);
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = policy_nv_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
