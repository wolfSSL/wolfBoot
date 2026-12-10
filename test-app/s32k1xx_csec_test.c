/* s32k1xx_csec_test.c
 *
 * CSEc (SHE) console commands for the NXP S32K1xx / MCXE24x test
 * application: csec, she and csecflash.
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

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "target.h"
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/types.h>
#include <wolfssl/wolfcrypt/port/nxp/csec_port.h>
#include <wolfssl/wolfcrypt/aes.h>
#include <wolfssl/wolfcrypt/cmac.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include <wolfssl/wolfcrypt/hash.h>
#ifdef WOLFSSL_SHE
#include <wolfssl/wolfcrypt/wc_she.h>
#endif
#include "s32k1xx_csec_test.h"

#if defined(WOLFSSL_NXP_CSEC_HAVE_AES) && defined(WOLFSSL_NXP_CSEC_HAVE_CMAC)
/* Slot keys loaded by tools/scripts/mcxe247/e247_csec_load_test_keys.cmm:
 * KEY_1 encrypts, KEY_2 MACs, both hold the NIST SP 800-38A/38B key. The
 * she command owns KEY_3, and KEY_4 is expected to stay empty. */
static const byte csec_aes_id[1] = { WC_CSEC_KEY_N(1) };
static const byte csec_mac_id[1] = { WC_CSEC_KEY_N(2) };
static const byte csec_empty_id[1] = { WC_CSEC_KEY_N(4) };

static const byte nist_key[16] = {
    0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
    0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c
};
static const byte nist_iv[16] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f
};
/* SP 800-38A F.1.1 / F.2.1 plaintext, also the SP 800-38B message */
static const byte nist_pt[64] = {
    0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96,
    0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a,
    0xae, 0x2d, 0x8a, 0x57, 0x1e, 0x03, 0xac, 0x9c,
    0x9e, 0xb7, 0x6f, 0xac, 0x45, 0xaf, 0x8e, 0x51,
    0x30, 0xc8, 0x1c, 0x46, 0xa3, 0x5c, 0xe4, 0x11,
    0xe5, 0xfb, 0xc1, 0x19, 0x1a, 0x0a, 0x52, 0xef,
    0xf6, 0x9f, 0x24, 0x45, 0xdf, 0x4f, 0x9b, 0x17,
    0xad, 0x2b, 0x41, 0x7b, 0xe6, 0x6c, 0x37, 0x10
};
static const byte nist_ecb[64] = {
    0x3a, 0xd7, 0x7b, 0xb4, 0x0d, 0x7a, 0x36, 0x60,
    0xa8, 0x9e, 0xca, 0xf3, 0x24, 0x66, 0xef, 0x97,
    0xf5, 0xd3, 0xd5, 0x85, 0x03, 0xb9, 0x69, 0x9d,
    0xe7, 0x85, 0x89, 0x5a, 0x96, 0xfd, 0xba, 0xaf,
    0x43, 0xb1, 0xcd, 0x7f, 0x59, 0x8e, 0xce, 0x23,
    0x88, 0x1b, 0x00, 0xe3, 0xed, 0x03, 0x06, 0x88,
    0x7b, 0x0c, 0x78, 0x5e, 0x27, 0xe8, 0xad, 0x3f,
    0x82, 0x23, 0x20, 0x71, 0x04, 0x72, 0x5d, 0xd4
};
static const byte nist_cbc[64] = {
    0x76, 0x49, 0xab, 0xac, 0x81, 0x19, 0xb2, 0x46,
    0xce, 0xe9, 0x8e, 0x9b, 0x12, 0xe9, 0x19, 0x7d,
    0x50, 0x86, 0xcb, 0x9b, 0x50, 0x72, 0x19, 0xee,
    0x95, 0xdb, 0x11, 0x3a, 0x91, 0x76, 0x78, 0xb2,
    0x73, 0xbe, 0xd6, 0xb8, 0xe3, 0xc1, 0x74, 0x3b,
    0x71, 0x16, 0xe6, 0x9e, 0x22, 0x22, 0x95, 0x16,
    0x3f, 0xf1, 0xca, 0xa1, 0x68, 0x1f, 0xac, 0x09,
    0x12, 0x0e, 0xca, 0x30, 0x75, 0x86, 0xe1, 0xa7
};
/* SP 800-38B D.1 AES-128 examples 1 to 4 */
static const word32 nist_cmac_len[4] = { 0, 16, 40, 64 };
static const byte nist_cmac[4][16] = {
    { 0xbb, 0x1d, 0x69, 0x29, 0xe9, 0x59, 0x37, 0x28,
      0x7f, 0xa3, 0x7d, 0x12, 0x9b, 0x75, 0x67, 0x46 },
    { 0x07, 0x0a, 0x16, 0xb4, 0x6b, 0x4d, 0x41, 0x44,
      0xf7, 0x9b, 0xdd, 0x9d, 0xd0, 0x4a, 0x28, 0x7c },
    { 0xdf, 0xa6, 0x67, 0x47, 0xde, 0x9a, 0xe6, 0x30,
      0x30, 0xca, 0x32, 0x61, 0x14, 0x97, 0xc8, 0x27 },
    { 0x51, 0xf0, 0xbe, 0xbf, 0x7e, 0x3b, 0x9d, 0x92,
      0xfc, 0x49, 0x74, 0x17, 0x79, 0x36, 0x3c, 0xfe }
};

#define CSEC_BUF_SZ 1024
/* One command runs at a time, so the commands share these contexts */
static union {
    struct {
        Aes aes;
        Aes ram;
        Aes sw;
        Cmac cmac;
    } k;    /* csec and she */
    struct {
        Cmac hw;
        Cmac sw;
    } f;    /* csecflash */
} ctx;
static byte csec_buf[CSEC_BUF_SZ];
static byte csec_out[CSEC_BUF_SZ];
static byte csec_ref[CSEC_BUF_SZ];

static int csec_check(const char* name, int ret, int expect)
{
    printf("  %-36s %s", name, (ret == expect) ? "ok" : "FAILED");
    if (ret != expect)
        printf(" (%d, expected %d)", ret, expect);
    printf("\r\n");
    return (ret == expect) ? 0 : 1;
}

static int csec_aes_init(Aes* aes, const byte* id, int devId)
{
    if (id != NULL)
        return wc_AesInit_Id(aes, (unsigned char*)id, 1, NULL, devId);
    return wc_AesInit(aes, NULL, devId);
}

static int csec_cmac_hw(const byte* id, const byte* in, word32 inSz,
    byte* mac)
{
    int ret;
    word32 macSz = WC_AES_BLOCK_SIZE;

    ret = wc_InitCmac_Id(&ctx.k.cmac, NULL, 0, WC_CMAC_AES, NULL,
        (unsigned char*)id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesCmacGenerate_ex(&ctx.k.cmac, mac, &macSz, in, inSz, NULL, 0,
            NULL, WOLFSSL_NXP_CSEC_DEVID);
    wc_CmacFree(&ctx.k.cmac);
    return ret;
}

static int csec_kat(void)
{
    int fails = 0;
    int ret;
    int i;
    char name[40];
    byte mac[WC_AES_BLOCK_SIZE];
    word32 macSz = WC_AES_BLOCK_SIZE;

    printf("CSEc tests (KEY_1 AES, KEY_2 CMAC, plain keys in RAM_KEY)\r\n");

    ret = csec_aes_init(&ctx.k.aes, csec_aes_id, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesEcbEncrypt(&ctx.k.aes, csec_out, nist_pt, sizeof(nist_pt));
    if (ret == 0 && memcmp(csec_out, nist_ecb, sizeof(nist_ecb)) != 0)
        ret = -1;
    fails += csec_check("AES-128-ECB encrypt (SP 800-38A)", ret, 0);
    if (ret == 0)
        ret = wc_AesEcbDecrypt(&ctx.k.aes, csec_out, nist_ecb,
            sizeof(nist_ecb));
    if (ret == 0 && memcmp(csec_out, nist_pt, sizeof(nist_pt)) != 0)
        ret = -1;
    fails += csec_check("AES-128-ECB decrypt (SP 800-38A)", ret, 0);

    /* Two calls check the IV chaining through aes->reg */
    ret = wc_AesSetIV(&ctx.k.aes, nist_iv);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&ctx.k.aes, csec_out, nist_pt, 16);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&ctx.k.aes, csec_out + 16, nist_pt + 16, 48);
    if (ret == 0 && memcmp(csec_out, nist_cbc, sizeof(nist_cbc)) != 0)
        ret = -1;
    fails += csec_check("AES-128-CBC encrypt (SP 800-38A)", ret, 0);
    if (ret == 0)
        ret = wc_AesSetIV(&ctx.k.aes, nist_iv);
    if (ret == 0) {
        memcpy(csec_out, nist_cbc, sizeof(nist_cbc));
        ret = wc_AesCbcDecrypt(&ctx.k.aes, csec_out, csec_out, 48);
    }
    if (ret == 0)
        ret = wc_AesCbcDecrypt(&ctx.k.aes, csec_out + 48, csec_out + 48, 16);
    if (ret == 0 && memcmp(csec_out, nist_pt, sizeof(nist_pt)) != 0)
        ret = -1;
    fails += csec_check("AES-128-CBC decrypt in place", ret, 0);

    /* 64 blocks take ten commands; compare with software */
    for (i = 0; i < CSEC_BUF_SZ; i++)
        csec_buf[i] = (byte)i;
    ret = wc_AesSetIV(&ctx.k.aes, nist_iv);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&ctx.k.aes, csec_out, csec_buf, CSEC_BUF_SZ);
    if (ret == 0)
        ret = csec_aes_init(&ctx.k.sw, NULL, INVALID_DEVID);
    if (ret == 0)
        ret = wc_AesSetKey(&ctx.k.sw, nist_key, sizeof(nist_key), nist_iv,
            AES_ENCRYPTION);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&ctx.k.sw, csec_ref, csec_buf, CSEC_BUF_SZ);
    if (ret == 0 && memcmp(csec_out, csec_ref, CSEC_BUF_SZ) != 0)
        ret = -1;
    wc_AesFree(&ctx.k.sw);
    fails += csec_check("AES-128-CBC 1 KB matches software", ret, 0);
    if (ret == 0)
        ret = wc_AesSetIV(&ctx.k.aes, nist_iv);
    if (ret == 0)
        ret = wc_AesCbcDecrypt(&ctx.k.aes, csec_out, csec_out, CSEC_BUF_SZ);
    if (ret == 0 && memcmp(csec_out, csec_buf, CSEC_BUF_SZ) != 0)
        ret = -1;
    fails += csec_check("AES-128-CBC 1 KB round trip", ret, 0);
    wc_AesFree(&ctx.k.aes);

    for (i = 0; i < 4; i++) {
        ret = csec_cmac_hw(csec_mac_id, nist_pt, nist_cmac_len[i], mac);
        if (ret == 0 && memcmp(mac, nist_cmac[i], sizeof(mac)) != 0)
            ret = -1;
        snprintf(name, sizeof(name), "AES-CMAC %u bytes (SP 800-38B)",
            (unsigned int)nist_cmac_len[i]);
        /* CSEc cannot MAC an empty message */
        fails += csec_check(name, ret, (nist_cmac_len[i] == 0) ?
            BAD_LENGTH_E : 0);
    }
    ret = wc_InitCmac_Id(&ctx.k.cmac, NULL, 0, WC_CMAC_AES, NULL,
        (unsigned char*)csec_mac_id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesCmacVerify_ex(&ctx.k.cmac, nist_cmac[3], 16, nist_pt, 64,
            NULL, 0, NULL, WOLFSSL_NXP_CSEC_DEVID);
    wc_CmacFree(&ctx.k.cmac);
    fails += csec_check("AES-CMAC verify", ret, 0);
    ret = wc_InitCmac_Id(&ctx.k.cmac, NULL, 0, WC_CMAC_AES, NULL,
        (unsigned char*)csec_mac_id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesCmacVerify_ex(&ctx.k.cmac, nist_cmac[2], 16, nist_pt, 64,
            NULL, 0, NULL, WOLFSSL_NXP_CSEC_DEVID);
    wc_CmacFree(&ctx.k.cmac);
    fails += csec_check("AES-CMAC verify rejects a wrong MAC", ret,
        MAC_CMP_FAILED_E);

    /* A plain 128-bit key runs in RAM_KEY */
    ret = csec_aes_init(&ctx.k.ram, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesSetKey(&ctx.k.ram, nist_key, sizeof(nist_key), nist_iv,
            AES_ENCRYPTION);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&ctx.k.ram, csec_out, nist_pt, sizeof(nist_pt));
    if (ret == 0 && memcmp(csec_out, nist_cbc, sizeof(nist_cbc)) != 0)
        ret = -1;
    wc_AesFree(&ctx.k.ram);
    fails += csec_check("AES-128-CBC plain key (RAM_KEY)", ret, 0);
    ret = wc_AesCmacGenerate_ex(&ctx.k.cmac, mac, &macSz, nist_pt, 40,
        nist_key, sizeof(nist_key), NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0 && memcmp(mac, nist_cmac[2], sizeof(mac)) != 0)
        ret = -1;
    fails += csec_check("AES-CMAC plain key (RAM_KEY)", ret, 0);
    /* Slot keys still work after RAM_KEY was loaded */
    ret = csec_cmac_hw(csec_mac_id, nist_pt, 64, mac);
    if (ret == 0 && memcmp(mac, nist_cmac[3], sizeof(mac)) != 0)
        ret = -1;
    fails += csec_check("AES-CMAC slot key after RAM_KEY use", ret, 0);

    /* KEY_USAGE: a slot does either encryption or MAC */
    ret = csec_cmac_hw(csec_aes_id, nist_pt, 16, mac);
    fails += csec_check("CMAC with the AES key is refused", ret,
        BAD_FUNC_ARG);
    ret = csec_aes_init(&ctx.k.aes, csec_mac_id, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesEcbEncrypt(&ctx.k.aes, csec_out, nist_pt, 16);
    wc_AesFree(&ctx.k.aes);
    fails += csec_check("ECB with the CMAC key is refused", ret,
        BAD_FUNC_ARG);
    ret = csec_aes_init(&ctx.k.aes, csec_empty_id, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesEcbEncrypt(&ctx.k.aes, csec_out, nist_pt, 16);
    wc_AesFree(&ctx.k.aes);
    fails += csec_check("Empty slot KEY_4 reports MISSING_KEY", ret,
        MISSING_KEY);

    return fails;
}

#define CSEC_SW   0   /* software, no device */
#define CSEC_SLOT 1   /* CSEc with a key in a slot */
#define CSEC_RAM  2   /* CSEc with a plain key loaded into RAM_KEY */

/* Runs CBC encrypt or CMAC for about 500 ms and prints the rate */
static int csec_time(int mac, word32 sz, int mode)
{
    static const char* modeName[3] = { "SW  ", "slot", "RAM " };
    uint32_t start;
    uint32_t elapsed;
    uint32_t count = 0;
    uint32_t kibps;
    int ret = 0;
    word32 macSz;

    start = s32k1xx_time_ms();
    do {
        if (mac) {
            macSz = WC_AES_BLOCK_SIZE;
            if (mode == CSEC_SLOT) {
                /* The Cmac stays set up from cmd_csec, as the slot holds
                 * the key */
                ret = wc_AesCmacGenerate_ex(&ctx.k.cmac, csec_out, &macSz,
                    csec_buf, sz, NULL, 0, NULL, WOLFSSL_NXP_CSEC_DEVID);
            }
            else {
                ret = wc_AesCmacGenerate_ex(&ctx.k.cmac, csec_out, &macSz,
                    csec_buf, sz, nist_key, sizeof(nist_key), NULL,
                    (mode == CSEC_RAM) ? WOLFSSL_NXP_CSEC_DEVID :
                    INVALID_DEVID);
            }
        }
        else {
            ret = wc_AesCbcEncrypt((mode == CSEC_SLOT) ? &ctx.k.aes :
                ((mode == CSEC_RAM) ? &ctx.k.ram : &ctx.k.sw), csec_out,
                csec_buf, sz);
        }
        count++;
        elapsed = s32k1xx_time_ms() - start;
    } while (ret == 0 && elapsed < 500);

    if (ret != 0) {
        printf("  %-8s %s %4u B  FAILED %d\r\n", mac ? "CMAC" : "CBC-enc",
            modeName[mode], (unsigned int)sz, ret);
        return ret;
    }
    kibps = (uint32_t)(((uint64_t)count * sz * 1000U) / (elapsed * 1024U));
    printf("  %-8s %s %4u B  %6u KiB/s  %6u us/op\r\n",
        mac ? "CMAC" : "CBC-enc", modeName[mode], (unsigned int)sz,
        (unsigned int)kibps, (unsigned int)((elapsed * 1000U) / count));
    return 0;
}

int cmd_csec(const char *args)
{
    static const word32 sizes[3] = { 16, 64, 1024 };
    int fails;
    int i;
    int ret;

    (void)args;
    if (wolfcrypt_check_ready() != 0)
        return -1;
    fails = csec_kat();
    printf("CSEc tests: %s (%d failed)\r\n",
        (fails == 0) ? "passed" : "FAILED", fails);
    if (fails != 0)
        return -1;

    printf("AES-128-CBC: CSEc slot key, CSEc plain key in RAM_KEY, "
        "software\r\n");
    ret = csec_aes_init(&ctx.k.aes, csec_aes_id, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesSetIV(&ctx.k.aes, nist_iv);
    if (ret == 0)
        ret = csec_aes_init(&ctx.k.ram, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesSetKey(&ctx.k.ram, nist_key, sizeof(nist_key), nist_iv,
            AES_ENCRYPTION);
    if (ret == 0)
        ret = csec_aes_init(&ctx.k.sw, NULL, INVALID_DEVID);
    if (ret == 0)
        ret = wc_AesSetKey(&ctx.k.sw, nist_key, sizeof(nist_key), nist_iv,
            AES_ENCRYPTION);
    for (i = 0; ret == 0 && i < 3; i++) {
        ret = csec_time(0, sizes[i], CSEC_SLOT);
        if (ret == 0)
            ret = csec_time(0, sizes[i], CSEC_RAM);
        if (ret == 0)
            ret = csec_time(0, sizes[i], CSEC_SW);
    }
    printf("AES-CMAC: slot key (Cmac set up once), one-shot with a plain "
        "key on CSEc and in software\r\n");
    for (i = 0; ret == 0 && i < 3; i++) {
        ret = wc_InitCmac_Id(&ctx.k.cmac, NULL, 0, WC_CMAC_AES, NULL,
            (unsigned char*)csec_mac_id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
        if (ret == 0)
            ret = csec_time(1, sizes[i], CSEC_SLOT);
        wc_CmacFree(&ctx.k.cmac);
        if (ret == 0)
            ret = csec_time(1, sizes[i], CSEC_RAM);
        if (ret == 0)
            ret = csec_time(1, sizes[i], CSEC_SW);
    }
    if (ret != 0)
        printf("CSEc timing: FAILED (%d)\r\n", ret);
    wc_AesFree(&ctx.k.aes);
    wc_AesFree(&ctx.k.ram);
    wc_AesFree(&ctx.k.sw);
    return ret;
}
#ifdef WOLFSSL_SHE
/* KEY_3 holds key c = 10 11 .. 1b | c (32-bit big endian) with SHE counter
 * c, so each run finds the current key and updates it to c + 1. */
#define SHE_KEY3_MAX_COUNTER 4096
static const byte csec_key3_id[1] = { WC_CSEC_KEY_N(3) };
static const byte csec_ram_id[1] = { WC_CSEC_KEY_RAM };
static wc_SHE csec_she_ctx;

static void she_key3(word32 c, byte* key)
{
    int i;

    for (i = 0; i < 12; i++)
        key[i] = (byte)(0x10 + i);
    key[12] = (byte)(c >> 24);
    key[13] = (byte)(c >> 16);
    key[14] = (byte)(c >> 8);
    key[15] = (byte)c;
}

/* One ECB block with a plain key in software, or with a CSEc slot */
static int she_ecb(const byte* key, const byte* id, const byte* in, byte* out)
{
    int ret;

    if (id != NULL) {
        ret = csec_aes_init(&ctx.k.aes, id, WOLFSSL_NXP_CSEC_DEVID);
        if (ret == 0)
            ret = wc_AesEcbEncrypt(&ctx.k.aes, out, in, WC_AES_BLOCK_SIZE);
        wc_AesFree(&ctx.k.aes);
    }
    else {
        ret = csec_aes_init(&ctx.k.sw, NULL, INVALID_DEVID);
        if (ret == 0)
            ret = wc_AesSetKey(&ctx.k.sw, key, WC_AES_BLOCK_SIZE, NULL,
                AES_ENCRYPTION);
        if (ret == 0)
            ret = wc_AesEcbEncrypt(&ctx.k.sw, out, in, WC_AES_BLOCK_SIZE);
        wc_AesFree(&ctx.k.sw);
    }
    return ret;
}

static void she_print_hex(const char* name, const byte* buf, word32 sz)
{
    word32 i;

    printf("  %-6s", name);
    for (i = 0; i < sz; i++)
        printf("%02x", buf[i]);
    printf("\r\n");
}

int cmd_she(const char *args)
{
    int fails = 0;
    int ret;
    int update;
    word32 c;
    byte sreg = 0;
    byte uid[WC_SHE_UID_SZ];
    byte uid2[WC_SHE_UID_SZ];
    byte zeroUid[WC_SHE_UID_SZ];
    byte mac[WC_AES_BLOCK_SIZE];
    byte m1[WC_SHE_M1_SZ];
    byte m2[WC_SHE_M2_SZ];
    byte m3[WC_SHE_M3_SZ];
    byte m4[WC_SHE_M4_SZ];
    byte m5[WC_SHE_M5_SZ];
    byte e4[WC_SHE_M4_SZ];
    byte e5[WC_SHE_M5_SZ];
    byte authKey[WC_AES_BLOCK_SIZE];
    byte newKey[WC_AES_BLOCK_SIZE];
    byte probe[WC_AES_BLOCK_SIZE];
    byte ref[WC_AES_BLOCK_SIZE];

    update = (args != NULL && strcmp(args, "update") == 0);
    if (wolfcrypt_check_ready() != 0)
        return -1;
    printf("CSEc SHE key management tests\r\n");

    /* UID through CMD_GET_ID and through wc_SHE_GetUID */
    ret = wc_Csec_GetId(NULL, uid, sizeof(uid), &sreg, mac);
    if (ret == 0) {
        she_print_hex("UID", uid, sizeof(uid));
        printf("  SREG  0x%02x\r\n", (unsigned int)sreg);
        she_print_hex("MAC", mac, sizeof(mac));
    }
    fails += csec_check("GET_ID", ret, 0);
    if (ret != 0) {
        /* M4 and M5 need the UID: do not spend a KEY_3 counter */
        printf("CSEc SHE tests: FAILED (no UID)\r\n");
        return -1;
    }
    ret = wc_SHE_Init(&csec_she_ctx, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_SHE_GetUID(&csec_she_ctx, uid2, sizeof(uid2), NULL);
    wc_SHE_Free(&csec_she_ctx);
    if (ret == 0 && memcmp(uid, uid2, sizeof(uid)) != 0)
        ret = -1;
    fails += csec_check("wc_SHE_GetUID matches GET_ID", ret, 0);

    /* RAM_KEY: load plain, export M1 to M5, load them back protected */
    ret = wc_Csec_LoadPlainKey(nist_key, sizeof(nist_key));
    if (ret == 0)
        ret = wc_SHE_Init(&csec_she_ctx, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_SHE_ExportKey(&csec_she_ctx, m1, sizeof(m1), m2, sizeof(m2),
            m3, sizeof(m3), m4, sizeof(m4), m5, sizeof(m5), NULL);
    wc_SHE_Free(&csec_she_ctx);
    /* M1 = UID | ID RAM_KEY | ID SECRET_KEY */
    if (ret == 0 && (memcmp(m1, uid, sizeof(uid)) != 0 ||
        m1[WC_SHE_M1_KID_OFFSET] != 0xF0))
        ret = -1;
    fails += csec_check("wc_SHE_ExportKey RAM_KEY", ret, 0);
    if (ret == 0)
        ret = wc_SHE_LoadKey_Verify(NULL, WOLFSSL_NXP_CSEC_DEVID,
            m1, sizeof(m1), m2, sizeof(m2), m3, sizeof(m3),
            e4, sizeof(e4), e5, sizeof(e5), m4, sizeof(m4), m5, sizeof(m5));
    fails += csec_check("wc_SHE_LoadKey_Verify RAM_KEY", ret, 0);
    if (ret == 0)
        ret = she_ecb(NULL, csec_ram_id, nist_pt, probe);
    if (ret == 0 && memcmp(probe, nist_ecb, sizeof(probe)) != 0)
        ret = -1;
    fails += csec_check("RAM_KEY by ID after the load", ret, 0);
    ret = wc_SHE_Init(&csec_she_ctx, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_SHE_ExportKey(&csec_she_ctx, m1, sizeof(m1), NULL, 0, NULL,
            0, NULL, 0, NULL, 0, NULL);
    wc_SHE_Free(&csec_she_ctx);
    fails += csec_check("Protected RAM_KEY cannot be exported",
        (ret != 0) ? 0 : -1, 0);

    /* KEY_3: find its counter, then update it to the next key */
    ret = she_ecb(NULL, csec_key3_id, nist_pt, probe);
    c = 0;
    if (ret == MISSING_KEY) {
        printf("  KEY_3 is empty: first load, blank value authorizes\r\n");
        memset(authKey, 0xFF, sizeof(authKey));
        ret = 0;
    }
    else if (ret == 0) {
        for (c = 1; c <= SHE_KEY3_MAX_COUNTER; c++) {
            she_key3(c, authKey);
            ret = she_ecb(authKey, NULL, nist_pt, ref);
            if (ret != 0 || memcmp(probe, ref, sizeof(ref)) == 0)
                break;
        }
        if (ret == 0 && c > SHE_KEY3_MAX_COUNTER) {
            printf("  KEY_3 holds an unknown key: update skipped\r\n");
            ret = -1;
        }
        else if (ret == 0 && c == SHE_KEY3_MAX_COUNTER) {
            /* A higher counter would be past the search above */
            printf("  KEY_3 is at the last counter %u: update skipped\r\n",
                (unsigned int)c);
            ret = -1;
        }
        else if (ret == 0) {
            printf("  KEY_3 holds counter %u\r\n", (unsigned int)c);
        }
    }
    fails += csec_check("Find the KEY_3 counter", ret, 0);
    if (ret == 0 && !update) {
        printf("  KEY_3 update skipped: 'she update' writes it and spends "
            "a counter\r\n");
    }
    if (ret == 0 && update) {
        she_key3(c + 1, newKey);
        memset(zeroUid, 0, sizeof(zeroUid));
        /* Software makes M1 to M3 (UID 0: KEY_3 is not wildcard protected)
         * and the M4 and M5 the part should return for its own UID */
        ret = wc_SHE_Init(&csec_she_ctx, NULL, INVALID_DEVID);
        if (ret == 0)
            ret = wc_SHE_GenerateM1M2M3(&csec_she_ctx, zeroUid,
                sizeof(zeroUid), csec_key3_id[0], authKey, sizeof(authKey),
                csec_key3_id[0], newKey, sizeof(newKey), c + 1, 0,
                m1, sizeof(m1), m2, sizeof(m2), m3, sizeof(m3));
        if (ret == 0)
            ret = wc_SHE_GenerateM4M5(&csec_she_ctx, uid, sizeof(uid),
                csec_key3_id[0], csec_key3_id[0], newKey, sizeof(newKey),
                c + 1, e4, sizeof(e4), e5, sizeof(e5));
        wc_SHE_Free(&csec_she_ctx);
        if (ret == 0)
            ret = wc_SHE_LoadKey_Verify(NULL, WOLFSSL_NXP_CSEC_DEVID,
                m1, sizeof(m1), m2, sizeof(m2), m3, sizeof(m3),
                m4, sizeof(m4), m5, sizeof(m5), e4, sizeof(e4), e5,
                sizeof(e5));
        printf("  KEY_3 update to counter %u\r\n", (unsigned int)(c + 1));
        fails += csec_check("wc_SHE_LoadKey_Verify KEY_3 (M4/M5)", ret, 0);
    }
    if (ret == 0 && update) {
        ret = she_ecb(NULL, csec_key3_id, nist_pt, probe);
        if (ret == 0)
            ret = she_ecb(newKey, NULL, nist_pt, ref);
        if (ret == 0 && memcmp(probe, ref, sizeof(ref)) != 0)
            ret = -1;
        fails += csec_check("KEY_3 encrypts with the new key", ret, 0);
    }
    if (ret == 0 && update) {
        /* The replay is authorized by the old value KEY_3 no longer holds */
        ret = wc_SHE_LoadKey(NULL, WOLFSSL_NXP_CSEC_DEVID, m1, sizeof(m1),
            m2, sizeof(m2), m3, sizeof(m3), m4, sizeof(m4), m5, sizeof(m5));
        fails += csec_check("Replayed KEY_3 update is refused", ret,
            WC_HW_E);
        /* Authorized by the current value, but the counter does not
         * increase: only the counter can refuse it. It rewrites the same
         * key and counter, so KEY_3 is unchanged even if it were taken. */
        ret = wc_SHE_Init(&csec_she_ctx, NULL, INVALID_DEVID);
        if (ret == 0)
            ret = wc_SHE_GenerateM1M2M3(&csec_she_ctx, zeroUid,
                sizeof(zeroUid), csec_key3_id[0], newKey, sizeof(newKey),
                csec_key3_id[0], newKey, sizeof(newKey), c + 1, 0,
                m1, sizeof(m1), m2, sizeof(m2), m3, sizeof(m3));
        wc_SHE_Free(&csec_she_ctx);
        if (ret == 0)
            ret = wc_SHE_LoadKey(NULL, WOLFSSL_NXP_CSEC_DEVID, m1,
                sizeof(m1), m2, sizeof(m2), m3, sizeof(m3), m4, sizeof(m4),
                m5, sizeof(m5));
        fails += csec_check("Same KEY_3 counter is refused",
            ret, WC_HW_E);
    }

    printf("CSEc SHE tests: %s (%d failed)\r\n",
        (fails == 0) ? "passed" : "FAILED", fails);
    return (fails == 0) ? 0 : -1;
}
#endif /* WOLFSSL_SHE */

/* Program flash read partition 1 on parts with 1 MB or more; it holds the
 * end of the boot partition and is only read here */
#define FLASH_P1_ADDR   0x80000U
#define FLASH_P1_SZ     0x80000U
/* The app itself, in partition 0 with the code */
#define FLASH_P0_ADDR   (WOLFBOOT_PARTITION_BOOT_ADDRESS + IMAGE_HEADER_SIZE)

/* Program flash size from SIM_SDID (SUBSERIES 4: S32K14x, MCXE24x), or 0 */
static word32 pflash_size(void)
{
    uint32_t sdid = *(volatile uint32_t*)WOLFSSL_NXP_CSEC_SIM_SDID;

    if (((sdid >> 24) & 0xFU) != 4U)
        return 0;
    switch ((sdid >> 20) & 0xFU) {
        case 2:
        case 3:
            return 0x40000U;    /* S32K142, S32K142W */
        case 4:
        case 5:
            return 0x80000U;    /* S32K144, S32K144W, MCXE245 */
        case 6:
            return 0x100000U;   /* S32K146, MCXE246 */
        case 8:
            return 0x180000U;   /* S32K148, MCXE247 */
        default:
            return 0;
    }
}

/* SysTick misses ticks while the port masks interrupts, so time with the
 * DWT cycle counter */
#define DEMCR       (*(volatile uint32_t*)0xE000EDFCU)
#define DWT_CTRL    (*(volatile uint32_t*)0xE0001000U)
#define DWT_CYCCNT  (*(volatile uint32_t*)0xE0001004U)

static void cycles_start(void)
{
    DEMCR |= (1U << 24);    /* TRCENA */
    DWT_CYCCNT = 0;
    DWT_CTRL |= 1U;         /* CYCCNTENA */
}

/* Software CMAC with the KEY_2 value of flash as the engine reads it: each
 * 32-bit word most significant byte first */
static int flash_mac_sw(word32 addr, word32 sz, byte* mac)
{
    static byte buf[256];
    const byte* f = (const byte*)(uintptr_t)addr;
    word32 macSz = WC_AES_BLOCK_SIZE;
    word32 off;
    word32 n;
    word32 j;
    int ret;

    ret = wc_InitCmac(&ctx.f.sw, nist_key, sizeof(nist_key), WC_CMAC_AES,
        NULL);
    for (off = 0; ret == 0 && off < sz; off += n) {
        n = (sz - off < sizeof(buf)) ? sz - off : sizeof(buf);
        for (j = 0; j < n; j++)
            buf[j] = f[off + (j & ~3U) + 3U - (j & 3U)];
        ret = wc_CmacUpdate(&ctx.f.sw, buf, n);
    }
    if (ret == 0)
        ret = wc_CmacFinal(&ctx.f.sw, mac, &macSz);
    else
        (void)wc_CmacFree(&ctx.f.sw);
    return ret;
}

/* CSEc pointer-method CMAC with KEY_2 against software over flash */
static int flash_mac_check(const char* name, word32 addr, word32 sz,
    word32 macSz)
{
    int ret;
    byte mac[WC_AES_BLOCK_SIZE];
    byte ref[WC_AES_BLOCK_SIZE];

    ret = flash_mac_sw(addr, sz, ref);
    if (ret == 0)
        ret = wc_Csec_CmacFlash(csec_mac_id[0], addr, sz, mac, macSz);
    if (ret == 0 && memcmp(mac, ref, macSz) != 0)
        ret = -1;
    return csec_check(name, ret, 0);
}

#define FLASH_MAC_PTR   0   /* CSEc reads flash itself (pointer method) */
#define FLASH_MAC_COPY  1   /* CSEc with the data copied through CSE_PRAM */
#define FLASH_MAC_SW    2   /* software CMAC */
#define FLASH_SHA256    3   /* software SHA-256, what images use today */

/* Bounds the timing loop if the cycle counter does not run */
#define FLASH_MAC_MAX_COUNT 100000U

/* Runs one way of authenticating sz bytes of flash at addr for about
 * 500 ms */
static int flash_mac_time(word32 addr, word32 sz, int mode)
{
    static const char* modeName[4] = {
        "CMAC CSEc pointer", "CMAC CSEc copy", "CMAC software",
        "SHA-256 software"
    };
    const byte* in = (const byte*)(uintptr_t)addr;
    uint64_t cycles = 0;
    uint64_t us;
    uint32_t start;
    uint32_t count = 0;
    uint32_t kibps;
    int ret = 0;
    word32 macSz;
    byte mac[WC_SHA256_DIGEST_SIZE];

    do {
        start = DWT_CYCCNT;
        macSz = WC_AES_BLOCK_SIZE;
        if (mode == FLASH_MAC_PTR) {
            ret = wc_Csec_CmacFlash(csec_mac_id[0], addr, sz, mac,
                WC_AES_BLOCK_SIZE);
        }
        else if (mode == FLASH_MAC_COPY) {
            /* The Cmac stays set up with KEY_2 from cmd_csecflash */
            ret = wc_AesCmacGenerate_ex(&ctx.f.hw, mac, &macSz, in, sz,
                NULL, 0, NULL, WOLFSSL_NXP_CSEC_DEVID);
        }
        else if (mode == FLASH_MAC_SW) {
            ret = wc_AesCmacGenerate_ex(&ctx.f.sw, mac, &macSz, in, sz,
                nist_key, sizeof(nist_key), NULL, INVALID_DEVID);
        }
        else {
            ret = wc_Sha256Hash(in, sz, mac);
        }
        cycles += (uint32_t)(DWT_CYCCNT - start);
        count++;
    } while (ret == 0 && cycles < (uint64_t)s32k1xx_core_hz() / 2U &&
             count < FLASH_MAC_MAX_COUNT);

    if (ret != 0) {
        printf("  %-18s %6u B  FAILED %d\r\n", modeName[mode],
            (unsigned int)sz, ret);
        return ret;
    }
    if (cycles == 0) {
        printf("  %-18s %6u B  FAILED: cycle counter not running\r\n",
            modeName[mode], (unsigned int)sz);
        return -1;
    }
    us = (cycles * 1000000U) / s32k1xx_core_hz();
    if (us == 0)
        us = 1;
    kibps = (uint32_t)(((uint64_t)count * sz * 1000000U) / (us * 1024U));
    printf("  %-18s %6u B  %6u KiB/s  %7u us/op\r\n", modeName[mode],
        (unsigned int)sz, (unsigned int)kibps, (unsigned int)(us / count));
    return 0;
}

int cmd_csecflash(const char *args)
{
    word32 sizes[3] = { 1024, 0x10000, 0 };
    word32 pflash;
    word32 base;
    int fails = 0;
    int ret;
    int i;
    int m;
    byte mac[WC_AES_BLOCK_SIZE];

    (void)args;
    if (wolfcrypt_check_ready() != 0)
        return -1;
    pflash = pflash_size();
    if (pflash == 0) {
        printf("Unknown part (SIM_SDID), no program flash size\r\n");
        return -1;
    }
    printf("CSEc CMAC over program flash (pointer method, KEY_2), %u KB\r\n",
        (unsigned int)(pflash / 1024U));
    fails += flash_mac_check("64 KB of this app, partition 0", FLASH_P0_ADDR,
        0x10000, sizeof(mac));
    fails += flash_mac_check("48 bytes of this app, 8-byte MAC",
        FLASH_P0_ADDR, 48, 8);
    fails += flash_mac_check("Last 16 bytes of program flash", pflash - 16U,
        16, sizeof(mac));
    if (pflash > FLASH_P1_ADDR) {
        fails += flash_mac_check("All 512 KB of partition 1", FLASH_P1_ADDR,
            FLASH_P1_SZ, sizeof(mac));
        ret = wc_Csec_CmacFlash(csec_mac_id[0], FLASH_P1_ADDR - 16, 32, mac,
            sizeof(mac));
        fails += csec_check("Range across partitions is refused", ret,
            BAD_FUNC_ARG);
    }
    ret = wc_Csec_CmacFlash(csec_mac_id[0], pflash, 16, mac, sizeof(mac));
    fails += csec_check("Range past program flash is refused", ret,
        BAD_FUNC_ARG);
    ret = wc_Csec_CmacFlash(csec_mac_id[0], FLASH_P0_ADDR, 18, mac,
        sizeof(mac));
    fails += csec_check("Size not whole words is refused", ret, BAD_FUNC_ARG);
    ret = wc_Csec_CmacFlash(csec_mac_id[0], FLASH_P0_ADDR + 8, 16, mac,
        sizeof(mac));
    fails += csec_check("Unaligned start is refused", ret, BAD_FUNC_ARG);
    ret = wc_Csec_CmacFlash(csec_aes_id[0], FLASH_P0_ADDR, 16, mac,
        sizeof(mac));
    fails += csec_check("The AES key (KEY_1) is refused", ret,
        BAD_FUNC_ARG);
    ret = wc_Csec_CmacFlash(csec_empty_id[0], FLASH_P0_ADDR, 16, mac,
        sizeof(mac));
    fails += csec_check("Empty slot KEY_4 reports MISSING_KEY", ret,
        MISSING_KEY);
    printf("CSEc flash MAC tests: %s (%d failed)\r\n",
        (fails == 0) ? "passed" : "FAILED", fails);
    if (fails != 0)
        return -1;

    /* The upper half of flash, or partition 1 on parts with 1 MB or more:
     * one read partition at a nonzero address */
    base = (pflash / 2U < FLASH_P1_ADDR) ? pflash / 2U : FLASH_P1_ADDR;
    sizes[2] = base;
    printf("Authenticating program flash at 0x%x\r\n", (unsigned int)base);
    cycles_start();
    ret = wc_InitCmac_Id(&ctx.f.hw, NULL, 0, WC_CMAC_AES, NULL,
        (unsigned char*)csec_mac_id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
    for (i = 0; ret == 0 && i < 3; i++) {
        for (m = FLASH_MAC_PTR; ret == 0 && m <= FLASH_SHA256; m++)
            ret = flash_mac_time(base, sizes[i], m);
    }
    if (ret != 0)
        printf("CSEc flash timing: FAILED (%d)\r\n", ret);
    wc_CmacFree(&ctx.f.hw);
    return ret;
}
#endif /* WOLFSSL_NXP_CSEC_HAVE_AES && WOLFSSL_NXP_CSEC_HAVE_CMAC */
