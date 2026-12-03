/* tpm_policy_nv.c
 *
 * TPM NV backend for the key revocation mask and the security version floor.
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

/* Both values live in TPM_NT_BITS indices, written only with TPM2_NV_SetBits:
 * the TPM never clears a bit, so neither value can go back, even with
 * platform authorization. The security version is unary (bits 0..svn-1). */

#include "user_settings.h"

#ifdef WOLFBOOT_TPM_POLICY_NV

#include "hal.h"
#include "tpm.h"
#include <wolftpm/tpm2_wrap.h>
#include <string.h>

/* A TPM_NT_BITS index holds one UINT64 */
#define POLICY_NV_SIZE 8
#define POLICY_NV_ATTR_MASK (TPMA_NV_PLATFORMCREATE | TPMA_NV_PPWRITE | \
    TPMA_NV_OWNERWRITE | TPMA_NV_AUTHWRITE | TPMA_NV_POLICYWRITE | \
    TPMA_NV_TPM_NT | TPMA_NV_CLEAR_STCLEAR | TPMA_NV_ORDERLY)
#define POLICY_NV_ATTR (TPMA_NV_PLATFORMCREATE | TPMA_NV_PPWRITE | \
    ((word32)TPM_NT_BITS << 4))

/* Returns 0 with the index value (0 if the index is not defined or never
 * written), or -1 if it cannot be read or was not created by this backend. */
static int policy_nv_read(word32 index, uint64_t *val)
{
    WOLFTPM2_DEV *dev = &wolftpm_dev;
    WOLFTPM2_NV nv;
    byte buf[POLICY_NV_SIZE];
    word32 readSz = sizeof(buf);
    int rc;
    int i;

    *val = 0;
    memset(&nv, 0, sizeof(nv));
    rc = wolfTPM2_NVOpen(dev, &nv, index, NULL, 0);
    if (rc != 0) {
        if ((rc & RC_FMT1) && ((rc & RC_MAX_FMT1) == TPM_RC_HANDLE)) {
            return 0;
        }
        return -1;
    }
    if ((nv.attributes & POLICY_NV_ATTR_MASK) != POLICY_NV_ATTR) {
        return -1;
    }
    /* Defined but not yet set (power lost between create and SetBits) */
    if ((nv.attributes & TPMA_NV_WRITTEN) == 0) {
        return 0;
    }
    wolfTPM2_SetAuthHandle(dev, 0, &nv.handle);
    rc = wolfTPM2_NVReadAuth(dev, &nv, index, buf, &readSz, 0);
    wolfTPM2_UnsetAuth(dev, 0);
    if ((rc != 0) || (readSz != sizeof(buf))) {
        return -1;
    }
    /* NV data is big-endian */
    for (i = 0; i < (int)sizeof(buf); i++) {
        *val = (*val << 8) | buf[i];
    }
    return 0;
}

static int policy_nv_set_bits(word32 index, uint64_t bits)
{
    WOLFTPM2_DEV *dev = &wolftpm_dev;
    WOLFTPM2_HANDLE parent;
    WOLFTPM2_NV nv;
    NV_SetBits_In in;
    word32 nvAttributes = 0;
    int rc;

    if (bits == 0) {
        return 0;
    }
    memset(&parent, 0, sizeof(parent));
    memset(&nv, 0, sizeof(nv));
    parent.hndl = TPM_RH_PLATFORM;

    wolfTPM2_GetNvAttributesTemplate(TPM_RH_PLATFORM, &nvAttributes);
    nvAttributes &= ~(TPMA_NV_AUTHWRITE | TPMA_NV_TPM_NT);
    nvAttributes |= ((word32)TPM_NT_BITS << 4);

    /* Created on first write (trust on first use) */
    rc = wolfTPM2_NVCreateAuth(dev, &parent, &nv, index, nvAttributes,
                               POLICY_NV_SIZE, NULL, 0);
    if (rc == TPM_RC_NV_DEFINED) {
        rc = 0;
    }
    wolfTPM2_UnsetAuth(dev, 1);
    if (rc != 0) {
        return -1;
    }

    memset(&in, 0, sizeof(in));
    in.authHandle = TPM_RH_PLATFORM;
    in.nvIndex = index;
    in.bits = bits;
    wolfTPM2_SetAuthPassword(dev, 0, NULL);
    rc = TPM2_NV_SetBits(&in);
    wolfTPM2_UnsetAuth(dev, 0);
    if (rc != 0) {
        return -1;
    }
    return 0;
}

int wolfBoot_tpm_policy_nv_lock(void)
{
    static int locked = 0;
    WOLFTPM2_DEV *dev = &wolftpm_dev;
    HierarchyControl_In in;
    int rc;

    /* Platform auth is gone after the first call */
    if (locked) {
        return 0;
    }

    /* Disable the platform hierarchy until the next Startup(CLEAR) (TCG PC
     * Client Platform spec, section 10): the OS cannot undefine the indices. */
    memset(&in, 0, sizeof(in));
    in.authHandle = TPM_RH_PLATFORM;
    in.enable = TPM_RH_PLATFORM;
    in.state = 0;
    wolfTPM2_SetAuthPassword(dev, 0, NULL);
    rc = TPM2_HierarchyControl(&in);
    wolfTPM2_UnsetAuth(dev, 0);
    if (rc != 0) {
        return -1;
    }
    locked = 1;
    return 0;
}

#ifdef WOLFBOOT_KEY_REVOCATION
uint32_t hal_get_revoked_keys(void)
{
    uint64_t val;

    /* Unreadable or foreign index: treat every key as revoked */
    if (policy_nv_read(WOLFBOOT_TPM_REVOKE_NV_INDEX, &val) != 0) {
        return 0xFFFFFFFFU;
    }
    return (uint32_t)val;
}

int hal_revoke_keys(uint32_t revoked)
{
    return policy_nv_set_bits(WOLFBOOT_TPM_REVOKE_NV_INDEX, revoked);
}
#endif /* WOLFBOOT_KEY_REVOCATION */

#ifdef WOLFBOOT_SECURITY_VERSION
int hal_get_security_version(uint32_t *svn)
{
    uint64_t val;
    uint32_t n = 0;

    if (svn == NULL) {
        return -1;
    }
    if (policy_nv_read(WOLFBOOT_TPM_SVN_NV_INDEX, &val) != 0) {
        return -1;
    }
    while (val != 0) {
        n++;
        val >>= 1;
    }
    *svn = n;
    return 0;
}

int hal_raise_security_version(uint32_t svn)
{
    uint64_t bits;

    if (svn > 64U) {
        return -1;
    }
    bits = (svn == 64U) ? ~(uint64_t)0 : (((uint64_t)1 << svn) - 1U);
    return policy_nv_set_bits(WOLFBOOT_TPM_SVN_NV_INDEX, bits);
}
#endif /* WOLFBOOT_SECURITY_VERSION */

#endif /* WOLFBOOT_TPM_POLICY_NV */
