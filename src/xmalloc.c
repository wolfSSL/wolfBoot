/* xmalloc.c
 *
 * Fixed-pool implementation of malloc/free for wolfBoot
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

#include <stdlib.h>
#include <stdint.h>
#include <stddef.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/memory.h> /* wc_ForceZero */
#ifndef USE_FAST_MATH
    #include <wolfssl/wolfcrypt/sp.h>
    #include <wolfssl/wolfcrypt/sp_int.h>
#else
    #include <wolfssl/wolfcrypt/tfm.h>
#endif
#include "target.h"

#ifdef WOLFBOOT_SMALL_STACK

#ifdef WOLFBOOT_DEBUG_MALLOC
#include <stdio.h>
#endif

struct xmalloc_slot {
    uint8_t *addr;
    uint32_t size;
    uint32_t in_use;
};

#define MP_DIGIT_SIZE (sizeof(mp_digit))

#ifdef WOLFBOOT_HASH_SHA256
#   include <wolfssl/wolfcrypt/sha256.h>
#   define HASH_BLOCK_SIZE WC_SHA256_BLOCK_SIZE
#   ifdef WC_SHA256_TSCRATCH_SIZE
        /* wolfSSL's SHA-256 C transform allocates its caller-owned scratch
         * (message schedule plus working variables) per Update/Final call
         * under WOLFSSL_SMALL_STACK; size the slot by wolfSSL's own
         * constant.  Older wolfSSL (and FIPS bundles) predate the constant
         * and allocate one block of schedule per transform. */
#       define SHA_SLOT_SIZE WC_SHA256_TSCRATCH_SIZE
#   endif
#elif defined WOLFBOOT_HASH_SHA384
#   include <wolfssl/wolfcrypt/sha512.h>
#   define HASH_BLOCK_SIZE WC_SHA384_BLOCK_SIZE
#elif defined WOLFBOOT_HASH_SHA3_384
#   include <wolfssl/wolfcrypt/sha3.h>
#   define HASH_BLOCK_SIZE WC_SHA3_384_BLOCK_SIZE
#elif defined WOLFBOOT_HASH_SM3
#   include <wolfssl/wolfcrypt/sm3.h>
#   define HASH_BLOCK_SIZE WC_SM3_BLOCK_SIZE
#else
#   error "No hash mechanism selected."
#endif

#ifndef SHA_SLOT_SIZE
#   define SHA_SLOT_SIZE (HASH_BLOCK_SIZE * sizeof(uint32_t))
#endif
#ifdef WOLFBOOT_SIGN_ED25519
/* ED25519 uses SHA-512 internally regardless of the image hash, so pull in
 * its header here: the hash-selection chain above includes only the image
 * hash's, leaving WC_SHA512_TSCRATCH_SIZE invisible under SHA-256/SHA3. */
#   include <wolfssl/wolfcrypt/sha512.h>
#endif
#ifdef WC_SHA512_TSCRATCH_SIZE
#   define SHA512_SLOT_SIZE WC_SHA512_TSCRATCH_SIZE
#else
#   define SHA512_SLOT_SIZE (sizeof(word64) * 16)
#endif
#define SHA_SLOT_WORDS ((SHA_SLOT_SIZE + sizeof(uint32_t) - 1) / sizeof(uint32_t))
#define SHA512_SLOT_WORDS \
    ((SHA512_SLOT_SIZE + sizeof(uint32_t) - 1) / sizeof(uint32_t))



#if defined(WOLFBOOT_SIGN_ECC256) || defined(WOLFBOOT_SIGN_ECC384) || defined(WOLFBOOT_SIGN_ECC521)

#include <wolfssl/wolfcrypt/ecc.h>

#ifndef USE_FAST_MATH
    /* SP MATH */
    #ifdef WOLFBOOT_SIGN_ECC256
        #define MP_SCHEME "SP ECC256"
        #define MP_CURVE_SPECS_SIZE (72)
        #ifdef WOLFSSL_SP_ARM_CORTEX_M_ASM
            #define MP_POINT_SIZE (196)
            #define MP_DIGITS_BUFFER_SIZE_0 (MP_DIGIT_SIZE * 18 * 8)
            #define MP_DIGITS_BUFFER_SIZE_1 (MP_DIGIT_SIZE * 2 * 8 * 6)
        #elif SP_WORD_SIZE == 64
            #define MP_POINT_SIZE (200)
            #define MP_DIGITS_BUFFER_SIZE_0 (MP_DIGIT_SIZE * 18 * 4)
            #define MP_DIGITS_BUFFER_SIZE_1 (MP_DIGIT_SIZE * (2 * 4 * 6))
            #define MP_DIGITS_BUFFER_SIZE_2 (MP_DIGIT_SIZE * (2 * 4 * 6))
            #define MP_MONTGOMERY_SIZE (sizeof(int64_t) * 2 * 8)
        #else
            #define MP_POINT_SIZE (220)
            #define MP_DIGITS_BUFFER_SIZE_0 (MP_DIGIT_SIZE * 18 * 9)
            #define MP_DIGITS_BUFFER_SIZE_1 (MP_DIGIT_SIZE * (4 * 9 + 3))
            #define MP_DIGITS_BUFFER_SIZE_2 (MP_DIGIT_SIZE * (2 * 9 * 6))
            #define MP_MONTGOMERY_SIZE (sizeof(int64_t) * 2 * 8)
        #endif
    #endif /* WOLFBOOT_SIGN_ECC256 */
    #ifdef WOLFBOOT_SIGN_ECC384
        #define MP_SCHEME "SP ECC384"
        #define MP_CURVE_SPECS_SIZE (104)
        #ifdef WOLFSSL_SP_ARM_CORTEX_M_ASM
            #define MP_POINT_SIZE (292)
            #define MP_DIGITS_BUFFER_SIZE_0 (MP_DIGIT_SIZE * 18 * 12)
            #define MP_DIGITS_BUFFER_SIZE_1 (MP_DIGIT_SIZE * 2 * 12 * 6)
            #define MP_MONTGOMERY_SIZE (sizeof(int64_t) * 12)
        #elif SP_WORD_SIZE == 64
            #define MP_POINT_SIZE (344)
            #define MP_DIGITS_BUFFER_SIZE_0 (MP_DIGIT_SIZE * 18 * 7)
            #define MP_DIGITS_BUFFER_SIZE_1 (MP_DIGIT_SIZE * (2 * 7 * 6))
            #define MP_DIGITS_BUFFER_SIZE_2 (MP_DIGIT_SIZE * (2 * 7 * 6))
            #define MP_MONTGOMERY_SIZE (sizeof(int64_t) * 2 * 12)
        #else
            #define MP_POINT_SIZE (364)
            #define MP_DIGITS_BUFFER_SIZE_0 (MP_DIGIT_SIZE * 18 * 15)
            #define MP_DIGITS_BUFFER_SIZE_1 (MP_DIGIT_SIZE * (4 * 15 + 3))
            #define MP_DIGITS_BUFFER_SIZE_2 (MP_DIGIT_SIZE * (2 * 15 * 6))
            #define MP_MONTGOMERY_SIZE (sizeof(int64_t) * 2 * 12)
        #endif
    #endif /* WOLFBOOT_SIGN_ECC384 */
    #ifdef WOLFBOOT_SIGN_ECC521
        #define MP_SCHEME "SP ECC521"
        #define MP_CURVE_SPECS_SIZE (144)
        #ifdef WOLFSSL_SP_ARM_CORTEX_M_ASM
            #define MP_POINT_SIZE (412)
            #define MP_DIGITS_BUFFER_SIZE_0 (MP_DIGIT_SIZE * 18 * 17)
            #define MP_DIGITS_BUFFER_SIZE_1 (MP_DIGIT_SIZE * 2 * 17 * 6)
            #define MP_MONTGOMERY_SIZE (sizeof(int64_t) * 12)
        #elif SP_WORD_SIZE == 64
            #define MP_POINT_SIZE (440)
            #define MP_DIGITS_BUFFER_SIZE_0 (MP_DIGIT_SIZE * 18 * 9)
            #define MP_DIGITS_BUFFER_SIZE_1 (MP_DIGIT_SIZE * (2 * 9 * 6))
            #define MP_DIGITS_BUFFER_SIZE_2 (MP_DIGIT_SIZE * (2 * 9 * 6))
            #define MP_MONTGOMERY_SIZE (sizeof(int64_t) * 2 * 12)
        #else
            #define MP_POINT_SIZE (508)
            #define MP_DIGITS_BUFFER_SIZE_0 (MP_DIGIT_SIZE * 18 * 21)
            #define MP_DIGITS_BUFFER_SIZE_1 (MP_DIGIT_SIZE * (4 * 21 + 3))
            #define MP_DIGITS_BUFFER_SIZE_2 (MP_DIGIT_SIZE * (2 * 21 * 6))
            #define MP_MONTGOMERY_SIZE (sizeof(int64_t) * 2 * 12)
        #endif
    #endif /* WOLFBOOT_SIGN_ECC521 */
    #ifdef WOLFSSL_SP_MATH_ALL
        #define MP_CURVE_SPECS_ALL_SIZE (MP_CURVE_SPECS_SIZE * 5)
        static uint8_t mp_curve_specs_all[MP_CURVE_SPECS_ALL_SIZE];
        static uint8_t ecc_point_dyn_0[sizeof(ecc_point)];
        static uint8_t ecc_point_dyn_1[sizeof(ecc_point)];
        static uint8_t ecc_point_dyn_2[sizeof(ecc_point)];
        static uint8_t ecc_point_dyn_3[sizeof(ecc_point)];
        static uint8_t ecc_point_dyn_4[sizeof(ecc_point)];
    #endif
    #ifndef WC_NO_CACHE_RESISTANT
    static uint8_t mp_points_3[MP_POINT_SIZE];
    #endif
    static uint8_t mp_points_0[MP_POINT_SIZE * 2];
    static uint8_t mp_points_1[MP_POINT_SIZE * 3];
    /* x86_64 SP always uses win_add_sub with 33+2 precomputed points,
     * even when WOLFSSL_SP_SMALL is defined */
    #if SP_WORD_SIZE == 64
    static uint8_t mp_points_2[MP_POINT_SIZE * (33 + 2)];
    #else
    static uint8_t mp_points_2[MP_POINT_SIZE * (16 + 1)];
    #endif
    static uint8_t mp_digits_buffer_0[MP_DIGITS_BUFFER_SIZE_0];
    static uint8_t mp_digits_buffer_1[MP_DIGITS_BUFFER_SIZE_1];
    #if !defined(WOLFSSL_SP_ARM_CORTEX_M_ASM) && (defined(WOLFBOOT_SIGN_ECC256) || defined(WOLFBOOT_SIGN_ECC384) || defined(WOLFBOOT_SIGN_ECC521))
    static uint8_t mp_digits_buffer_2[MP_DIGITS_BUFFER_SIZE_2];
    static uint8_t mp_montgomery[MP_MONTGOMERY_SIZE];
    #elif defined(WOLFBOOT_SIGN_ECC384) || defined (WOLFBOOT_SIGN_ECC521)
    static uint8_t mp_montgomery[MP_MONTGOMERY_SIZE];
    #endif
#else
    /* TFM */
    #define MP_INT_TYPE_SIZE ((sizeof (fp_int)))
    #ifdef WOLFBOOT_SIGN_ECC256
        #define MP_SCHEME "TFM ECC256"
        #define MP_CURVE_SPECS_SIZE (MP_INT_TYPE_SIZE)
        #define MP_CURVE_FIELD_COUNT_SIZE (380)
        #ifndef _LP64
            #define ECC_POINT_SIZE (232)
            #define MP_INT_BUFFER_SIZE_1 (MP_INT_TYPE_SIZE * 6)
        #else
            #define ECC_POINT_SIZE (320)
            #define MP_INT_BUFFER_SIZE_1 (MP_INT_TYPE_SIZE * 6)
        #endif
        #define MP_INT_BUFFER_SIZE (MP_INT_TYPE_SIZE * 6)
        #define MP_DIGIT_BUFFER_MONT_SIZE (sizeof(fp_digit)*(FP_SIZE + 1))
    #endif
    #ifdef WOLFBOOT_SIGN_ECC384
        #define MP_SCHEME "TFM ECC384"
        #define MP_CURVE_SPECS_SIZE (MP_INT_TYPE_SIZE)
        #define MP_CURVE_FIELD_COUNT_SIZE (380)
        #ifndef _LP64
            #define ECC_POINT_SIZE (412)
        #else
            #define ECC_POINT_SIZE (512)
        #endif
        #define MP_INT_BUFFER_SIZE (MP_INT_TYPE_SIZE * 6)
        #define MP_INT_BUFFER_SIZE_1 (MP_INT_TYPE_SIZE * 6)
        #define MP_DIGIT_BUFFER_MONT_SIZE (sizeof(fp_digit)*(FP_SIZE + 1))
    #endif
    #ifdef WOLFBOOT_SIGN_ECC521
        #define MP_SCHEME "TFM ECC521"
        #define MP_CURVE_SPECS_SIZE (MP_INT_TYPE_SIZE)
        #define MP_CURVE_FIELD_COUNT_SIZE (380)
        #ifndef _LP64
            #define ECC_POINT_SIZE (520)
        #else
            #define ECC_POINT_SIZE (608)
        #endif
        #define MP_INT_BUFFER_SIZE (MP_INT_TYPE_SIZE * 6)
        #define MP_INT_BUFFER_SIZE_1 (MP_INT_TYPE_SIZE * 6)
        #define MP_DIGIT_BUFFER_MONT_SIZE (sizeof(fp_digit)*(FP_SIZE + 1))
    #endif

    static uint8_t mp_curve_field_count[MP_CURVE_FIELD_COUNT_SIZE];
    static uint8_t mp_int_v[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_w[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_u1[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_u2[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_t[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_tmp0[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_tmp1[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_q[MP_INT_TYPE_SIZE * 5];
    static uint8_t ecc_point0[ECC_POINT_SIZE];
    static uint8_t ecc_point1[ECC_POINT_SIZE];
    static uint8_t ecc_point2[ECC_POINT_SIZE];
    static uint8_t ecc_point3[ECC_POINT_SIZE];
    static uint8_t ecc_point4[ECC_POINT_SIZE];
    static uint8_t ecc_point5[ECC_POINT_SIZE];
    static uint8_t mp_buffer0[MP_INT_BUFFER_SIZE];
    #ifdef MP_INT_BUFFER_SIZE_1
    static uint8_t mp_buffer1[MP_INT_BUFFER_SIZE_1];
    #endif
    static uint8_t mp_digits_buffer[MP_DIGIT_BUFFER_MONT_SIZE];
#endif

static uint8_t mp_curve_specs[MP_CURVE_SPECS_SIZE];




static uint32_t sha_block[SHA_SLOT_WORDS];
static struct xmalloc_slot xmalloc_pool[] = {
#if defined(WOLFBOOT_HASH_SHA256) || defined(WOLFBOOT_HASH_SHA384)
    { (uint8_t *)sha_block, sizeof(sha_block), 0 },
#endif
    { (uint8_t *)mp_curve_specs, MP_CURVE_SPECS_SIZE, 0 },
#ifdef WOLFSSL_SP_MATH_ALL
    { (uint8_t *)mp_curve_specs_all, MP_CURVE_SPECS_ALL_SIZE, 0 },
    { (uint8_t *)ecc_point_dyn_0, sizeof(ecc_point), 0 },
    { (uint8_t *)ecc_point_dyn_1, sizeof(ecc_point), 0 },
    { (uint8_t *)ecc_point_dyn_2, sizeof(ecc_point), 0 },
    { (uint8_t *)ecc_point_dyn_3, sizeof(ecc_point), 0 },
    { (uint8_t *)ecc_point_dyn_4, sizeof(ecc_point), 0 },
#endif
#ifndef USE_FAST_MATH
    { (uint8_t *)mp_points_0, MP_POINT_SIZE * 2, 0 },
    #ifdef WOLFSSL_SP_ARM_CORTEX_M_ASM
    { (uint8_t *)mp_points_1, MP_POINT_SIZE * 2, 0 },
        #if defined(WOLFBOOT_SIGN_ECC384) || defined(WOLFBOOT_SIGN_ECC521)
    { (uint8_t *)mp_montgomery, MP_MONTGOMERY_SIZE, 0 },
        #endif
    #else
    { (uint8_t *)mp_points_1, MP_POINT_SIZE * 3, 0 },
    { (uint8_t *)mp_digits_buffer_2, MP_DIGITS_BUFFER_SIZE_2, 0 },
    { (uint8_t *)mp_montgomery, MP_MONTGOMERY_SIZE, 0 },
    #endif
    #if SP_WORD_SIZE == 64
    { (uint8_t *)mp_points_2, MP_POINT_SIZE * (33 + 2), 0 },
    #else
    { (uint8_t *)mp_points_2, MP_POINT_SIZE * (16 + 1), 0 },
    #endif
    { (uint8_t *)mp_digits_buffer_0, MP_DIGITS_BUFFER_SIZE_0, 0},
    { (uint8_t *)mp_digits_buffer_1, MP_DIGITS_BUFFER_SIZE_1, 0},
    #ifndef WC_NO_CACHE_RESISTANT
    { (uint8_t *)mp_points_3, MP_POINT_SIZE, 0 },
    #endif
#else
    { mp_curve_field_count, MP_CURVE_FIELD_COUNT_SIZE, 0},
    { mp_int_v, MP_INT_TYPE_SIZE, 0},
    { mp_int_w, MP_INT_TYPE_SIZE, 0},
    { mp_int_u1, MP_INT_TYPE_SIZE, 0},
    { mp_int_u2, MP_INT_TYPE_SIZE, 0},
    { mp_int_t, MP_INT_TYPE_SIZE, 0},
    { mp_int_tmp0, MP_INT_TYPE_SIZE, 0},
    { mp_int_tmp1, MP_INT_TYPE_SIZE, 0},
    { mp_int_q, MP_INT_TYPE_SIZE * 5, 0},
    { ecc_point0, ECC_POINT_SIZE, 0},
    { ecc_point1, ECC_POINT_SIZE, 0},
    { ecc_point2, ECC_POINT_SIZE, 0},
    { ecc_point3, ECC_POINT_SIZE, 0},
    { ecc_point4, ECC_POINT_SIZE, 0},
    { ecc_point5, ECC_POINT_SIZE, 0},
    { mp_buffer0, MP_INT_BUFFER_SIZE, 0},
    #ifdef MP_INT_BUFFER_SIZE_1
    { mp_buffer1, MP_INT_BUFFER_SIZE_1, 0},
    #endif
    { mp_digits_buffer, MP_DIGIT_BUFFER_MONT_SIZE, 0},
#endif
    { NULL, 0, 0}
};

#elif defined WOLFBOOT_SIGN_ED25519

#define MP_SCHEME "ED25519"
static uint32_t sha_block[SHA_SLOT_WORDS];
static uint32_t sha512_block[SHA512_SLOT_WORDS];

static struct xmalloc_slot xmalloc_pool[] = {
    { (uint8_t *)sha_block, sizeof(sha_block), 0 },
    { (uint8_t *)sha512_block, sizeof(sha512_block), 0 },
    { NULL, 0, 0}
};


#elif defined WOLFBOOT_SIGN_ED448

#include <wolfssl/wolfcrypt/ge_448.h>

#define MP_SCHEME "ED448"
#define GE448_WINDOW_BUF_SIZE 448

static uint32_t aslide[GE448_WINDOW_BUF_SIZE / sizeof(uint32_t)];
static uint32_t bslide[GE448_WINDOW_BUF_SIZE / sizeof(uint32_t)];
static ge448_p2 pi, p2;
static uint32_t sha_block[SHA_SLOT_WORDS];

static struct xmalloc_slot xmalloc_pool[] = {
#if defined(WOLFBOOT_HASH_SHA256) || defined(WOLFBOOT_HASH_SHA384)
    { (uint8_t *)sha_block, sizeof(sha_block), 0 },
#endif
    { (uint8_t *)aslide, GE448_WINDOW_BUF_SIZE, 0 },
    { (uint8_t *)bslide, GE448_WINDOW_BUF_SIZE, 0 },
    { (uint8_t *)&pi, sizeof(ge448_p2), 0 },
    { (uint8_t *)&p2, sizeof(ge448_p2), 0},
    { NULL, 0, 0}
};




#elif defined(WOLFBOOT_SIGN_SM2)

/* SM2 (wolfsm). Only the SP implementation has a bounded allocation
 * pattern: the generic (FAST_MATH / SP_MATH_ALL) verifier allocates ECC
 * points on the heap. */
#ifndef WOLFSSL_SP_SM2
    #error "WOLFBOOT_SMALL_STACK with SIGN=SM2 requires SPMATH=1"
#endif

/* Allocation sequence of one verification:
 *  1. wc_ecc_sm2_create_digest(): wc_HashAlg + two (ordinate + 1) buffers,
 *     all released before step 2.
 *  2. sp_ecc_verify_sm2_256(): digits (20 * N) and two points, held while
 *     - sp_256_ecc_mulmod_base_sm2: point table + scratch digits, then
 *     - sp_256_ecc_mulmod_sm2: point table + scratch digits (+ one point
 *       for the cache-resistant ladder on the 32-bit asm and RISC-V code).
 * Step 1 reuses the step 2 slots. N is the number of sp_digit words of a
 * 256-bit value in the selected SP implementation.
 * The pattern and sizes were measured per SP implementation with a harness
 * linking this allocator (QEMU mps2-an386/an385 for the Cortex-M4 and
 * Thumb asm, host for C32/C64/ARM64). */
#include <wolfssl/wolfcrypt/hash.h>

#define MP_SCHEME "SP SM2"
#if defined(WOLFSSL_SP_ARM_CORTEX_M_ASM) || \
    defined(WOLFSSL_SP_ARM_THUMB_ASM) || defined(WOLFSSL_SP_ARM32_ASM)
    #define SM2_SP_WORDS 8
    #define SM2_SP_TABLE_POINTS (16 + 1)
    #define SM2_SP_EXTRA_POINT
#elif defined(WOLFSSL_SP_RISCV64_ASM)
    #define SM2_SP_WORDS 4
    #define SM2_SP_TABLE_POINTS (16 + 1)
    #define SM2_SP_EXTRA_POINT
#elif defined(WOLFSSL_SP_ARM64_ASM) || defined(WOLFSSL_SP_X86_64_ASM)
    #define SM2_SP_WORDS 4
    #define SM2_SP_TABLE_POINTS (33 + 2)
#elif SP_WORD_SIZE == 64
    /* sp_sm2_c64.c */
    #define SM2_SP_WORDS 5
    #define SM2_SP_TABLE_POINTS 3
    #define SM2_SP_SMALL_TMP
#else
    /* sp_sm2_c32.c */
    #define SM2_SP_WORDS 9
    #define SM2_SP_TABLE_POINTS 3
    #define SM2_SP_SMALL_TMP
#endif
/* sp_point_256: x, y, z (2 * N words each) and the infinity flag. */
#define SM2_POINT_SIZE (MP_DIGIT_SIZE * (6 * SM2_SP_WORDS + 1))
#define SM2_VERIFY_DIGITS_SIZE (MP_DIGIT_SIZE * 20 * SM2_SP_WORDS)
#define SM2_MULMOD_TMP_SIZE (MP_DIGIT_SIZE * 2 * SM2_SP_WORDS * 6)
#define SM2_SMALL_TMP_SIZE (MP_DIGIT_SIZE * (4 * SM2_SP_WORDS + 3))

#if defined(WOLFSSL_SP_ARM_CORTEX_M_ASM) || \
    defined(WOLFSSL_SP_ARM_THUMB_ASM) || defined(WOLFSSL_SP_ARM32_ASM)
    #if SP_WORD_SIZE != 32
        #error "SM2 xmalloc pool: unexpected SP word size"
    #endif
#endif

static uint8_t sm2_verify_digits[SM2_VERIFY_DIGITS_SIZE];
static uint8_t sm2_verify_points[SM2_POINT_SIZE * 2];
static uint8_t sm2_table_points[SM2_POINT_SIZE * SM2_SP_TABLE_POINTS];
static uint8_t sm2_mulmod_tmp[SM2_MULMOD_TMP_SIZE];
#if defined(SM2_SP_EXTRA_POINT) && !defined(WC_NO_CACHE_RESISTANT)
static uint8_t sm2_extra_point[SM2_POINT_SIZE];
#endif
#ifdef SM2_SP_SMALL_TMP
static uint8_t sm2_small_tmp[SM2_SMALL_TMP_SIZE];
#endif

/* wc_ecc_sm2_create_digest() needs a wc_HashAlg and two 33-byte buffers at
 * the same time; make sure the slots above can hold them. */
typedef char sm2_hash_slot_check[
    (SM2_VERIFY_DIGITS_SIZE >= sizeof(wc_HashAlg)) ? 1 : -1];

static struct xmalloc_slot xmalloc_pool[] = {
    { sm2_verify_digits, sizeof(sm2_verify_digits), 0 },
    { sm2_verify_points, sizeof(sm2_verify_points), 0 },
    { sm2_table_points, sizeof(sm2_table_points), 0 },
    { sm2_mulmod_tmp, sizeof(sm2_mulmod_tmp), 0 },
#if defined(SM2_SP_EXTRA_POINT) && !defined(WC_NO_CACHE_RESISTANT)
    { sm2_extra_point, sizeof(sm2_extra_point), 0 },
#endif
#ifdef SM2_SP_SMALL_TMP
    { sm2_small_tmp, sizeof(sm2_small_tmp), 0 },
#endif
    { NULL, 0, 0}
};

#elif defined(WOLFBOOT_SIGN_RSA2048) || defined(WOLFBOOT_SIGN_RSA4096) || \
      defined(WOLFBOOT_SIGN_RSA3072) || \
      defined(WOLFBOOT_SIGN_RSAPSS2048) || defined(WOLFBOOT_SIGN_RSAPSS4096) || \
      defined(WOLFBOOT_SIGN_RSAPSS3072)

#if defined(WOLFBOOT_HASH_SHA256) || defined(WOLFBOOT_HASH_SHA384)
static uint32_t sha_block[SHA_SLOT_WORDS];
#endif

#ifndef _LP64
#define ASNCHECK_BUF_SIZE (224)
#else
#define ASNCHECK_BUF_SIZE (320)
#endif
static uint8_t asncheck_buf[ASNCHECK_BUF_SIZE];

#ifndef USE_FAST_MATH
    #if defined(WOLFBOOT_SIGN_RSA2048) || defined(WOLFBOOT_SIGN_RSAPSS2048)
        #define MP_SCHEME "SP RSA2048"
        #define MP_INT_DYNAMIC_SIZE MP_INT_SIZEOF(MP_BITS_CNT(2048))
        #define MP_BIGINT_MODEXP_SIZE (MP_INT_DYNAMIC_SIZE * 4)
        #define MP_BIGINT_DIV_SIZE (MP_INT_DYNAMIC_SIZE * 3)
        #define MP_BIGINT_MUL_SIZE (MP_INT_DYNAMIC_SIZE - sizeof(sp_int_digit))
        #ifdef WOLFSSL_SP_ARM_CORTEX_M_ASM
            #define MPDIGIT_BUF0_SIZE (MP_DIGIT_SIZE * 64 * 5)
        #else
            #define MPDIGIT_BUF0_SIZE (MP_DIGIT_SIZE * 72 * 5)
            #define MPDIGIT_BUF1_SIZE (MP_DIGIT_SIZE * (72 * 4 + 3))
            static uint8_t mp_digit_buf1[MPDIGIT_BUF1_SIZE];
        #endif
    #elif defined(WOLFBOOT_SIGN_RSA3072) || defined(WOLFBOOT_SIGN_RSAPSS3072)
        #define MP_SCHEME "SP RSA3072"
        #define MP_INT_DYNAMIC_SIZE MP_INT_SIZEOF(MP_BITS_CNT(3072))
        #define MP_BIGINT_MODEXP_SIZE (MP_INT_DYNAMIC_SIZE * 4)
        #define MP_BIGINT_DIV_SIZE (MP_INT_DYNAMIC_SIZE * 3)
        #define MP_BIGINT_MUL_SIZE (MP_INT_DYNAMIC_SIZE - sizeof(sp_int_digit))
        #ifdef WOLFSSL_SP_ARM_CORTEX_M_ASM
            #define MPDIGIT_BUF0_SIZE (MP_DIGIT_SIZE * 96 * 5)
        #else
            #define MPDIGIT_BUF0_SIZE (MP_DIGIT_SIZE * 106 * 5)
            #define MPDIGIT_BUF1_SIZE (MP_DIGIT_SIZE * (106 * 4 + 3))
            static uint8_t mp_digit_buf1[MPDIGIT_BUF1_SIZE];
        #endif
    #else
        #define MP_SCHEME "SP RSA4096"
        #define MP_INT_DYNAMIC_SIZE MP_INT_SIZEOF(MP_BITS_CNT(4096))
        #define MP_BIGINT_MODEXP_SIZE (MP_INT_DYNAMIC_SIZE * 4)
        #define MP_BIGINT_DIV_SIZE (MP_INT_DYNAMIC_SIZE * 3)
        #define MP_BIGINT_MUL_SIZE (MP_INT_DYNAMIC_SIZE - sizeof(sp_int_digit))
        #ifdef WOLFSSL_SP_ARM_CORTEX_M_ASM
            #define MPDIGIT_BUF0_SIZE (MP_DIGIT_SIZE * 128 * 5)
        #else
            #define MPDIGIT_BUF0_SIZE (MP_DIGIT_SIZE * 142 * 5)
            #define MPDIGIT_BUF1_SIZE (MP_DIGIT_SIZE * (142 * 4 + 3))
            static uint8_t mp_digit_buf1[MPDIGIT_BUF1_SIZE];
        #endif
    #endif
    static uint8_t mp_int_dynamic[MP_INT_DYNAMIC_SIZE];
    static uint8_t mp_bigint_modexp[MP_BIGINT_MODEXP_SIZE];
    static uint8_t mp_bigint_div[MP_BIGINT_DIV_SIZE];
    static uint8_t mp_bigint_mul[MP_BIGINT_MUL_SIZE];
    static uint8_t mp_digit_buf0[MPDIGIT_BUF0_SIZE];
    static struct xmalloc_slot xmalloc_pool[] = {
    #if defined(WOLFBOOT_HASH_SHA256) || defined(WOLFBOOT_HASH_SHA384)
        { (uint8_t *)sha_block, sizeof(sha_block), 0 },
    #endif
        { asncheck_buf, ASNCHECK_BUF_SIZE, 0 },
        { mp_int_dynamic, MP_INT_DYNAMIC_SIZE, 0 },
        { mp_bigint_modexp, MP_BIGINT_MODEXP_SIZE, 0 },
        { mp_bigint_div, MP_BIGINT_DIV_SIZE, 0 },
        { mp_bigint_mul, MP_BIGINT_MUL_SIZE, 0 },
        { mp_digit_buf0, MPDIGIT_BUF0_SIZE, 0},
    #ifndef WOLFSSL_SP_ARM_CORTEX_M_ASM
        { mp_digit_buf1, MPDIGIT_BUF1_SIZE, 0},
    #endif
        { NULL, 0, 0}
    };
#else /* Old tom's Fast math (tfm.c) */
    #define MP_SCHEME "TFM RSA"
    #define MP_INT_TYPE_SIZE (sizeof(mp_int))
    #define MP_MONT_REDUCE_BUF_SIZE (sizeof(fp_digit)*(FP_SIZE + 1))
    static uint8_t mp_int_buffer0[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_buffer1[MP_INT_TYPE_SIZE * 3];
    static uint8_t mp_int_buffer2[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_buffer3[MP_INT_TYPE_SIZE];
    static uint8_t mp_int_buffer4[MP_INT_TYPE_SIZE * 5];
    static uint8_t mp_mont_reduce_buffer[MP_MONT_REDUCE_BUF_SIZE];
    static struct xmalloc_slot xmalloc_pool[] = {
    #if defined(WOLFBOOT_HASH_SHA256) || defined(WOLFBOOT_HASH_SHA384)
        { (uint8_t *)sha_block, sizeof(sha_block), 0 },
    #endif
        { asncheck_buf, ASNCHECK_BUF_SIZE, 0 },
        { mp_int_buffer0, MP_INT_TYPE_SIZE, 0},
        { mp_int_buffer1, MP_INT_TYPE_SIZE * 3, 0},
        { mp_int_buffer2, MP_INT_TYPE_SIZE, 0},
        { mp_int_buffer3, MP_INT_TYPE_SIZE, 0},
        { mp_int_buffer4, MP_INT_TYPE_SIZE * 5, 0},
        { mp_mont_reduce_buffer, MP_MONT_REDUCE_BUF_SIZE, 0 },
        { NULL, 0, 0}
    };
#endif

#elif defined(WOLFBOOT_NO_SIGN) || defined(WOLFBOOT_SIGN_XMSS) || \
      defined(WOLFBOOT_SIGN_LMS)

#define MP_SCHEME "NONE"
static uint32_t sha_block[SHA_SLOT_WORDS];
static struct xmalloc_slot xmalloc_pool[] = {
#if defined(WOLFBOOT_HASH_SHA256) || defined(WOLFBOOT_HASH_SHA384)
    { (uint8_t *)sha_block, sizeof(sha_block), 0 },
#endif
    { NULL, 0, 0}
};

#else
#   error "No signing scheme selected."
#endif

#ifdef WOLFBOOT_DEBUG_MALLOC
    static void dump_pool(void)
    {
        size_t i;
        for (i=0; i<sizeof(xmalloc_pool)/sizeof(struct xmalloc_slot); i++) {
            printf("Addr %p, Size %d, In Use %d\n",
                xmalloc_pool[i].addr,
                xmalloc_pool[i].size,
                xmalloc_pool[i].in_use);
        }
    }
#endif


void* XMALLOC(size_t n, void* heap, int type)
{
    int i = 0;
    int best = -1;

#ifdef WOLFBOOT_DEBUG_MALLOC
    static int detect_init = 0;
    if (detect_init++ == 0) {
        printf("MP_SCHEME %s\n", MP_SCHEME);
        printf("MP_DIGIT %d\n", (int)MP_DIGIT_SIZE);
        dump_pool();
    }
    printf("MALLOC: Type %d, Size %zd", type, n);
#endif

    while (xmalloc_pool[i].addr) {
        if ((xmalloc_pool[i].in_use == 0) && (n <= xmalloc_pool[i].size)) {
            if ((best < 0) || (xmalloc_pool[i].size < xmalloc_pool[best].size)) {
                best = i;
            }
        }
        i++;
    }

    if (best >= 0) {
        xmalloc_pool[best].in_use++;
    #ifdef WOLFBOOT_DEBUG_MALLOC
        printf(" Index %d, Ptr %p\n", best, xmalloc_pool[best].addr);
    #endif
        return xmalloc_pool[best].addr;
    }

    (void)heap;
    (void)type;
#ifdef WOLFBOOT_DEBUG_MALLOC
    printf(" OUT OF MEMORY!\n");
    dump_pool();
#endif
    return NULL;
}

void XFREE(void *ptr, void *heap, int type)
{
    int i = 0;
#ifdef WOLFBOOT_DEBUG_MALLOC
    printf("FREE: Type %d, Ptr %p\n", type, ptr);
#endif
    while (xmalloc_pool[i].addr) {
        if ((ptr == (void *)(xmalloc_pool[i].addr)) && xmalloc_pool[i].in_use) {
            /* Scrub the slot before releasing it: it may hold crypto
             * workspace (hash blocks, signature verification state). */
            wc_ForceZero(xmalloc_pool[i].addr, xmalloc_pool[i].size);
            xmalloc_pool[i].in_use = 0;
            return;
        }
        i++;
    }
    (void)heap;
    (void)type;
}

#endif /* WOLFBOOT_SMALL_STACK */
