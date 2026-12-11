/* ts50x_sign.c
 *
 * wolfCrypt key generation and signing for Microchip TS50x platform root of
 * trust images. Reads the signing log the TS50x image generator writes
 * (sign_binaries_info.txt) and fills in ECDSA P-384, ML-DSA-87 and LMS
 * signatures, or signs digests for the TS50x tools' hsm_sign hook.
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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/stat.h>

#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/types.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include <wolfssl/wolfcrypt/asn_public.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/wolfcrypt/sha512.h>
#include <wolfssl/wolfcrypt/ecc.h>
#include <wolfssl/wolfcrypt/wc_mldsa.h>
#include <wolfssl/wolfcrypt/wc_lms.h>

#define TS_DIGEST_SZ        WC_SHA384_DIGEST_SIZE
#define TS_ECC_COORD_SZ     48
#define TS_ECC_PUB_SZ       (2 * TS_ECC_COORD_SZ)
#define TS_ECC_SIG_SZ       (2 * TS_ECC_COORD_SZ)
#define TS_MLDSA_LEVEL      5
#define TS_MLDSA_PUB_SZ     2592
#define TS_MLDSA_SIG_SZ     4627
#define TS_MLDSA_PRIV_SZ    4896
#define TS_MLDSA_SEED_SZ    32
#define TS_LMS_M24_PUB_SZ   48
#define TS_LMS_M24_SIG_SZ   1740
#define TS_LMS_M32_PUB_SZ   56
#define TS_LMS_M32_SIG_SZ   2828
/* wolfCrypt's LMS is HSS: a 4-byte level count leads the public key and a
 * 4-byte signed-public-key count leads the signature. The TS50x uses
 * single-tree LMS, so one level, and those words are stripped. */
#define TS_HSS_HDR_SZ       4
#define TS_MAX_SIG_SZ       TS_MLDSA_SIG_SZ
#define TS_MAX_PUB_SZ       TS_MLDSA_PUB_SZ
#define TS_MAX_CTX_SZ       255
#define TS_MAX_KEYS         64
#define TS_MAX_PATH         1024
#define TS_LMS_PARM_SZ      4
#define TS_MAX_LINE         4096
#define TS_DER_SZ           (8 * 1024)
#define TS_PEM_SZ           (12 * 1024)

/* Key groups match the TS50x tools' key input file */
#define TS_INTERNAL_IMAGE   "spi_image_internal.bin"

enum ts_alg {
    TS_ALG_NONE = 0,
    TS_ALG_ECDSA,
    TS_ALG_MLDSA,
    TS_ALG_LMS
};

typedef struct ts_key {
    ecc_key       ecc;
    wc_MlDsaKey   mldsa;
    LmsKey        lms;
    char          path[TS_MAX_PATH];
    char          group[32];
    byte          pub[TS_MAX_PUB_SZ];
    word32        pubSz;
    int           index;
    word32        lmsHdrSz;
    enum ts_alg   alg;
    int           loaded;
    int           lockFd;
    int           locked;
} ts_key;

typedef struct ts_block {
    char   image[TS_MAX_PATH];
    char   alg[16];
    char   ctx[TS_MAX_CTX_SZ + 1];
    char   digestHex[2 * TS_DIGEST_SZ + 1];
    long   pubAddr;
    long   sigAddr;
    int    keyIndex;
    int    hasPubAddr;
} ts_block;

static WC_RNG rng;

static void usage(void)
{
    printf(
"Usage: ts50x_sign <command> [options]\n"
"\n"
"  keygen --alg ecdsa|mldsa|lms [--lms m24|m32] --out <prefix>\n"
"      Writes <prefix>_priv.pem (<prefix>_priv.lms for LMS),\n"
"      <prefix>_pub.pem (ECDSA, ML-DSA), <prefix>_pub.bin (raw) and\n"
"      <prefix>_pub_sha384.bin (the TS50x key hash).\n"
"\n"
"  sign --log <sign_binaries_info.txt> [--dir <image dir>]\n"
"       --key <group>:<index>=<private key> ...\n"
"      Signs each block in the log and writes the signature into its\n"
"      image. Groups: ap_keys, ap_pqc_keys, ec_keys, ecfw_pqc_keys.\n"
"\n"
"  verify --log <sign_binaries_info.txt> [--dir <image dir>]\n"
"      Verifies each signature against the public key in the image.\n"
"\n"
"  sign-digest --key <private key> [--ctx <string>] <hex digest> ...\n"
"      Prints one hex signature per digest (hsm_sign backend).\n"
"\n"
"  keyhash <public key>\n"
"      Prints the SHA-384 key hash of a PEM or raw public key.\n");
}

static void print_err(const char* what, int ret)
{
    fprintf(stderr, "error: %s: %d (%s)\n", what, ret,
        wc_GetErrorString(ret));
}

static int read_file(const char* path, byte** out, word32* outSz)
{
    FILE* f;
    long sz;
    byte* buf = NULL;
    int ret = 0;

    *out = NULL;
    *outSz = 0;
    f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "error: cannot open %s\n", path);
        return -1;
    }
    setvbuf(f, NULL, _IONBF, 0);
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 0 ||
            fseek(f, 0, SEEK_SET) != 0) {
        ret = -1;
    }
    if (ret == 0) {
        buf = (byte*)malloc((size_t)sz + 1);
        if (buf == NULL) {
            ret = -1;
        }
    }
    if (ret == 0 && sz > 0 && fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        ret = -1;
    }
    fclose(f);
    if (ret != 0) {
        fprintf(stderr, "error: cannot read %s\n", path);
        if (buf != NULL) {
            wc_ForceZero(buf, (word32)sz + 1);
            free(buf);
        }
        return ret;
    }
    buf[sz] = 0;
    *out = buf;
    *outSz = (word32)sz;
    return 0;
}

/* Private keys are created with mode 0600 */
static FILE* create_file(const char* path, mode_t mode)
{
    FILE* f = NULL;
    int fd;

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd >= 0 && fchmod(fd, mode) == 0) {
        f = fdopen(fd, "wb");
    }
    if (f == NULL) {
        if (fd >= 0) {
            close(fd);
        }
        fprintf(stderr, "error: cannot create %s\n", path);
        return NULL;
    }
    setvbuf(f, NULL, _IONBF, 0);
    return f;
}

static int write_file(const char* path, const byte* buf, word32 sz,
    mode_t mode)
{
    FILE* f;
    int ret = 0;

    f = create_file(path, mode);
    if (f == NULL) {
        return -1;
    }
    if (fwrite(buf, 1, sz, f) != sz) {
        ret = -1;
    }
    if (fclose(f) != 0) {
        ret = -1;
    }
    if (ret != 0) {
        fprintf(stderr, "error: cannot write %s\n", path);
    }
    return ret;
}

static int make_path(char* out, size_t outSz, const char* prefix,
    const char* suffix)
{
    int n = snprintf(out, outSz, "%s%s", prefix, suffix);

    if (n < 0 || (size_t)n >= outSz) {
        fprintf(stderr, "error: path too long: %s%s\n", prefix, suffix);
        return -1;
    }
    return 0;
}

/* Write and flush to stable storage */
static int write_file_synced(const char* path, const byte* buf, word32 sz)
{
    FILE* f;
    int ret = 0;

    f = create_file(path, 0600);
    if (f == NULL) {
        return -1;
    }
    if (fwrite(buf, 1, sz, f) != sz || fflush(f) != 0 ||
            fsync(fileno(f)) != 0) {
        ret = -1;
    }
    if (fclose(f) != 0) {
        ret = -1;
    }
    if (ret != 0) {
        fprintf(stderr, "error: cannot write %s\n", path);
        (void)unlink(path);
    }
    return ret;
}

static int sync_parent_dir(const char* path)
{
    char dir[TS_MAX_PATH];
    char* slash;
    int fd;
    int ret = 0;

    if (make_path(dir, sizeof(dir), path, "") != 0) {
        return -1;
    }
    slash = strrchr(dir, '/');
    if (slash == NULL) {
        strcpy(dir, ".");
    }
    else if (slash == dir) {
        dir[1] = '\0';
    }
    else {
        *slash = '\0';
    }
    fd = open(dir, O_RDONLY);
    if (fd < 0 || fsync(fd) != 0) {
        ret = -1;
    }
    if (fd >= 0) {
        close(fd);
    }
    return ret;
}

/* Replace a file so a crash leaves either the old or the new contents */
static int write_file_atomic(const char* path, const byte* buf, word32 sz)
{
    char tmp[TS_MAX_PATH];
    int ret;

    ret = make_path(tmp, sizeof(tmp), path, ".tmp");
    if (ret == 0)
        ret = write_file_synced(tmp, buf, sz);
    if (ret == 0 && rename(tmp, path) != 0) {
        fprintf(stderr, "error: cannot replace %s\n", path);
        (void)unlink(tmp);
        ret = -1;
    }
    if (ret == 0)
        ret = sync_parent_dir(path);
    return ret;
}

static int has_suffix(const char* s, const char* suffix)
{
    size_t n = strlen(s);
    size_t m = strlen(suffix);

    return n >= m && strcmp(s + n - m, suffix) == 0;
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static int hex_decode(const char* hex, byte* out, word32 outSz)
{
    word32 i;
    int hi;
    int lo;

    if (strlen(hex) != 2 * outSz) {
        return -1;
    }
    for (i = 0; i < outSz; i++) {
        hi = hex_nibble(hex[2 * i]);
        lo = hex_nibble(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return -1;
        }
        out[i] = (byte)((hi << 4) | lo);
    }
    return 0;
}

static void hex_print(FILE* f, const byte* buf, word32 sz)
{
    word32 i;

    for (i = 0; i < sz; i++) {
        fprintf(f, "%02X", buf[i]);
    }
    fprintf(f, "\n");
}

static int sha384(const byte* in, word32 inSz, byte* out)
{
    return wc_Sha384Hash(in, inSz, out);
}

/* The TS50x context string: empty or "null" means none */
static int ctx_bytes(const char* ctx, const byte** out, byte* outSz)
{
    size_t len;

    *out = NULL;
    *outSz = 0;
    if (ctx == NULL || ctx[0] == '\0' || strcmp(ctx, "null") == 0) {
        return 0;
    }
    len = strlen(ctx);
    if (len > TS_MAX_CTX_SZ) {
        fprintf(stderr, "error: ML-DSA context longer than %d bytes\n",
            TS_MAX_CTX_SZ);
        return -1;
    }
    *out = (const byte*)ctx;
    *outSz = (byte)len;
    return 0;
}

/* LMS private key file: 4-byte big-endian wc_LmsParm, the TS50x public key
 * (wolfCrypt cannot export it from a reloaded key), then wolfCrypt's raw
 * private key. The write callback keeps the state current after every
 * signature, so a signature is never released before its state is saved. */
static int lms_write_cb(const byte* priv, word32 privSz, void* context)
{
    ts_key* k = (ts_key*)context;
    byte* buf;
    byte* old = NULL;
    word32 oldSz = 0;
    int ret;

    if (read_file(k->path, &old, &oldSz) != 0 || oldSz < k->lmsHdrSz) {
        free(old);
        return WC_LMS_RC_WRITE_FAIL;
    }
    buf = (byte*)malloc(k->lmsHdrSz + privSz);
    if (buf == NULL) {
        wc_ForceZero(old, oldSz);
        free(old);
        return WC_LMS_RC_WRITE_FAIL;
    }
    memcpy(buf, old, k->lmsHdrSz);
    memcpy(buf + k->lmsHdrSz, priv, privSz);
    ret = write_file_atomic(k->path, buf, k->lmsHdrSz + privSz);
    wc_ForceZero(buf, k->lmsHdrSz + privSz);
    free(buf);
    wc_ForceZero(old, oldSz);
    free(old);
    return (ret == 0) ? WC_LMS_RC_SAVED_TO_NV_MEMORY : WC_LMS_RC_WRITE_FAIL;
}

/* Hold an exclusive lock on <key>.lock while an LMS key is in use, so two
 * signers never load the same state */
static int lms_lock(ts_key* k)
{
    char lockPath[TS_MAX_PATH];

    if (make_path(lockPath, sizeof(lockPath), k->path, ".lock") != 0) {
        return -1;
    }
    k->lockFd = open(lockPath, O_RDWR | O_CREAT, 0600);
    if (k->lockFd < 0) {
        fprintf(stderr, "error: cannot open %s\n", lockPath);
        return -1;
    }
    if (flock(k->lockFd, LOCK_EX | LOCK_NB) != 0) {
        fprintf(stderr, "error: %s is in use by another signer\n", k->path);
        close(k->lockFd);
        return -1;
    }
    k->locked = 1;
    return 0;
}

static void lms_unlock(ts_key* k)
{
    if (k->locked) {
        close(k->lockFd);
        k->locked = 0;
    }
}

static int lms_read_cb(byte* priv, word32 privSz, void* context)
{
    ts_key* k = (ts_key*)context;
    byte* buf = NULL;
    word32 sz = 0;
    int rc = WC_LMS_RC_READ_TO_MEMORY;

    if (read_file(k->path, &buf, &sz) != 0 || sz != k->lmsHdrSz + privSz) {
        rc = WC_LMS_RC_READ_FAIL;
    }
    else {
        memcpy(priv, buf + k->lmsHdrSz, privSz);
    }
    if (buf != NULL) {
        wc_ForceZero(buf, sz);
        free(buf);
    }
    return rc;
}

static int lms_parm_for(const char* name, enum wc_LmsParm* parm)
{
    if (name == NULL || strcmp(name, "m24") == 0) {
        *parm = WC_LMS_PARM_SHA256_192_L1_H20_W4;
        return 0;
    }
    if (strcmp(name, "m32") == 0) {
        *parm = WC_LMS_PARM_L1_H20_W4;
        return 0;
    }
    fprintf(stderr, "error: LMS parameter set must be m24 or m32\n");
    return -1;
}

static word32 lms_pub_size(enum wc_LmsParm parm)
{
    if (parm == WC_LMS_PARM_SHA256_192_L1_H20_W4)
        return TS_LMS_M24_PUB_SZ;
    if (parm == WC_LMS_PARM_L1_H20_W4)
        return TS_LMS_M32_PUB_SZ;
    return 0;
}

static int lms_parm_for_pub(word32 pubSz, enum wc_LmsParm* parm)
{
    if (pubSz == TS_LMS_M24_PUB_SZ) {
        *parm = WC_LMS_PARM_SHA256_192_L1_H20_W4;
        return 0;
    }
    if (pubSz == TS_LMS_M32_PUB_SZ) {
        *parm = WC_LMS_PARM_L1_H20_W4;
        return 0;
    }
    return -1;
}

static word32 alg_sig_size(enum ts_alg alg, word32 pubSz)
{
    switch (alg) {
        case TS_ALG_ECDSA:
            return TS_ECC_SIG_SZ;
        case TS_ALG_MLDSA:
            return TS_MLDSA_SIG_SZ;
        case TS_ALG_LMS:
            return (pubSz == TS_LMS_M32_PUB_SZ) ? TS_LMS_M32_SIG_SZ :
                TS_LMS_M24_SIG_SZ;
        default:
            return 0;
    }
}

static word32 alg_pub_size(enum ts_alg alg, word32 pubSz)
{
    switch (alg) {
        case TS_ALG_ECDSA:
            return TS_ECC_PUB_SZ;
        case TS_ALG_MLDSA:
            return TS_MLDSA_PUB_SZ;
        case TS_ALG_LMS:
            return pubSz;
        default:
            return 0;
    }
}

static enum ts_alg alg_from_name(const char* name)
{
    if (strcmp(name, "ECDSA") == 0 || strcmp(name, "ecdsa") == 0)
        return TS_ALG_ECDSA;
    if (strcmp(name, "MLDSA") == 0 || strcmp(name, "mldsa") == 0)
        return TS_ALG_MLDSA;
    if (strncmp(name, "LMS", 3) == 0 || strcmp(name, "lms") == 0)
        return TS_ALG_LMS;
    return TS_ALG_NONE;
}

static int ecc_export_raw_pub(ecc_key* ecc, byte* pub)
{
    word32 xSz = TS_ECC_COORD_SZ;
    word32 ySz = TS_ECC_COORD_SZ;

    return wc_ecc_export_public_raw(ecc, pub, &xSz, pub + TS_ECC_COORD_SZ,
        &ySz);
}

/* Load a private key: PEM or DER P-384 (SEC1 or PKCS#8), PEM or DER
 * PKCS#8 ML-DSA-87, a raw 4896-byte ML-DSA-87 key, or an LMS key file
 * written by keygen. */
static int key_load(ts_key* k)
{
    byte* buf = NULL;
    word32 sz = 0;
    DerBuffer* der = NULL;
    const byte* in;
    word32 inSz;
    word32 idx;
    int ret;
    enum wc_LmsParm parm;

    ret = read_file(k->path, &buf, &sz);
    if (ret != 0) {
        return ret;
    }

    /* LMS key file */
    if (has_suffix(k->path, ".lms")) {
        parm = (enum wc_LmsParm)0;
        if (sz > TS_LMS_PARM_SZ) {
            parm = (enum wc_LmsParm)(((word32)buf[0] << 24) |
                ((word32)buf[1] << 16) | ((word32)buf[2] << 8) | buf[3]);
        }
        k->pubSz = lms_pub_size(parm);
        k->lmsHdrSz = TS_LMS_PARM_SZ + k->pubSz;
        if (sz <= TS_LMS_PARM_SZ || k->pubSz == 0 || sz <= k->lmsHdrSz) {
            ret = BAD_FUNC_ARG;
        }
        else {
            memcpy(k->pub, buf + TS_LMS_PARM_SZ, k->pubSz);
        }
        wc_ForceZero(buf, sz);
        free(buf);
        if (ret == 0)
            ret = lms_lock(k);
        if (ret == 0) {
            ret = wc_LmsKey_Init(&k->lms, NULL, INVALID_DEVID);
            if (ret != 0) {
                lms_unlock(k);
                print_err("LMS key load", ret);
                return ret;
            }
            ret = wc_LmsKey_SetLmsParm(&k->lms, parm);
        }
        if (ret == 0)
            ret = wc_LmsKey_SetWriteCb(&k->lms, lms_write_cb);
        if (ret == 0)
            ret = wc_LmsKey_SetReadCb(&k->lms, lms_read_cb);
        if (ret == 0)
            ret = wc_LmsKey_SetContext(&k->lms, k);
        if (ret == 0)
            ret = wc_LmsKey_Reload(&k->lms);
        if (ret != 0) {
            if (k->locked) {
                wc_LmsKey_Free(&k->lms);
                lms_unlock(k);
            }
            print_err("LMS key load", ret);
            return ret;
        }
        k->alg = TS_ALG_LMS;
        k->loaded = 1;
        return 0;
    }

    in = buf;
    inSz = sz;
    if (strstr((const char*)buf, "-----BEGIN") != NULL) {
        ret = wc_PemToDer(buf, (long)sz, PRIVATEKEY_TYPE, &der, NULL, NULL,
            NULL);
        if (ret != 0) {
            print_err("PEM decode", ret);
            if (der != NULL) {
                wc_ForceZero(der->buffer, der->length);
                wc_FreeDer(&der);
            }
            wc_ForceZero(buf, sz);
            free(buf);
            return ret;
        }
        in = der->buffer;
        inSz = der->length;
    }

    /* P-384 */
    ret = wc_ecc_init(&k->ecc);
    if (ret == 0) {
        idx = 0;
        ret = wc_EccPrivateKeyDecode(in, &idx, &k->ecc, inSz);
        if (ret == 0 && wc_ecc_get_curve_id(k->ecc.idx) != ECC_SECP384R1) {
            fprintf(stderr, "error: %s is not a P-384 key\n", k->path);
            ret = ECC_CURVE_OID_E;
        }
        if (ret == 0 && k->ecc.type == ECC_PRIVATEKEY_ONLY) {
            ret = wc_ecc_make_pub(&k->ecc, NULL);
        }
        if (ret == 0) {
            ret = ecc_export_raw_pub(&k->ecc, k->pub);
        }
        if (ret == 0) {
            k->pubSz = TS_ECC_PUB_SZ;
            k->alg = TS_ALG_ECDSA;
        }
        if (ret != 0) {
            wc_ecc_free(&k->ecc);
        }
    }

    /* ML-DSA-87 */
    if (k->alg == TS_ALG_NONE) {
        ret = wc_MlDsaKey_Init(&k->mldsa, NULL, INVALID_DEVID);
        if (ret == 0)
            ret = wc_MlDsaKey_SetParams(&k->mldsa, TS_MLDSA_LEVEL);
        if (ret == 0) {
            idx = 0;
            if (in == buf && inSz == TS_MLDSA_PRIV_SZ) {
                ret = wc_MlDsaKey_ImportPrivRaw(&k->mldsa, in, inSz);
            }
            else {
                ret = wc_MlDsaKey_PrivateKeyDecode(&k->mldsa, in, inSz, &idx);
            }
        }
        if (ret == 0) {
            k->pubSz = TS_MLDSA_PUB_SZ;
            ret = wc_MlDsaKey_ExportPubRaw(&k->mldsa, k->pub, &k->pubSz);
        }
        if (ret == 0) {
            k->alg = TS_ALG_MLDSA;
        }
        else {
            wc_MlDsaKey_Free(&k->mldsa);
        }
    }

    if (der != NULL) {
        wc_FreeDer(&der);
    }
    wc_ForceZero(buf, sz);
    free(buf);
    if (k->alg == TS_ALG_NONE) {
        fprintf(stderr, "error: %s is not a P-384, ML-DSA-87 or LMS key\n",
            k->path);
        return (ret != 0) ? ret : -1;
    }
    k->loaded = 1;
    return 0;
}

static void key_free(ts_key* k)
{
    if (!k->loaded) {
        return;
    }
    if (k->alg == TS_ALG_ECDSA)
        wc_ecc_free(&k->ecc);
    else if (k->alg == TS_ALG_MLDSA)
        wc_MlDsaKey_Free(&k->mldsa);
    else if (k->alg == TS_ALG_LMS) {
        wc_LmsKey_Free(&k->lms);
        lms_unlock(k);
    }
    k->loaded = 0;
}

static int key_sign(ts_key* k, const byte* digest, const char* ctx,
    byte* sig, word32* sigSz)
{
    byte der[ECC_MAX_SIG_SIZE];
    word32 derSz = sizeof(der);
    word32 rSz = TS_ECC_COORD_SZ;
    word32 sSz = TS_ECC_COORD_SZ;
    byte r[TS_ECC_COORD_SZ];
    byte s[TS_ECC_COORD_SZ];
    byte hss[TS_HSS_HDR_SZ + TS_LMS_M32_SIG_SZ];
    word32 hssSz = sizeof(hss);
    const byte* c;
    byte cSz;
    int ret;

    switch (k->alg) {
        case TS_ALG_ECDSA:
            ret = wc_ecc_sign_hash(digest, TS_DIGEST_SZ, der, &derSz, &rng,
                &k->ecc);
            if (ret == 0)
                ret = wc_ecc_sig_to_rs(der, derSz, r, &rSz, s, &sSz);
            if (ret == 0) {
                memset(sig, 0, TS_ECC_SIG_SZ);
                memcpy(sig + TS_ECC_COORD_SZ - rSz, r, rSz);
                memcpy(sig + TS_ECC_SIG_SZ - sSz, s, sSz);
                *sigSz = TS_ECC_SIG_SZ;
            }
            return ret;
        case TS_ALG_MLDSA:
            ret = ctx_bytes(ctx, &c, &cSz);
            if (ret == 0) {
                *sigSz = TS_MLDSA_SIG_SZ;
                ret = wc_MlDsaKey_SignCtx(&k->mldsa, c, cSz, sig, sigSz,
                    digest, TS_DIGEST_SZ, &rng);
            }
            return ret;
        case TS_ALG_LMS:
            if (wc_LmsKey_SigsLeft(&k->lms) == 0) {
                fprintf(stderr, "error: LMS key %s has no signatures left\n",
                    k->path);
                return -1;
            }
            ret = wc_LmsKey_Sign(&k->lms, hss, &hssSz, digest, TS_DIGEST_SZ);
            if (ret == 0 && hssSz <= TS_HSS_HDR_SZ) {
                ret = BUFFER_E;
            }
            if (ret == 0) {
                *sigSz = hssSz - TS_HSS_HDR_SZ;
                memcpy(sig, hss + TS_HSS_HDR_SZ, *sigSz);
            }
            return ret;
        default:
            return BAD_FUNC_ARG;
    }
}

/* Verify a TS50x signature with a raw public key */
static int ts_verify(enum ts_alg alg, const byte* pub, word32 pubSz,
    const byte* digest, const char* ctx, const byte* sig, word32 sigSz)
{
    ecc_key ecc;
    wc_MlDsaKey mldsa;
    LmsKey lms;
    byte der[ECC_MAX_SIG_SIZE];
    word32 derSz = sizeof(der);
    byte hssPub[TS_HSS_HDR_SZ + TS_LMS_M32_PUB_SZ];
    byte hssSig[TS_HSS_HDR_SZ + TS_LMS_M32_SIG_SZ];
    enum wc_LmsParm parm;
    const byte* c;
    byte cSz;
    int res = 0;
    int ret;

    if (sigSz != alg_sig_size(alg, pubSz)) {
        fprintf(stderr, "error: signature is %u bytes, expected %u\n", sigSz,
            alg_sig_size(alg, pubSz));
        return -1;
    }
    switch (alg) {
        case TS_ALG_ECDSA:
            if (pubSz != TS_ECC_PUB_SZ) {
                return BAD_FUNC_ARG;
            }
            ret = wc_ecc_init(&ecc);
            if (ret != 0) {
                return ret;
            }
            ret = wc_ecc_import_unsigned(&ecc, pub, pub + TS_ECC_COORD_SZ,
                NULL, ECC_SECP384R1);
            if (ret == 0)
                ret = wc_ecc_rs_raw_to_sig(sig, TS_ECC_COORD_SZ,
                    sig + TS_ECC_COORD_SZ, TS_ECC_COORD_SZ, der, &derSz);
            if (ret == 0)
                ret = wc_ecc_verify_hash(der, derSz, digest, TS_DIGEST_SZ,
                    &res, &ecc);
            wc_ecc_free(&ecc);
            break;
        case TS_ALG_MLDSA:
            ret = ctx_bytes(ctx, &c, &cSz);
            if (ret != 0) {
                return ret;
            }
            ret = wc_MlDsaKey_Init(&mldsa, NULL, INVALID_DEVID);
            if (ret != 0) {
                return ret;
            }
            ret = wc_MlDsaKey_SetParams(&mldsa, TS_MLDSA_LEVEL);
            if (ret == 0)
                ret = wc_MlDsaKey_ImportPubRaw(&mldsa, pub, pubSz);
            if (ret == 0)
                ret = wc_MlDsaKey_VerifyCtx(&mldsa, sig, sigSz, c, cSz,
                    digest, TS_DIGEST_SZ, &res);
            wc_MlDsaKey_Free(&mldsa);
            break;
        case TS_ALG_LMS:
            if (lms_parm_for_pub(pubSz, &parm) != 0) {
                return BAD_FUNC_ARG;
            }
            memset(hssPub, 0, TS_HSS_HDR_SZ);
            hssPub[TS_HSS_HDR_SZ - 1] = 1;
            memcpy(hssPub + TS_HSS_HDR_SZ, pub, pubSz);
            memset(hssSig, 0, TS_HSS_HDR_SZ);
            memcpy(hssSig + TS_HSS_HDR_SZ, sig, sigSz);
            ret = wc_LmsKey_Init(&lms, NULL, INVALID_DEVID);
            if (ret != 0) {
                return ret;
            }
            ret = wc_LmsKey_SetLmsParm(&lms, parm);
            if (ret == 0)
                ret = wc_LmsKey_ImportPubRaw(&lms, hssPub,
                    TS_HSS_HDR_SZ + pubSz);
            if (ret == 0)
                ret = wc_LmsKey_Verify(&lms, hssSig, TS_HSS_HDR_SZ + sigSz,
                    digest, TS_DIGEST_SZ);
            if (ret == 0)
                res = 1;
            wc_LmsKey_Free(&lms);
            break;
        default:
            return BAD_FUNC_ARG;
    }
    if (ret == 0 && res != 1) {
        ret = SIG_VERIFY_E;
    }
    return ret;
}

static int write_pem(const char* path, const byte* der, word32 derSz,
    int type)
{
    byte* pem;
    int pemSz;
    int ret;

    pem = (byte*)malloc(TS_PEM_SZ);
    if (pem == NULL) {
        return MEMORY_E;
    }
    pemSz = wc_DerToPem(der, derSz, pem, TS_PEM_SZ, type);
    if (pemSz <= 0) {
        print_err("DER to PEM", pemSz);
        ret = (pemSz < 0) ? pemSz : -1;
    }
    else {
        ret = write_file(path, pem, (word32)pemSz,
            (type == PUBLICKEY_TYPE) ? 0644 : 0600);
    }
    wc_ForceZero(pem, TS_PEM_SZ);
    free(pem);
    return ret;
}

static int write_pub_outputs(const char* prefix, const byte* pub,
    word32 pubSz)
{
    char path[TS_MAX_PATH];
    byte hash[TS_DIGEST_SZ];
    int ret;

    ret = make_path(path, sizeof(path), prefix, "_pub.bin");
    if (ret == 0)
        ret = write_file(path, pub, pubSz, 0644);
    if (ret == 0)
        ret = sha384(pub, pubSz, hash);
    if (ret == 0)
        ret = make_path(path, sizeof(path), prefix, "_pub_sha384.bin");
    if (ret == 0)
        ret = write_file(path, hash, TS_DIGEST_SZ, 0644);
    if (ret == 0) {
        printf("Key hash (SHA-384): ");
        hex_print(stdout, hash, TS_DIGEST_SZ);
    }
    return ret;
}

/* PKCS#8 ML-DSA-87 private key holding both the 32-byte seed and the
 * expanded key, the form the TS50x tools write. wolfCrypt writes the
 * expanded key only, which loses the seed. */
static int mldsa_both_der(wc_MlDsaKey* key, const byte* seed, byte* der,
    word32 derSz)
{
    static const byte hdr[] = {
        0x30, 0x82, 0x13, 0x5E,                     /* OneAsymmetricKey */
        0x02, 0x01, 0x00,                           /* version 0 */
        0x30, 0x0B, 0x06, 0x09, 0x60, 0x86, 0x48,   /* id-ml-dsa-87 */
        0x01, 0x65, 0x03, 0x04, 0x03, 0x13,
        0x04, 0x82, 0x13, 0x4A,                     /* privateKey */
        0x30, 0x82, 0x13, 0x46,                     /* SEQUENCE { */
        0x04, 0x20                                  /*   seed */
    };
    static const byte expHdr[] = {
        0x04, 0x82, 0x13, 0x20                      /*   expandedKey } */
    };
    word32 privSz = TS_MLDSA_PRIV_SZ;
    word32 total = sizeof(hdr) + TS_MLDSA_SEED_SZ + sizeof(expHdr) +
        TS_MLDSA_PRIV_SZ;
    word32 pos;
    int ret;

    if (derSz < total) {
        return BUFFER_E;
    }
    pos = sizeof(hdr) + TS_MLDSA_SEED_SZ + sizeof(expHdr);
    ret = wc_MlDsaKey_ExportPrivRaw(key, der + pos, &privSz);
    if (ret == 0 && privSz != TS_MLDSA_PRIV_SZ) {
        ret = BUFFER_E;
    }
    if (ret != 0) {
        return ret;
    }
    memcpy(der, hdr, sizeof(hdr));
    memcpy(der + sizeof(hdr), seed, TS_MLDSA_SEED_SZ);
    memcpy(der + sizeof(hdr) + TS_MLDSA_SEED_SZ, expHdr, sizeof(expHdr));
    return (int)total;
}

static int cmd_keygen(const char* algName, const char* lmsName,
    const char* prefix)
{
    ts_key* k;
    byte seed[TS_MLDSA_SEED_SZ];
    byte* der;
    int derSz;
    char path[TS_MAX_PATH];
    byte hdr[TS_LMS_PARM_SZ + TS_LMS_M32_PUB_SZ];
    byte hss[TS_HSS_HDR_SZ + TS_LMS_M32_PUB_SZ];
    byte* file = NULL;
    word32 fileSz = 0;
    word32 hssSz = sizeof(hss);
    enum wc_LmsParm parm;
    enum ts_alg alg;
    int fd;
    int created = 0;
    int ret = 0;

    alg = alg_from_name(algName);
    if (alg == TS_ALG_NONE || prefix == NULL) {
        usage();
        return -1;
    }
    k = (ts_key*)calloc(1, sizeof(*k));
    der = (byte*)malloc(TS_DER_SZ);
    if (k == NULL || der == NULL) {
        free(k);
        free(der);
        return MEMORY_E;
    }

    if (alg == TS_ALG_ECDSA) {
        ret = wc_ecc_init(&k->ecc);
        if (ret == 0)
            ret = wc_ecc_make_key_ex(&rng, TS_ECC_COORD_SZ, &k->ecc,
                ECC_SECP384R1);
        derSz = (ret == 0) ? wc_EccKeyToDer(&k->ecc, der, TS_DER_SZ) : ret;
        if (derSz > 0) {
            ret = make_path(path, sizeof(path), prefix, "_priv.pem");
            if (ret == 0)
                ret = write_pem(path, der, (word32)derSz,
                    ECC_PRIVATEKEY_TYPE);
        }
        else {
            ret = derSz;
        }
        wc_ForceZero(der, TS_DER_SZ);
        if (ret == 0) {
            derSz = wc_EccPublicKeyToDer(&k->ecc, der, TS_DER_SZ, 1);
            ret = (derSz > 0) ? 0 : derSz;
        }
        if (ret == 0)
            ret = make_path(path, sizeof(path), prefix, "_pub.pem");
        if (ret == 0)
            ret = write_pem(path, der, (word32)derSz, PUBLICKEY_TYPE);
        if (ret == 0)
            ret = ecc_export_raw_pub(&k->ecc, k->pub);
        if (ret == 0)
            ret = write_pub_outputs(prefix, k->pub, TS_ECC_PUB_SZ);
        wc_ecc_free(&k->ecc);
    }
    else if (alg == TS_ALG_MLDSA) {
        ret = wc_MlDsaKey_Init(&k->mldsa, NULL, INVALID_DEVID);
        if (ret == 0)
            ret = wc_MlDsaKey_SetParams(&k->mldsa, TS_MLDSA_LEVEL);
        if (ret == 0)
            ret = wc_RNG_GenerateBlock(&rng, seed, sizeof(seed));
        if (ret == 0)
            ret = wc_MlDsaKey_MakeKeyFromSeed(&k->mldsa, seed);
        if (ret == 0) {
            derSz = mldsa_both_der(&k->mldsa, seed, der, TS_DER_SZ);
            ret = (derSz > 0) ? 0 : derSz;
        }
        wc_ForceZero(seed, sizeof(seed));
        if (ret == 0)
            ret = make_path(path, sizeof(path), prefix, "_priv.pem");
        if (ret == 0)
            ret = write_pem(path, der, (word32)derSz, PKCS8_PRIVATEKEY_TYPE);
        wc_ForceZero(der, TS_DER_SZ);
        if (ret == 0) {
            derSz = wc_MlDsaKey_PublicKeyToDer(&k->mldsa, der, TS_DER_SZ, 1);
            ret = (derSz > 0) ? 0 : derSz;
        }
        if (ret == 0)
            ret = make_path(path, sizeof(path), prefix, "_pub.pem");
        if (ret == 0)
            ret = write_pem(path, der, (word32)derSz, PUBLICKEY_TYPE);
        if (ret == 0) {
            k->pubSz = TS_MLDSA_PUB_SZ;
            ret = wc_MlDsaKey_ExportPubRaw(&k->mldsa, k->pub, &k->pubSz);
        }
        if (ret == 0)
            ret = write_pub_outputs(prefix, k->pub, k->pubSz);
        wc_MlDsaKey_Free(&k->mldsa);
    }
    else {
        ret = lms_parm_for(lmsName, &parm);
        if (ret == 0)
            ret = make_path(k->path, sizeof(k->path), prefix, "_priv.lms");
        if (ret == 0) {
            /* Refuse to overwrite an LMS key: reusing state is fatal */
            fd = open(k->path, O_WRONLY | O_CREAT | O_EXCL, 0600);
            if (fd < 0) {
                fprintf(stderr, "error: cannot create %s%s\n", k->path,
                    (errno == EEXIST) ? "; not overwriting an LMS key" : "");
                ret = -1;
            }
            else {
                close(fd);
                created = 1;
            }
        }
        if (ret == 0)
            ret = lms_lock(k);
        if (ret == 0) {
            /* The public key is filled in once MakeKey has made it */
            memset(hdr, 0, sizeof(hdr));
            hdr[0] = (byte)((word32)parm >> 24);
            hdr[1] = (byte)((word32)parm >> 16);
            hdr[2] = (byte)((word32)parm >> 8);
            hdr[3] = (byte)parm;
            k->lmsHdrSz = TS_LMS_PARM_SZ + lms_pub_size(parm);
            ret = write_file_atomic(k->path, hdr, k->lmsHdrSz);
        }
        if (ret == 0)
            ret = wc_LmsKey_Init(&k->lms, NULL, INVALID_DEVID);
        if (ret == 0)
            ret = wc_LmsKey_SetLmsParm(&k->lms, parm);
        if (ret == 0)
            ret = wc_LmsKey_SetWriteCb(&k->lms, lms_write_cb);
        if (ret == 0)
            ret = wc_LmsKey_SetReadCb(&k->lms, lms_read_cb);
        if (ret == 0)
            ret = wc_LmsKey_SetContext(&k->lms, k);
        if (ret == 0) {
            printf("Generating LMS key (height 20 tree)...\n");
            ret = wc_LmsKey_MakeKey(&k->lms, &rng);
        }
        if (ret == 0)
            ret = wc_LmsKey_ExportPubRaw(&k->lms, hss, &hssSz);
        if (ret == 0 && hssSz != TS_HSS_HDR_SZ + lms_pub_size(parm)) {
            ret = BUFFER_E;
        }
        if (ret == 0)
            ret = read_file(k->path, &file, &fileSz);
        if (ret == 0 && fileSz <= k->lmsHdrSz) {
            ret = BUFFER_E;
        }
        if (ret == 0) {
            memcpy(file + TS_LMS_PARM_SZ, hss + TS_HSS_HDR_SZ,
                hssSz - TS_HSS_HDR_SZ);
            ret = write_file_atomic(k->path, file, fileSz);
        }
        if (file != NULL) {
            wc_ForceZero(file, fileSz);
            free(file);
        }
        if (ret == 0)
            ret = write_pub_outputs(prefix, hss + TS_HSS_HDR_SZ,
                hssSz - TS_HSS_HDR_SZ);
        /* No signature was made with it, so a failed key is safe to drop */
        if (ret != 0 && created) {
            (void)unlink(k->path);
        }
        wc_LmsKey_Free(&k->lms);
        lms_unlock(k);
    }

    if (ret != 0) {
        print_err("keygen", ret);
    }
    wc_ForceZero(der, TS_DER_SZ);
    free(der);
    wc_ForceZero(k, sizeof(*k));
    free(k);
    return ret;
}

static void trim(char* s)
{
    size_t len = strlen(s);

    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r' ||
            s[len - 1] == ' ' || s[len - 1] == '\t')) {
        s[--len] = '\0';
    }
}

/* Parse the next signing block from the log. Returns 1 for a block, 0 at
 * end of file, negative on a malformed block. Blocks without sign_image
 * (file_gen records) are skipped. */
static int parse_num(const char* val, long maxVal, long* out, int line)
{
    char* end;
    long v;

    errno = 0;
    v = strtol(val, &end, 0);
    if (end == val || *end != '\0' || errno != 0 || v < 0 || v > maxVal) {
        fprintf(stderr, "error: log line %d: bad number %s\n", line, val);
        return -1;
    }
    *out = v;
    return 0;
}

static int log_next(FILE* f, ts_block* b, int* line)
{
    char buf[TS_MAX_LINE];
    char* val;
    long num;
    int have = 0;
    int ret;

    memset(b, 0, sizeof(*b));
    b->keyIndex = -1;
    b->sigAddr = -1;
    while (fgets(buf, sizeof(buf), f) != NULL) {
        (*line)++;
        trim(buf);
        if (buf[0] == '\0') {
            if (have && b->image[0] != '\0') {
                break;
            }
            memset(b, 0, sizeof(*b));
            b->keyIndex = -1;
            b->sigAddr = -1;
            have = 0;
            continue;
        }
        val = strchr(buf, ':');
        if (val == NULL) {
            fprintf(stderr, "error: log line %d has no ':'\n", *line);
            return -1;
        }
        *val++ = '\0';
        while (*val == ' ' || *val == '\t') {
            val++;
        }
        trim(buf);
        have = 1;
        if (strcmp(buf, "sign_image") == 0) {
            snprintf(b->image, sizeof(b->image), "%s", val);
        }
        else if (strcmp(buf, "signing_algorithm") == 0) {
            snprintf(b->alg, sizeof(b->alg), "%s", val);
        }
        else if (strcmp(buf, "signing_context") == 0) {
            if (strlen(val) > TS_MAX_CTX_SZ) {
                fprintf(stderr, "error: log line %d: context too long\n",
                    *line);
                return -1;
            }
            snprintf(b->ctx, sizeof(b->ctx), "%s", val);
        }
        else if (strcmp(buf, "sign_digest") == 0) {
            if (strlen(val) != 2 * TS_DIGEST_SZ) {
                fprintf(stderr, "error: log line %d: digest is not SHA-384\n",
                    *line);
                return -1;
            }
            snprintf(b->digestHex, sizeof(b->digestHex), "%s", val);
        }
        else if (strcmp(buf, "signing_key_index") == 0) {
            if (parse_num(val, 31, &num, *line) != 0)
                return -1;
            b->keyIndex = (int)num;
        }
        else if (strcmp(buf, "public_key_address") == 0) {
            if (parse_num(val, 0x7FFFFFFFL, &b->pubAddr, *line) != 0)
                return -1;
            b->hasPubAddr = 1;
        }
        else if (strcmp(buf, "signature_address") == 0) {
            if (parse_num(val, 0x7FFFFFFFL, &b->sigAddr, *line) != 0)
                return -1;
        }
    }
    if (ferror(f)) {
        fprintf(stderr, "error: cannot read the log after line %d\n", *line);
        return -1;
    }
    if (b->image[0] == '\0') {
        return 0;
    }
    ret = 1;
    if (alg_from_name(b->alg) == TS_ALG_NONE || b->digestHex[0] == '\0' ||
            b->keyIndex < 0 || b->sigAddr < 0) {
        fprintf(stderr, "error: incomplete signing block for %s ending at "
            "log line %d\n", b->image, *line);
        ret = -1;
    }
    return ret;
}

/* Read len bytes at off, or with a NULL buf only check they are in range */
static int image_read(const char* path, long off, byte* buf, word32 len)
{
    FILE* f;
    long sz;
    int ret = 0;

    f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "error: cannot open image %s\n", path);
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 0) {
        ret = -1;
    }
    if (ret == 0 && (off < 0 || off > sz || (long)len > sz - off)) {
        fprintf(stderr, "error: 0x%lX + %u is past the end of %s\n", off,
            len, path);
        ret = -1;
    }
    if (ret == 0 && fseek(f, off, SEEK_SET) != 0) {
        ret = -1;
    }
    if (ret == 0 && buf != NULL && fread(buf, 1, len, f) != len) {
        ret = -1;
    }
    if (fclose(f) != 0) {
        ret = -1;
    }
    return ret;
}

static const char* block_group(const ts_block* b)
{
    int internal = (strcmp(b->image, TS_INTERNAL_IMAGE) == 0);

    if (alg_from_name(b->alg) == TS_ALG_ECDSA)
        return internal ? "ec_keys" : "ap_keys";
    return internal ? "ecfw_pqc_keys" : "ap_pqc_keys";
}

static int image_path(char* out, size_t outSz, const char* dir,
    const char* image)
{
    int n;

    if (strstr(image, "..") != NULL || strchr(image, '/') != NULL) {
        fprintf(stderr, "error: refusing image path %s\n", image);
        return -1;
    }
    n = snprintf(out, outSz, "%s/%s", dir, image);
    return (n > 0 && (size_t)n < outSz) ? 0 : -1;
}

/* Signatures are held until every block has signed and verified, so a
 * failed run leaves the images untouched. */
typedef struct ts_pending {
    struct ts_pending* next;
    char   path[TS_MAX_PATH];
    long   addr;
    word32 sigSz;
    long   pubAddr;
    word32 pubSz;
    int    staged;
    int    ownsTmp;
    byte   sig[TS_MAX_SIG_SZ];
} ts_pending;

static int ranges_overlap(long a, word32 aLen, long b, word32 bLen)
{
    return aLen > 0 && bLen > 0 && a < b + (long)bLen && b < a + (long)aLen;
}

/* A signature must not land on its own public key, or on another block's
 * signature or public key in the same image */
static int pending_overlaps(const ts_pending* head, const ts_pending* n)
{
    const ts_pending* p;

    if (ranges_overlap(n->addr, n->sigSz, n->pubAddr, n->pubSz)) {
        return 1;
    }
    for (p = head; p != NULL; p = p->next) {
        if (strcmp(p->path, n->path) != 0) {
            continue;
        }
        if (ranges_overlap(n->addr, n->sigSz, p->addr, p->sigSz) ||
                ranges_overlap(n->addr, n->sigSz, p->pubAddr, p->pubSz) ||
                ranges_overlap(n->pubAddr, n->pubSz, p->addr, p->sigSz)) {
            return 1;
        }
    }
    return 0;
}

/* Patch each image in memory and write it to <image>.tmp. Only once every
 * image is written are they renamed into place. */
static int commit_pending(ts_pending* head)
{
    ts_pending* p;
    ts_pending* q;
    char tmp[TS_MAX_PATH];
    struct stat st;
    byte* img;
    word32 sz;
    int ret = 0;

    for (p = head; ret == 0 && p != NULL; p = p->next) {
        if (p->staged) {
            continue;
        }
        ret = read_file(p->path, &img, &sz);
        if (ret != 0) {
            break;
        }
        for (q = p; q != NULL; q = q->next) {
            if (strcmp(q->path, p->path) != 0) {
                continue;
            }
            if ((word32)q->addr > sz || q->sigSz > sz - (word32)q->addr) {
                ret = -1;
            }
            else {
                memcpy(img + q->addr, q->sig, q->sigSz);
            }
            q->staged = 1;
        }
        if (ret == 0)
            ret = make_path(tmp, sizeof(tmp), p->path, ".tmp");
        if (ret == 0)
            ret = write_file_synced(tmp, img, sz);
        if (ret == 0) {
            p->ownsTmp = 1;
            if (stat(p->path, &st) == 0)
                (void)chmod(tmp, st.st_mode & 07777);
        }
        free(img);
    }
    for (p = head; p != NULL; p = p->next) {
        if (!p->ownsTmp || make_path(tmp, sizeof(tmp), p->path, ".tmp") != 0) {
            continue;
        }
        if (ret != 0) {
            (void)unlink(tmp);
        }
        else if (rename(tmp, p->path) != 0 || sync_parent_dir(p->path) != 0) {
            fprintf(stderr, "error: cannot replace %s\n", p->path);
            ret = -1;
        }
    }
    return ret;
}

/* Returns 0 when the signature verifies, 1 when it does not, < 0 on an I/O
 * error. The log does not give the LMS parameter set, so both are tried. */
static int verify_block(const char* path, const ts_block* b, enum ts_alg alg,
    const byte* digest, byte* pub, byte* sig)
{
    static const word32 lmsPubSz[2] = { TS_LMS_M24_PUB_SZ, TS_LMS_M32_PUB_SZ };
    word32 pubSz;
    word32 sigSz;
    int tries = (alg == TS_ALG_LMS) ? 2 : 1;
    int i;

    if (!b->hasPubAddr) {
        fprintf(stderr, "error: block for %s has no public_key_address; "
            "cannot verify\n", b->image);
        return -1;
    }
    for (i = 0; i < tries; i++) {
        pubSz = alg_pub_size(alg, lmsPubSz[i]);
        sigSz = alg_sig_size(alg, pubSz);
        if (image_read(path, b->pubAddr, pub, pubSz) != 0 ||
                image_read(path, b->sigAddr, sig, sigSz) != 0) {
            return (i == 0) ? -1 : 1;
        }
        if (ts_verify(alg, pub, pubSz, digest, b->ctx, sig, sigSz) == 0) {
            return 0;
        }
    }
    return 1;
}

static int process_log(const char* logPath, const char* dir, ts_key* keys,
    int nKeys, int doSign)
{
    ts_pending* head = NULL;
    ts_pending** tail = &head;
    ts_pending* p;
    FILE* f;
    ts_block b;
    byte digest[TS_DIGEST_SZ];
    byte* sig = NULL;
    byte* pub = NULL;
    word32 sigSz;
    word32 pubSz;
    char path[TS_MAX_PATH];
    ts_key* k;
    enum ts_alg alg;
    int line = 0;
    int count = 0;
    int fails = 0;
    int ret = 0;
    int i;

    f = fopen(logPath, "r");
    if (f == NULL) {
        fprintf(stderr, "error: cannot open %s\n", logPath);
        return -1;
    }
    sig = (byte*)malloc(TS_MAX_SIG_SZ);
    pub = (byte*)malloc(TS_MAX_PUB_SZ);
    if (sig == NULL || pub == NULL) {
        ret = MEMORY_E;
    }

    while (ret == 0 && (ret = log_next(f, &b, &line)) == 1) {
        ret = 0;
        alg = alg_from_name(b.alg);
        if (hex_decode(b.digestHex, digest, TS_DIGEST_SZ) != 0) {
            fprintf(stderr, "error: bad digest hex near log line %d\n", line);
            ret = -1;
            break;
        }
        ret = image_path(path, sizeof(path), dir, b.image);
        if (ret != 0) {
            break;
        }

        k = NULL;
        if (doSign) {
            for (i = 0; i < nKeys; i++) {
                if (keys[i].index == b.keyIndex &&
                        strcmp(keys[i].group, block_group(&b)) == 0) {
                    k = &keys[i];
                    break;
                }
            }
            if (k == NULL) {
                fprintf(stderr, "error: no key for %s:%d (%s %s)\n",
                    block_group(&b), b.keyIndex, b.image, b.alg);
                ret = -1;
                break;
            }
            if (!k->loaded) {
                ret = key_load(k);
                if (ret != 0) {
                    break;
                }
            }
            if (k->alg != alg) {
                fprintf(stderr, "error: %s:%d is not a %s key\n", k->group,
                    k->index, b.alg);
                ret = -1;
                break;
            }
        }

        if (doSign) {
            /* The image carries the public key the TS50x hashes and checks;
             * it must be this key's public key */
            pubSz = k->pubSz;
            if (!b.hasPubAddr) {
                fprintf(stderr, "error: block for %s has no "
                    "public_key_address\n", b.image);
                ret = -1;
                break;
            }
            ret = image_read(path, b.pubAddr, pub, pubSz);
            if (ret != 0) {
                break;
            }
            if (alg_pub_size(alg, k->pubSz) != k->pubSz ||
                    memcmp(pub, k->pub, pubSz) != 0) {
                fprintf(stderr, "error: %s at 0x%lX holds a different "
                    "public key than %s\n", b.image, b.pubAddr, k->path);
                ret = -1;
                break;
            }
            sigSz = TS_MAX_SIG_SZ;
            ret = key_sign(k, digest, b.ctx, sig, &sigSz);
            if (ret != 0) {
                print_err("sign", ret);
                break;
            }
            ret = ts_verify(alg, pub, pubSz, digest, b.ctx, sig, sigSz);
            if (ret != 0) {
                print_err("verify after sign", ret);
                break;
            }
            /* Bounds check now; the write happens after all blocks pass */
            ret = image_read(path, b.sigAddr, NULL, sigSz);
            if (ret != 0) {
                break;
            }
            p = (ts_pending*)calloc(1, sizeof(*p));
            if (p == NULL) {
                ret = MEMORY_E;
                break;
            }
            memcpy(p->path, path, sizeof(p->path));
            p->addr = b.sigAddr;
            p->sigSz = sigSz;
            p->pubAddr = b.pubAddr;
            p->pubSz = pubSz;
            memcpy(p->sig, sig, sigSz);
            if (pending_overlaps(head, p)) {
                fprintf(stderr, "error: signature at 0x%lX in %s overlaps "
                    "another signature or public key\n", b.sigAddr, b.image);
                free(p);
                ret = -1;
                break;
            }
            *tail = p;
            tail = &p->next;
            printf("signed   %s 0x%08lX %-5s key %s:%d\n", b.image,
                b.sigAddr, b.alg, k->group, k->index);
        }
        else {
            ret = verify_block(path, &b, alg, digest, pub, sig);
            if (ret < 0) {
                break;
            }
            if (ret == 0) {
                printf("verified %s 0x%08lX %s\n", b.image, b.sigAddr, b.alg);
            }
            else {
                printf("FAILED   %s 0x%08lX %s\n", b.image, b.sigAddr, b.alg);
                fails++;
                ret = 0;
            }
        }
        count++;
    }
    fclose(f);
    free(sig);
    free(pub);
    if (ret == 0 && count == 0) {
        fprintf(stderr, "error: no signing blocks in %s\n", logPath);
        ret = -1;
    }
    if (ret == 0 && head != NULL) {
        ret = commit_pending(head);
    }
    while (head != NULL) {
        p = head;
        head = head->next;
        free(p);
    }
    if (ret < 0) {
        return ret;
    }
    if (count == 0) {
        fprintf(stderr, "error: no signing blocks in %s\n", logPath);
        return -1;
    }
    printf("%d block(s) %s, %d failed\n", count, doSign ? "signed" :
        "checked", fails);
    return (fails == 0) ? 0 : -1;
}

static int parse_key_arg(const char* arg, ts_key* k)
{
    const char* colon = strchr(arg, ':');
    const char* eq = strchr(arg, '=');
    size_t glen;
    char* end;
    long index;

    if (colon == NULL || eq == NULL || eq < colon) {
        return -1;
    }
    glen = (size_t)(colon - arg);
    if (glen == 0 || glen >= sizeof(k->group)) {
        return -1;
    }
    memcpy(k->group, arg, glen);
    k->group[glen] = '\0';
    if (strcmp(k->group, "ap_keys") != 0 &&
            strcmp(k->group, "ap_pqc_keys") != 0 &&
            strcmp(k->group, "ec_keys") != 0 &&
            strcmp(k->group, "ecfw_pqc_keys") != 0) {
        return -1;
    }
    errno = 0;
    index = strtol(colon + 1, &end, 0);
    if (end == colon + 1 || end != eq || errno != 0 || index < 0 ||
            index > 31) {
        return -1;
    }
    k->index = (int)index;
    if (snprintf(k->path, sizeof(k->path), "%s", eq + 1) >=
            (int)sizeof(k->path)) {
        return -1;
    }
    return 0;
}

static int cmd_sign_digest(const char* keyPath, const char* ctx, int argc,
    char** argv)
{
    ts_key* k;
    byte digest[TS_DIGEST_SZ];
    byte* sig;
    word32 sigSz;
    int ret = 0;
    int i;

    k = (ts_key*)calloc(1, sizeof(*k));
    sig = (byte*)malloc(TS_MAX_SIG_SZ);
    if (k == NULL || sig == NULL) {
        free(k);
        free(sig);
        return MEMORY_E;
    }
    ret = make_path(k->path, sizeof(k->path), keyPath, "");
    if (ret == 0)
        ret = key_load(k);
    for (i = 0; ret == 0 && i < argc; i++) {
        if (hex_decode(argv[i], digest, TS_DIGEST_SZ) != 0) {
            fprintf(stderr, "error: %s is not a SHA-384 digest\n", argv[i]);
            ret = -1;
            break;
        }
        sigSz = TS_MAX_SIG_SZ;
        ret = key_sign(k, digest, ctx, sig, &sigSz);
        if (ret == 0)
            ret = ts_verify(k->alg, k->pub, k->pubSz, digest, ctx, sig,
                sigSz);
        if (ret != 0) {
            print_err("sign", ret);
            break;
        }
        hex_print(stdout, sig, sigSz);
    }
    key_free(k);
    wc_ForceZero(k, sizeof(*k));
    free(k);
    free(sig);
    return ret;
}

static int cmd_keyhash(const char* path)
{
    byte* buf = NULL;
    word32 sz = 0;
    DerBuffer* der = NULL;
    ecc_key ecc;
    wc_MlDsaKey mldsa;
    byte pub[TS_MAX_PUB_SZ];
    word32 pubSz = 0;
    byte hash[TS_DIGEST_SZ];
    word32 idx;
    int ret;

    ret = read_file(path, &buf, &sz);
    if (ret != 0) {
        return ret;
    }
    if (strstr((const char*)buf, "-----BEGIN") != NULL) {
        ret = wc_PemToDer(buf, (long)sz, PUBLICKEY_TYPE, &der, NULL, NULL,
            NULL);
        if (ret == 0)
            ret = wc_ecc_init(&ecc);
        if (ret == 0) {
            idx = 0;
            if (wc_EccPublicKeyDecode(der->buffer, &idx, &ecc,
                    der->length) == 0) {
                ret = ecc_export_raw_pub(&ecc, pub);
                pubSz = TS_ECC_PUB_SZ;
            }
            wc_ecc_free(&ecc);
        }
        if (ret == 0 && pubSz == 0) {
            ret = wc_MlDsaKey_Init(&mldsa, NULL, INVALID_DEVID);
            if (ret == 0)
                ret = wc_MlDsaKey_SetParams(&mldsa, TS_MLDSA_LEVEL);
            if (ret == 0) {
                idx = 0;
                ret = wc_MlDsaKey_PublicKeyDecode(&mldsa, der->buffer,
                    der->length, &idx);
            }
            if (ret == 0) {
                pubSz = sizeof(pub);
                ret = wc_MlDsaKey_ExportPubRaw(&mldsa, pub, &pubSz);
            }
            wc_MlDsaKey_Free(&mldsa);
        }
        if (der != NULL) {
            wc_FreeDer(&der);
        }
    }
    else if (sz == TS_ECC_PUB_SZ || sz == TS_MLDSA_PUB_SZ ||
            sz == TS_LMS_M24_PUB_SZ || sz == TS_LMS_M32_PUB_SZ) {
        memcpy(pub, buf, sz);
        pubSz = sz;
    }
    else {
        fprintf(stderr, "error: %s is not a P-384, ML-DSA-87 or LMS public "
            "key\n", path);
        ret = -1;
    }
    free(buf);
    if (ret == 0)
        ret = sha384(pub, pubSz, hash);
    if (ret == 0) {
        hex_print(stdout, hash, TS_DIGEST_SZ);
    }
    else {
        print_err("keyhash", ret);
    }
    return ret;
}

int main(int argc, char** argv)
{
    const char* cmd;
    const char* alg = NULL;
    const char* lms = NULL;
    const char* out = NULL;
    const char* logPath = NULL;
    const char* dir = ".";
    const char* keyPath = NULL;
    const char* ctx = NULL;
    ts_key* keys = NULL;
    int nKeys = 0;
    int ret;
    int i;

    if (argc < 2) {
        usage();
        return 1;
    }
    cmd = argv[1];
    if (strcmp(cmd, "keyhash") == 0) {
        if (argc != 3) {
            usage();
            return 1;
        }
        return (cmd_keyhash(argv[2]) == 0) ? 0 : 1;
    }

    keys = (ts_key*)calloc(TS_MAX_KEYS, sizeof(ts_key));
    if (keys == NULL) {
        return 1;
    }
    for (i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--alg") == 0 && i + 1 < argc) {
            alg = argv[++i];
        }
        else if (strcmp(argv[i], "--lms") == 0 && i + 1 < argc) {
            lms = argv[++i];
        }
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            out = argv[++i];
        }
        else if (strcmp(argv[i], "--log") == 0 && i + 1 < argc) {
            logPath = argv[++i];
        }
        else if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) {
            dir = argv[++i];
        }
        else if (strcmp(argv[i], "--ctx") == 0 && i + 1 < argc) {
            ctx = argv[++i];
        }
        else if (strcmp(argv[i], "--key") == 0 && i + 1 < argc) {
            i++;
            if (strcmp(cmd, "sign-digest") == 0) {
                keyPath = argv[i];
            }
            else if (nKeys >= TS_MAX_KEYS ||
                    parse_key_arg(argv[i], &keys[nKeys]) != 0) {
                fprintf(stderr, "error: bad --key %s (want "
                    "<group>:<index>=<file>)\n", argv[i]);
                free(keys);
                return 1;
            }
            else {
                nKeys++;
            }
        }
        else if (strncmp(argv[i], "--", 2) == 0) {
            fprintf(stderr, "error: unknown option %s\n", argv[i]);
            free(keys);
            return 1;
        }
        else {
            break;
        }
    }

    ret = wc_InitRng(&rng);
    if (ret != 0) {
        print_err("RNG init", ret);
        free(keys);
        return 1;
    }

    if (strcmp(cmd, "keygen") == 0 && alg != NULL && out != NULL) {
        ret = cmd_keygen(alg, lms, out);
    }
    else if (strcmp(cmd, "sign") == 0 && logPath != NULL && nKeys > 0) {
        ret = process_log(logPath, dir, keys, nKeys, 1);
    }
    else if (strcmp(cmd, "verify") == 0 && logPath != NULL) {
        ret = process_log(logPath, dir, NULL, 0, 0);
    }
    else if (strcmp(cmd, "sign-digest") == 0 && keyPath != NULL && i < argc) {
        ret = cmd_sign_digest(keyPath, ctx, argc - i, argv + i);
    }
    else {
        usage();
        ret = -1;
    }

    for (i = 0; i < nKeys; i++) {
        key_free(&keys[i]);
    }
    wc_ForceZero(keys, TS_MAX_KEYS * sizeof(ts_key));
    free(keys);
    wc_FreeRng(&rng);
    return (ret == 0) ? 0 : 1;
}
