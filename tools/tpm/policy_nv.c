/* policy_nv.c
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

/* Test tool for WOLFBOOT_TPM_POLICY_NV: print the policy indices, delete them
 * (-clear) or replace them with owner indices (-foreign). Needs platform auth,
 * so only before wolfBoot locks the platform hierarchy. */

#include <wolfssl/wolfcrypt/settings.h>
#include <wolftpm/tpm2_wrap.h>
#include <hal/tpm_io.h>
#include "wolfboot/wolfboot.h"
#include "tpm.h"

#include <stdio.h>

static void usage(void)
{
    printf("Expected usage:\n");
    printf("./tools/tpm/policy_nv [-clear] [-foreign]\n");
    printf("* (no option): print \"revoked <hex mask>|none\" and \"svn <n>\"\n");
    printf("* -clear: delete both indices (platform auth)\n");
    printf("* -foreign: define owner indices with AUTHWRITE in their place\n");
}

/* Returns 1 and the value if the index holds data, 0 if it is undefined or
 * never written, or a negative TPM error. */
static int read_index(WOLFTPM2_DEV *dev, word32 index, word64 *val)
{
    WOLFTPM2_NV nv;
    byte buf[8];
    word32 readSz = sizeof(buf);
    int rc, i;

    *val = 0;
    XMEMSET(&nv, 0, sizeof(nv));
    rc = wolfTPM2_NVOpen(dev, &nv, index, NULL, 0);
    if (rc != 0) {
        if ((rc > 0) && (rc & RC_FMT1) &&
                ((rc & RC_MAX_FMT1) == TPM_RC_HANDLE))
            return 0;
        return (rc < 0) ? rc : -rc;
    }
    if ((nv.attributes & TPMA_NV_WRITTEN) == 0)
        return 0;
    wolfTPM2_SetAuthHandle(dev, 0, &nv.handle);
    rc = wolfTPM2_NVReadAuth(dev, &nv, index, buf, &readSz, 0);
    wolfTPM2_UnsetAuth(dev, 0);
    if (rc != 0)
        return (rc < 0) ? rc : -rc;
    for (i = 0; i < (int)readSz; i++)
        *val = (*val << 8) | buf[i];
    return 1;
}

static int delete_index(WOLFTPM2_DEV *dev, TPMI_RH_NV_AUTH auth, word32 index)
{
    WOLFTPM2_HANDLE parent;
    int rc;

    XMEMSET(&parent, 0, sizeof(parent));
    parent.hndl = auth;
    wolfTPM2_SetAuthPassword(dev, 0, NULL);
    rc = wolfTPM2_NVDeleteAuth(dev, &parent, index);
    wolfTPM2_UnsetAuth(dev, 0);
    if ((rc & RC_FMT1) && ((rc & RC_MAX_FMT1) == TPM_RC_HANDLE))
        rc = 0;
    return rc;
}

static int define_foreign(WOLFTPM2_DEV *dev, word32 index)
{
    WOLFTPM2_HANDLE parent;
    WOLFTPM2_NV nv;
    word32 attr = 0;
    int rc;

    XMEMSET(&parent, 0, sizeof(parent));
    XMEMSET(&nv, 0, sizeof(nv));
    parent.hndl = TPM_RH_OWNER;
    wolfTPM2_GetNvAttributesTemplate(TPM_RH_OWNER, &attr);
    attr &= ~TPMA_NV_TPM_NT;
    attr |= ((word32)TPM_NT_BITS << 4);
    wolfTPM2_SetAuthPassword(dev, 0, NULL);
    rc = wolfTPM2_NVCreateAuth(dev, &parent, &nv, index, attr, 8, NULL, 0);
    wolfTPM2_UnsetAuth(dev, 0);
    wolfTPM2_UnsetAuth(dev, 1);
    return rc;
}

int main(int argc, char *argv[])
{
    WOLFTPM2_DEV dev;
    word64 val = 0;
    word32 svn = 0;
    int doClear = 0, doForeign = 0;
    int rc;

    if (argc > 1) {
        if (XSTRCMP(argv[1], "-clear") == 0)
            doClear = 1;
        else if (XSTRCMP(argv[1], "-foreign") == 0)
            doForeign = 1;
        else {
            usage();
            return (XSTRCMP(argv[1], "-h") == 0) ? 0 : -1;
        }
    }

    XMEMSET(&dev, 0, sizeof(dev));
#ifndef WOLFTPM_ADV_IO
    rc = wolfTPM2_Init(&dev, TPM2_IoCb, NULL);
#else
    rc = wolfTPM2_Init(&dev, NULL, NULL);
#endif
    if (rc != 0) {
        fprintf(stderr, "wolfTPM2_Init failed 0x%x\n", rc);
        return 1;
    }

    if (doClear || doForeign) {
        rc = delete_index(&dev, TPM_RH_PLATFORM, WOLFBOOT_TPM_REVOKE_NV_INDEX);
        if (rc == 0)
            rc = delete_index(&dev, TPM_RH_PLATFORM, WOLFBOOT_TPM_SVN_NV_INDEX);
        if (rc == 0)
            rc = delete_index(&dev, TPM_RH_OWNER, WOLFBOOT_TPM_REVOKE_NV_INDEX);
        if (rc == 0)
            rc = delete_index(&dev, TPM_RH_OWNER, WOLFBOOT_TPM_SVN_NV_INDEX);
        if ((rc == 0) && doForeign) {
            rc = define_foreign(&dev, WOLFBOOT_TPM_REVOKE_NV_INDEX);
            if (rc == 0)
                rc = define_foreign(&dev, WOLFBOOT_TPM_SVN_NV_INDEX);
        }
    }
    else {
        rc = read_index(&dev, WOLFBOOT_TPM_REVOKE_NV_INDEX, &val);
        if (rc == 1)
            printf("revoked %08x\n", (unsigned int)(val & 0xFFFFFFFFU));
        else if (rc == 0)
            printf("revoked none\n");
        if (rc >= 0)
            rc = read_index(&dev, WOLFBOOT_TPM_SVN_NV_INDEX, &val);
        if (rc >= 0) {
            while (val != 0) {
                svn++;
                val >>= 1;
            }
            printf("svn %u\n", (unsigned int)svn);
            rc = 0;
        }
    }

    if (rc != 0)
        fprintf(stderr, "Failure 0x%x: %s\n", rc < 0 ? -rc : rc,
            wolfTPM2_GetRCString(rc < 0 ? -rc : rc));
    wolfTPM2_Cleanup(&dev);
    return (rc == 0) ? 0 : 1;
}
