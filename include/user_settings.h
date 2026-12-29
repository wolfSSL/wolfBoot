/* user_settings.h
 *
 * Custom configuration for wolfCrypt/wolfSSL.
 * Enabled via WOLFSSL_USER_SETTINGS.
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
#ifndef _WOLFBOOT_USER_SETTINGS_H_
#define _WOLFBOOT_USER_SETTINGS_H_

#ifdef WOLFBOOT_PKCS11_APP
# include "test-app/wcs/user_settings.h"
#else

#include <target.h>

/* System */
#define WOLFSSL_GENERAL_ALIGNMENT 4
#define SINGLE_THREADED
#define WOLFSSL_USER_MUTEX /* avoid wc_port.c wc_InitAndAllocMutex */
#if !(defined WOLFBOOT_ENABLE_WOLFHSM_SERVER && \
        defined(WOLFBOOT_CERT_CHAIN_VERIFY))
#define WOLFCRYPT_ONLY
#endif
#define SIZEOF_LONG_LONG 8
#define HAVE_EMPTY_AGGREGATES 0
#define HAVE_ANONYMOUS_INLINE_AGGREGATES 0

#ifdef HAVE_FIPS
    /* wolfCrypt FIPS 140-3 module boundary algorithm set. FIPS requires the
     * whole validated module (all approved algorithms) to be present so the
     * power-on self-tests and in-core integrity check operate. See
     * docs/FIPS.md. Enabled via FIPS=1 (-DHAVE_FIPS in options.mk). */
    /* WOLFSSL_FIPS_READY selects the evaluation "FIPS-ready" bundle and forces
     * HAVE_FIPS_VERSION 7 (settings.h). Gated on WOLFBOOT_FIPS_READY (set by
     * FIPS_READY=1, the default) so a production build with the licensed
     * validated bundle (FIPS_READY=0) keeps the bundle's own declared version. */
    #ifdef WOLFBOOT_FIPS_READY
        #define WOLFSSL_FIPS_READY
    #endif
    /* Single-threaded: the FIPS POST runs at init before any other access, so
     * the module's thread-local state is a plain global (no pthread TLS). */
    #define NO_THREAD_LS
    /* wolfBoot's bare-metal startup does not run C constructors (.init_array),
     * so the FIPS module's power-on self-test entry (fipsEntry) must be a
     * normal callable function that wolfBoot invokes explicitly at startup. */
    #define NO_ATTRIBUTE_CONSTRUCTOR
    #define WOLFSSL_BASE16          /* fips_test.c hash hex encode/decode */
    #define WOLFSSL_BASE64_ENCODE
    #define WOLFSSL_SHA224
    #define WOLFSSL_SHA384
    #define WOLFSSL_SHA512
    #define WOLFSSL_SHA3
    #define HAVE_AESGCM
    #define HAVE_AESCCM
    #define HAVE_AES_ECB          /* AES CAST uses wc_AesEcbEncrypt */
    #define HAVE_AES_CBC          /* AES-CBC CAST */
    #ifndef WOLFSSL_AES_COUNTER
        #define WOLFSSL_AES_COUNTER
    #endif
    #ifndef WOLFSSL_AES_DIRECT
        #define WOLFSSL_AES_DIRECT
    #endif
    #define WOLFSSL_AES_CFB
    #define WOLFSSL_AES_OFB
    #define WOLFSSL_AES_XTS
    #define WOLFSSL_CMAC
    #define HAVE_HKDF
    #define HAVE_ECC
    #define WOLFSSL_ECDSA_SET_K
    #define WOLFSSL_VALIDATE_ECC_IMPORT
    #define WOLFSSL_VALIDATE_ECC_KEYGEN
    #define WOLFSSL_KEY_GEN
    #define WOLFSSL_PUBLIC_MP
    #define WOLFSSL_SP_MATH_ALL
    /* With ARMv8 asm in the module (options.mk), use the ARM64 SP ECC code. */
    #if defined(__aarch64__) && defined(WOLFSSL_ARMASM)
        #define WOLFSSL_HAVE_SP_ECC
    #endif
    /* 64-bit SP digits: the word-size gate below keys off
     * WOLFSSL_HAVE_SP_ECC/RSA, which the FIPS build does not set, so ECDSA
     * verify would otherwise use 32-bit limbs. */
    /* Key the 64-bit limb selection off the compiler macro __x86_64__ as well
     * as ARCH_x86_64: ARCH=sim emits only ARCH_SIM, so sim-fips on an x86_64
     * host would otherwise fall back to 32-bit SP limbs. */
    #if !defined(SP_WORD_SIZE) && \
        (defined(__aarch64__) || defined(ARCH_RISCV64) || \
         ((defined(ARCH_x86_64) || defined(__x86_64__)) && \
          !defined(FORCE_32BIT)))
        #define HAVE___UINT128_T
        #define SP_WORD_SIZE 64
    #endif
    /* FIPS DRBG entropy seed source. The RNG must NOT be disabled in FIPS mode
     * (see the undef block below which removes WC_NO_RNG/WC_NO_HASHDRBG). The
     * seed is a HAL hook: every FIPS target implements
     *   int wolfBoot_fips_seed(unsigned char* output, unsigned int sz);
     * (e.g. /dev/urandom on sim in hal/sim.c, the BCM2711 RNG200 TRNG on CM4 in
     * the HAL). A new FIPS target just provides this function in its HAL - no
     * wolfCrypt settings edit needed (a missing implementation is a clear link
     * error). Allow a target to pre-define CUSTOM_RAND_GENERATE_SEED to opt out. */
    #ifndef CUSTOM_RAND_GENERATE_SEED
        #define CUSTOM_RAND_GENERATE_SEED wolfBoot_fips_seed
        #ifndef __ASSEMBLER__
        extern int wolfBoot_fips_seed(unsigned char* output, unsigned int sz);
        #endif
    #endif
#endif /* HAVE_FIPS */

/* TI C2000 C28x: word-addressed, 16-bit int, CHAR_BIT==16.  wolfCrypt's
 * WOLFSSL_WIDE_BYTE support auto-enables on __TMS320C28XX__; configure the
 * integer widths, pull in <limits.h> (for CHAR_BIT and sp_int size detection),
 * and disable asm/inline paths that don't apply. */
#if defined(WOLFBOOT_ARCH_C2000) || defined(__TMS320C28XX__)
#   undef  SIZEOF_LONG
#   define SIZEOF_LONG 4
#   undef  HAVE_LIMITS_H
#   define HAVE_LIMITS_H
#   undef  WC_16BIT_CPU
#   define WC_16BIT_CPU
#   undef  WOLFSSL_GENERAL_ALIGNMENT
#   define WOLFSSL_GENERAL_ALIGNMENT 2
#   undef  WOLFSSL_NO_ASM
#   define WOLFSSL_NO_ASM
#   undef  WC_SHA3_NO_ASM
#   define WC_SHA3_NO_ASM
    /* cl2000 treats plain inline as C99 extern-inline, leaving misc.c helpers
     * unresolved at link; make them ordinary extern functions (misc.o linked). */
#   undef  NO_INLINE
#   define NO_INLINE
#   undef  WOLFSSL_SP_ALLOW_16BIT_CPU
#   define WOLFSSL_SP_ALLOW_16BIT_CPU
#   undef  WOLFSSL_SP_NO_MALLOC
#   define WOLFSSL_SP_NO_MALLOC
#endif

/* Stdlib Types */
#define CTYPE_USER /* don't let wolfCrypt types.h include ctype.h */

#ifndef WOLFSSL_ARMASM
/* Not when preprocessing a .S: this header is pulled into wolfSSL's generated
 * assembly (riscv64 and others) via libwolfssl_sources_asm.h, and a C
 * declaration reaching the assembler is a syntax error.  The macros below are
 * harmless there; only the prototypes need hiding. */
#ifndef __ASSEMBLER__
#ifndef toupper
extern int toupper(int c);
#endif
#ifndef tolower
extern int tolower(int c);
#endif
#endif /* !__ASSEMBLER__ */
#define XTOUPPER(c)     toupper((c))
#define XTOLOWER(c)     tolower((c))
#endif

#ifdef USE_FAST_MATH
    /* WC_NO_HARDEN suits verify-only builds, which do public-key
     * operations only. Secure-mode worlds (TZ_PSA/PKCS11/FWTPM/WOLFHSM)
     * process private keys in software, so they keep the timing-
     * resistant TFM path. Hardware DICE (WOLFBOOT_DICE_HW) only moves the
     * DICE attestation key to the crypto engine; the secure PSA service
     * still runs software RSA/ECC on keys created or imported through the
     * IPC, so it needs the hardening too. TPM seal/keystore builds run
     * ephemeral ECDH in software to salt parameter-encryption sessions,
     * so they need the hardened path as well. */
#   if defined(WOLFCRYPT_SECURE_MODE) || defined(WOLFBOOT_TPM_SEAL) || \
        defined(WOLFBOOT_TPM_KEYSTORE)
#       define TFM_TIMING_RESISTANT
#   else
        /* tfm.c never tests WC_NO_HARDEN, so dropping it alone changes
         * no code and only un-silences an advisory that -Werror turns
         * into a build failure. */
#       define WC_NO_HARDEN
#   endif
#endif

#if defined(WOLFBOOT_TPM_KEYSTORE) || defined(WOLFBOOT_TPM_SEAL)
    /* TPM Parameter Encryption */
#   define WOLFBOOT_TPM_PARMENC /* used in this file to gate features */
#endif

#ifdef WOLFCRYPT_SECURE_MODE
    int hal_trng_get_entropy(unsigned char *out, unsigned len);
    #define CUSTOM_RAND_GENERATE_SEED hal_trng_get_entropy
#endif

/* Algorithm inclusion union.
 * An algorithm's wolfCrypt code is compiled in when it is the primary
 * (WOLFBOOT_SIGN_*), secondary (WOLFBOOT_SIGN_SECONDARY_*), or auxiliary
 * (WOLFBOOT_AUX_PK_* / WOLFBOOT_AUX_HASH_*, from the AUX_PK_ALGOS and
 * AUX_HASH_ALGOS build options) algorithm. Auxiliary algorithms serve
 * features like cert-chain verification and TPM; they are never used to
 * verify image signatures, which stay keyed on WOLFBOOT_SIGN_*.
 * The WOLFBOOT_ENABLE_* macros below are internal to this file. */
#if defined(WOLFBOOT_SIGN_ECC256) || defined(WOLFBOOT_SIGN_SECONDARY_ECC256) \
    || defined(WOLFBOOT_AUX_PK_ECC256)
#   define WOLFBOOT_ENABLE_PK_ECC256
#endif
#if defined(WOLFBOOT_SIGN_ECC384) || defined(WOLFBOOT_SIGN_SECONDARY_ECC384) \
    || defined(WOLFBOOT_AUX_PK_ECC384)
#   define WOLFBOOT_ENABLE_PK_ECC384
#endif
#if defined(WOLFBOOT_SIGN_ECC521) || defined(WOLFBOOT_SIGN_SECONDARY_ECC521) \
    || defined(WOLFBOOT_AUX_PK_ECC521)
#   define WOLFBOOT_ENABLE_PK_ECC521
#endif
#if defined(WOLFBOOT_SIGN_RSA2048) || defined(WOLFBOOT_SIGN_SECONDARY_RSA2048) \
    || defined(WOLFBOOT_AUX_PK_RSA2048)
#   define WOLFBOOT_ENABLE_PK_RSA2048
#endif
#if defined(WOLFBOOT_SIGN_RSA3072) || defined(WOLFBOOT_SIGN_SECONDARY_RSA3072) \
    || defined(WOLFBOOT_AUX_PK_RSA3072)
#   define WOLFBOOT_ENABLE_PK_RSA3072
#endif
#if defined(WOLFBOOT_SIGN_RSA4096) || defined(WOLFBOOT_SIGN_SECONDARY_RSA4096) \
    || defined(WOLFBOOT_AUX_PK_RSA4096)
#   define WOLFBOOT_ENABLE_PK_RSA4096
#endif
#if defined(WOLFBOOT_SIGN_RSAPSS2048) || \
    defined(WOLFBOOT_SIGN_SECONDARY_RSAPSS2048) || \
    defined(WOLFBOOT_AUX_PK_RSAPSS2048)
#   define WOLFBOOT_ENABLE_PK_RSAPSS2048
#endif
#if defined(WOLFBOOT_SIGN_RSAPSS3072) || \
    defined(WOLFBOOT_SIGN_SECONDARY_RSAPSS3072) || \
    defined(WOLFBOOT_AUX_PK_RSAPSS3072)
#   define WOLFBOOT_ENABLE_PK_RSAPSS3072
#endif
#if defined(WOLFBOOT_SIGN_RSAPSS4096) || \
    defined(WOLFBOOT_SIGN_SECONDARY_RSAPSS4096) || \
    defined(WOLFBOOT_AUX_PK_RSAPSS4096)
#   define WOLFBOOT_ENABLE_PK_RSAPSS4096
#endif
#if defined(WOLFBOOT_SIGN_ED25519) || defined(WOLFBOOT_SIGN_SECONDARY_ED25519) \
    || defined(WOLFBOOT_AUX_PK_ED25519)
#   define WOLFBOOT_ENABLE_PK_ED25519
#endif
#if defined(WOLFBOOT_SIGN_ED448) || defined(WOLFBOOT_SIGN_SECONDARY_ED448) \
    || defined(WOLFBOOT_AUX_PK_ED448)
#   define WOLFBOOT_ENABLE_PK_ED448
#endif
#if defined(WOLFBOOT_SIGN_SM2)
#   define WOLFBOOT_ENABLE_PK_SM2
#endif

/* Hash inclusion: the primary image hash plus any auxiliary hashes.
 * SHA-256 is the default image hash when no other primary hash is set. */
#if defined(WOLFBOOT_AUX_HASH_SHA256) || \
    (!defined(WOLFBOOT_HASH_SHA384) && !defined(WOLFBOOT_HASH_SHA3_384) && \
     !defined(WOLFBOOT_HASH_SM3))
#   define WOLFBOOT_ENABLE_HASH_SHA256
#endif
#if defined(WOLFBOOT_HASH_SHA384) || defined(WOLFBOOT_AUX_HASH_SHA384)
#   define WOLFBOOT_ENABLE_HASH_SHA384
#endif
#ifdef WOLFBOOT_AUX_HASH_SHA512
#   define WOLFBOOT_ENABLE_HASH_SHA512
#endif
#if defined(WOLFBOOT_HASH_SHA3_384) || defined(WOLFBOOT_AUX_HASH_SHA3)
#   define WOLFBOOT_ENABLE_HASH_SHA3
#endif
/* SM3: the image hash, or pulled in by SM2 whose Z digest is SM3-based. */
#if defined(WOLFBOOT_HASH_SM3) || defined(WOLFBOOT_ENABLE_PK_SM2)
#   define WOLFBOOT_ENABLE_HASH_SM3
#endif

/* SM4: image-encryption cipher (ENCRYPT_WITH_SM4). A pure block cipher in
 * CTR mode - no SP math dependency, unlike SM2. */
#if defined(ENCRYPT_WITH_SM4)
#   define WOLFSSL_SM4
#   define WOLFSSL_SM4_CTR
#endif

/* ED25519 and SHA512 */
#ifdef WOLFBOOT_ENABLE_PK_ED25519
#   define HAVE_ED25519
#   define ED25519_SMALL
#   if !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
#       define NO_ED25519_SIGN
#       define NO_ED25519_EXPORT
#   endif
#   define USE_SLOW_SHA512
#   define WOLFSSL_SHA512
#endif

/* ED448 and SHA3/SHAKE256 */
#ifdef WOLFBOOT_ENABLE_PK_ED448
#   define HAVE_ED448
#   define HAVE_ED448_VERIFY
#   define ED448_SMALL
#   if !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
#       define NO_ED448_SIGN
#       define NO_ED448_EXPORT
#   endif
#   define WOLFSSL_SHA3
#   define WOLFSSL_SHAKE256
#   define WOLFSSL_SHA512
#endif

/* ECC */
#if defined(WOLFBOOT_ENABLE_PK_ECC256) || \
    defined(WOLFBOOT_ENABLE_PK_ECC384) || \
    defined(WOLFBOOT_ENABLE_PK_ECC521) || \
    defined(WOLFBOOT_ENABLE_PK_SM2) || \
    defined(WOLFCRYPT_SECURE_MODE) || \
    defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)

#   define HAVE_ECC
#   define ECC_TIMING_RESISTANT
#   define ECC_USER_CURVES /* enables only 256-bit by default */

    /* Kinetis LTC support */
#   ifdef FREESCALE_USE_LTC
#      define FREESCALE_COMMON
#      define FSL_HW_CRYPTO_MANUAL_SELECTION
#      define FREESCALE_LTC_ECC
#      define FREESCALE_LTC_TFM
#   endif

    /* Some ECC options are disabled to reduce size */
#   if !defined(WOLFCRYPT_SECURE_MODE) && \
       !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK) && \
       !defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) && \
       !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
#       if !defined(WOLFBOOT_TPM) && !defined(HAVE_FIPS)
#          define NO_ECC_SIGN
#          define NO_ECC_DHE
           /* Old GNU RX 4.x miscompiled misc.c 64-bit constant-time ops;
            * newer RX needs them (sp_int.c uses ctMaskLT). */
#          if defined(__RX__) && defined(__GNUC__) && (__GNUC__ < 5)
#              define WOLFSSL_NO_CT_OPS /* don't use constant time ops in misc.c */
#          endif
#          if !defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) && \
              !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
#              define NO_ECC_EXPORT
#              define NO_ECC_KEY_EXPORT
#          endif
#       else
#           define HAVE_ECC_KEY_EXPORT
#       endif
#   else
#       define HAVE_ECC_SIGN
#       define HAVE_ECC_VERIFY
#if !defined(PKCS11_SMALL) && !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK)
#       define HAVE_ECC_CDH
#endif
#       if !defined(USE_FAST_MATH) && !defined(WOLFBOOT_TZ_FWTPM)
#           define WOLFSSL_HAVE_SP_ECC
#       endif
#       if !defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) && \
           !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
#           define WOLFSSL_KEY_GEN
#       endif
#       define HAVE_ECC_KEY_EXPORT
#       define HAVE_ECC_KEY_IMPORT
#   endif

    /* SP MATH */
#   if !defined(USE_FAST_MATH) && !defined(WOLFSSL_SP_MATH_ALL)
#       define WOLFSSL_SP_MATH
#       define WOLFSSL_SP_SMALL
#       define WOLFSSL_HAVE_SP_ECC
#   endif

#define WOLFSSL_PUBLIC_MP

    /* Curve. FIPS keeps P-256: the module's ECDHE self-test is fixed to it. */
#   if defined(WOLFBOOT_ENABLE_PK_ECC256) || defined(WOLFCRYPT_SECURE_MODE) || \
        defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK) || \
        defined(HAVE_FIPS)
#       define HAVE_ECC256
#   endif
#   if defined(WOLFBOOT_ENABLE_PK_ECC384) || \
        defined(WOLFCRYPT_SECURE_MODE) || \
        defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
#       define HAVE_ECC384
#       define WOLFSSL_SP_384
#   endif
    /* ECC521 only enabled if specifically requested (not for tests - too large) */
#   if defined(WOLFBOOT_ENABLE_PK_ECC521) || \
        defined(WOLFCRYPT_SECURE_MODE)
#       define HAVE_ECC521
#       define WOLFSSL_SP_521
#   endif

    /* SM2P256V1 curve and signature scheme come from the wolfsm submodule;
     * the SM3 core (below) is needed by SM2's Z digest.
     * WOLFSSL_SP_SM2 mirrors the SP math model: ecc.c compiles the generic
     * software keygen/point paths out under WOLFSSL_SP_MATH, so the SP curve
     * objects (SM2_SP_OBJS in options.mk) must be in the build; FAST_MATH
     * builds use the generic path and leave it undefined. */
#   ifdef WOLFBOOT_ENABLE_PK_SM2
#       define WOLFSSL_SM2
#       if !defined(USE_FAST_MATH)
#           define WOLFSSL_SP_SM2
#       endif
#   endif

    /* FP MAX BITS */
#   if defined(HAVE_ECC521)
#   define FP_MAX_BITS ((528 * 2))
#   elif defined(HAVE_ECC384)
#   define FP_MAX_BITS ((384 * 2))
#   elif defined(HAVE_ECC256)
#   define FP_MAX_BITS ((256 + 32))
#   endif

#   if !defined(HAVE_ECC256) && !defined(WOLFBOOT_TPM_PARMENC)
#   define NO_ECC256
#   endif

#   if !defined(USE_FAST_MATH) && !defined(WOLFSSL_SP_MATH_ALL)
#      if !defined(HAVE_ECC521)
#      define WOLFSSL_SP_NO_521
#      endif
#      if !defined(HAVE_ECC384)
#      define WOLFSSL_SP_NO_384
#      endif
#      if !defined(HAVE_ECC256)
#      define WOLFSSL_SP_NO_256
#      endif
#   endif
#endif /* WOLFBOOT_ENABLE_PK_ECC521 || WOLFBOOT_ENABLE_PK_ECC384 ||
        * WOLFBOOT_ENABLE_PK_ECC256 || WOLFCRYPT_SECURE_MODE */


/* RSA */
#if defined(WOLFBOOT_ENABLE_PK_RSA2048) || \
    defined(WOLFBOOT_ENABLE_PK_RSA3072) || \
    defined(WOLFBOOT_ENABLE_PK_RSA4096) || \
    defined(WOLFBOOT_ENABLE_PK_RSAPSS2048) || \
    defined(WOLFBOOT_ENABLE_PK_RSAPSS3072) || \
    defined(WOLFBOOT_ENABLE_PK_RSAPSS4096) || \
    (defined(WOLFCRYPT_SECURE_MODE) && (!defined(PKCS11_SMALL)))

    /* RSA blinding protects RSA private-key operations against timing
     * side-channels and requires the wolfCrypt RNG. wolfssl's settings.h
     * rejects the combination WC_RSA_BLINDING + WC_NO_RNG, so only enable
     * blinding in configurations where RNG is available and a private-key
     * RSA op can actually occur. The NS-side test-app of a TZ build
     * inherits WOLFCRYPT_SECURE_MODE but compiles with WC_NO_RNG (its
     * crypto goes via PSA to the secure side) -- the outer WC_NO_RNG
     * guard keeps it from satisfying the inner condition there. */
#   ifndef WC_NO_RNG
#       if defined(WOLFCRYPT_SECURE_MODE) || defined(WOLFBOOT_TPM_PARMENC) || \
           defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
#           define WC_RSA_BLINDING
#       endif
#   endif
#   define WC_RSA_DIRECT
#   define RSA_LOW_MEM
#   define WC_ASN_HASH_SHA256
#   if defined(WOLFBOOT_ENABLE_PK_RSAPSS2048) || \
       defined(WOLFBOOT_ENABLE_PK_RSAPSS3072) || \
       defined(WOLFBOOT_ENABLE_PK_RSAPSS4096)
#       define WC_RSA_PSS
#   endif
#   if !defined(WOLFBOOT_TPM) && !defined(WOLFCRYPT_SECURE_MODE) && \
       !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK) && \
       !defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT)
#       define WOLFSSL_RSA_VERIFY_INLINE
#       define WOLFSSL_RSA_VERIFY_ONLY
#       define WOLFSSL_RSA_PUBLIC_ONLY
        /* With WC_NO_RSA_OAEP set, wolfssl settings.h may strip
         * ConstantCompare (WOLFSSL_NO_CONST_CMP), which ed25519/ed448
         * verify still needs. Keep OAEP when an Ed algo is compiled in. */
#       if !defined(WC_RSA_PSS) && !defined(WOLFBOOT_ENABLE_PK_ED25519) && \
           !defined(WOLFBOOT_ENABLE_PK_ED448)
#           define WC_NO_RSA_OAEP
#       endif
#       define NO_RSA_BOUNDS_CHECK
#   endif
#   if !defined(USE_FAST_MATH) && !defined(WOLFSSL_SP_MATH_ALL)
#       define WOLFSSL_HAVE_SP_RSA
#       define WOLFSSL_SP
#       define WOLFSSL_SP_SMALL
#       define WOLFSSL_SP_MATH
#   endif
    /* Key sizes in use (secure mode serves all of them) */
#   if defined(WOLFBOOT_ENABLE_PK_RSA2048) || \
       defined(WOLFBOOT_ENABLE_PK_RSAPSS2048) || defined(WOLFCRYPT_SECURE_MODE)
#       define WOLFBOOT_ENABLE_RSA2048_SIZE
#   endif
#   if defined(WOLFBOOT_ENABLE_PK_RSA3072) || \
       defined(WOLFBOOT_ENABLE_PK_RSAPSS3072) || defined(WOLFCRYPT_SECURE_MODE)
#       define WOLFBOOT_ENABLE_RSA3072_SIZE
#   endif
#   if defined(WOLFBOOT_ENABLE_PK_RSA4096) || \
       defined(WOLFBOOT_ENABLE_PK_RSAPSS4096) || defined(WOLFCRYPT_SECURE_MODE)
#       define WOLFBOOT_ENABLE_RSA4096_SIZE
#   endif
    /* SP code for each selected size; strip the others */
#   ifdef WOLFBOOT_ENABLE_RSA2048_SIZE
#       define WOLFSSL_SP_2048
#   else
#       define WOLFSSL_SP_NO_2048
#   endif
#   ifdef WOLFBOOT_ENABLE_RSA3072_SIZE
#       define WOLFSSL_SP_3072
#   else
#       define WOLFSSL_SP_NO_3072
#   endif
#   ifdef WOLFBOOT_ENABLE_RSA4096_SIZE
#       define WOLFSSL_SP_4096
#   else
#       define WOLFSSL_SP_NO_4096
#   endif
    /* Math sized for the largest key; any RSA key needs more than any
     * ECC curve enabled above */
#   ifdef FP_MAX_BITS
#       undef FP_MAX_BITS
#   endif
#   if defined(WOLFBOOT_ENABLE_RSA4096_SIZE)
#       define FP_MAX_BITS (4096 * 2)
#       define SP_INT_BITS 4096
#       define RSA_MAX_SIZE 4096
#   elif defined(WOLFBOOT_ENABLE_RSA3072_SIZE)
#       define FP_MAX_BITS (3072 * 2)
#       define SP_INT_BITS 3072
#       define RSA_MAX_SIZE 3072
#   elif defined(WOLFBOOT_ENABLE_RSA2048_SIZE)
#       define FP_MAX_BITS (2048 * 2)
#       define SP_INT_BITS 2048
#       define RSA_MAX_SIZE 2048
#   endif
#   if defined(WOLFBOOT_ENABLE_RSA2048_SIZE)
#       define RSA_MIN_SIZE 2048
#   elif defined(WOLFBOOT_ENABLE_RSA3072_SIZE)
#       define RSA_MIN_SIZE 3072
#   elif defined(WOLFBOOT_ENABLE_RSA4096_SIZE)
#       define RSA_MIN_SIZE 4096
#   endif
#else
#   define NO_RSA
#endif /* RSA */

/* ML-DSA */
#if defined(WOLFBOOT_SIGN_ML_DSA) || defined(WOLFBOOT_SIGN_SECONDARY_ML_DSA)
#   define WOLFSSL_HAVE_MLDSA
#   define WOLFSSL_EXPERIMENTAL_SETTINGS
    /* Wolfcrypt builds ML-DSA to the FIPS 204 final standard by default.
     * Uncomment this if you want the draft version instead. */
#   if 0
#      define WOLFSSL_MLDSA_FIPS204_DRAFT
#   endif
#   define WOLFSSL_MLDSA_VERIFY_ONLY
#   define WOLFSSL_MLDSA_NO_LARGE_CODE
#   define WOLFSSL_MLDSA_SMALL
#   define WOLFSSL_MLDSA_VERIFY_SMALL_MEM
#   define WOLFSSL_MLDSA_VERIFY_NO_MALLOC
#   if !defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) && \
       !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
#      define WOLFSSL_MLDSA_NO_ASN1
#   endif
    /* ML-DSA 44/65/87 uses SHAKE */
#   define WOLFSSL_SHA3
#   define WOLFSSL_SHAKE256
#   define WOLFSSL_SHAKE128
#   define WOLFSSL_SP_NO_DYN_STACK
#endif /* WOLFBOOT_SIGN_ML_DSA || WOLFBOOT_SIGN_SECONDARY_ML_DSA */

#ifdef WOLFBOOT_ENABLE_HASH_SHA3
#   define WOLFSSL_SHA3
#endif

#ifdef WOLFBOOT_ENABLE_HASH_SHA384
#   define WOLFSSL_SHA384
#endif

#ifdef WOLFBOOT_ENABLE_HASH_SM3
#   define WOLFSSL_SM3
#endif

/* SHA-384 is computed through the SHA-512 core */
#if defined(WOLFBOOT_ENABLE_HASH_SHA384) || defined(WOLFBOOT_ENABLE_HASH_SHA512)
#   ifndef WOLFSSL_SHA512
#       define WOLFSSL_SHA512
#       define WOLFSSL_NOSHA512_224
#       define WOLFSSL_NOSHA512_256
#   endif
#endif

/* Drop SHA-256 when neither the image hash nor any other user needs it.
 * FIPS keeps SHA-256: the module's in-core integrity check is HMAC-SHA-256. */
#if (defined(WOLFBOOT_HASH_SHA384) || defined(WOLFBOOT_HASH_SHA3_384)) && \
    !defined(WOLFBOOT_ENABLE_HASH_SHA256) && defined(NO_RSA) && \
    !defined(WOLFBOOT_TPM) && !defined(WOLFCRYPT_SECURE_MODE) && \
    !defined(HAVE_FIPS) && \
    !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK)
#   define NO_SHA256
#endif

/* If SP math is enabled determine word size */
#if defined(WOLFSSL_HAVE_SP_ECC) || defined(WOLFSSL_HAVE_SP_RSA)
#   ifdef __aarch64__
#       define HAVE___UINT128_T
#       define WOLFSSL_SP_ARM64_ASM
#       define SP_WORD_SIZE 64
#   elif defined(ARCH_RISCV64)
#       define HAVE___UINT128_T
#       define SP_WORD_SIZE 64
#   elif defined(ARCH_x86_64) && !defined(FORCE_32BIT)
#       define HAVE___UINT128_T
#       define SP_WORD_SIZE 64
#       if !defined(NO_ASM)
#           define WOLFSSL_SP_X86_64_ASM
#       endif
#   else
#       define SP_WORD_SIZE 32
#   endif

    /* SP Math needs to understand long long. Skip this fallback when limits.h
     * is available (HAVE_LIMITS_H), which defines ULLONG_MAX itself - otherwise
     * the two definitions clash (e.g. TI cl2000 / CHAR_BIT!=8 builds). */
#   if !defined(ULLONG_MAX) && !defined(HAVE_LIMITS_H)
#       define ULLONG_MAX 18446744073709551615ULL
#   endif
#endif

/* The RISC-V harts trap on a misaligned load or store with nothing to emulate
 * it bare-metal, so make wolfCrypt's ALIGN* attributes real: without this the
 * word-sized casts it makes on struct members (the AES-GCM table, for one)
 * fault. */
#ifdef ARCH_RISCV64
#   define WOLFSSL_USE_ALIGN
#endif

#if defined(EXT_ENCRYPTED)
#   define HAVE_PWDBASED
#endif

/* Secure-mode vault builds (PKCS#11, fwTPM, wolfHSM) run software AES with
 * a key the non-secure side can drive with chosen plaintext; wolfCrypt's
 * table-based C AES needs touch-lines to keep key bits out of the cache
 * timing. PSA already sets this in options.mk; guard the rest so the
 * hardening cannot regress silently. */
#if defined(WOLFCRYPT_SECURE_MODE) || defined(SECURE_PKCS11)
#   ifndef WOLFSSL_AES_TOUCH_LINES
#       define WOLFSSL_AES_TOUCH_LINES
#   endif
#endif

#if defined(SECURE_PKCS11)
#   include <time.h>
#   define HAVE_PWDBASED
#   define HAVE_PBKDF2
#   define WOLFPKCS11_CUSTOM_STORE
    /* src/pkcs11_store.c reports failed flash commits */
#   define WOLFPKCS11_CUSTOM_STORE_CLOSE_COMMIT
#   define WOLFBOOT_SECURE_PKCS11
#   ifndef WOLFPKCS11_USER_SETTINGS
#       define WOLFPKCS11_USER_SETTINGS
#   endif
#   define WOLFPKCS11_NO_TIME
#ifndef WOLFSSL_AES_COUNTER
#   define WOLFSSL_AES_COUNTER
#endif
#   define HAVE_AESCTR
#ifndef WOLFSSL_AES_DIRECT
#   define WOLFSSL_AES_DIRECT
#endif
#   define WOLFSSL_AES_GCM
#   define GCM_TABLE_4BIT
#   define WOLFSSL_AES_128
#   define HAVE_SCRYPT
#   define HAVE_AESGCM
#   define HAVE_PKCS8
#endif

#if defined(WOLFCRYPT_TZ_PSA)
#   define WOLFSSL_AES_COUNTER
#   define WOLFSSL_AES_GCM
#   define HAVE_AESGCM
#   define HAVE_AESCCM
#   define HAVE_AES_ECB
#   define WOLFSSL_AES_CFB
#   define WOLFSSL_AES_OFB
#   ifndef NO_DES3
#       define NO_DES3
#   endif
#   ifndef NO_DES3_TLS_SUITES
#       define NO_DES3_TLS_SUITES
#   endif
#   define HAVE_CHACHA
#   define HAVE_POLY1305
#   define WOLFSSL_CMAC
#   define WOLFSSL_ECDSA_DETERMINISTIC_K
#   define WOLFSSL_HAVE_PRF
#   define HAVE_HKDF
#   define HAVE_PBKDF2
#   define HAVE_PWDBASED
#   define WOLFSSL_KEY_GEN
#   define WC_RSA_PSS
#   define WOLFSSL_PSS_SALT_LEN_DISCOVER
#   define WOLFSSL_RSA_OAEP
#   define HAVE_ECC_KEY_EXPORT
#   define HAVE_ECC_KEY_IMPORT
#endif
/* PKCS11 for wolfBoot is always static */
#define HAVE_PKCS11_STATIC

#ifndef HAVE_PWDBASED
#   define NO_PWDBASED
#endif

#if (defined(WOLFBOOT_TPM_SEAL) && defined(WOLFBOOT_ATA_DISK_LOCK)) || \
    defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) || \
    defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
#   define WOLFSSL_BASE64_ENCODE
#else
#   define NO_CODING
#endif

#if defined(WOLFBOOT_TPM) && !defined(WOLFBOOT_TZ_FWTPM)
    /* Do not use heap */
    #define WOLFTPM2_NO_HEAP
    /* small stack options */
    #ifdef WOLFTPM_SMALL_STACK
        #define MAX_COMMAND_SIZE 1024
        #define MAX_RESPONSE_SIZE 1350
        #define WOLFTPM2_MAX_BUFFER 1500
        #define MAX_SESSION_NUM 2
        #define MAX_DIGEST_BUFFER 973
    #endif

    #ifdef WOLFBOOT_TPM_PARMENC
        /* Enable AES CFB (parameter encryption) and HMAC (for KDF) */
        #define WOLFSSL_AES_CFB

        /* Get access to mp_* math API's for ECC encrypt */
        #define WOLFSSL_PUBLIC_MP

        /* Configure RNG seed */
        #include "loader.h"
        #define CUSTOM_RAND_GENERATE_SEED(buf, sz) \
            ({(void)buf; (void)sz; wolfBoot_panic(); 0;}) /* stub, not used */
        #define WC_RNG_SEED_CB
    #endif

    #ifdef WOLFTPM_MMIO
        /* Freestanding x86 has no clock_gettime, even with host headers. */
        #define WOLFTPM_NO_MONOTONIC_MS
        /* IO callback it above TIS and includes Address and if read/write */
        #define WOLFTPM_ADV_IO
    #endif

    /* add delay */
    #if !defined(XTPM_WAIT) && defined(WOLFTPM_MMIO)
        void delay(int msec);
        #define XTPM_WAIT() delay(1);
    #endif
    #ifndef XTPM_WAIT
        #define XTPM_WAIT() /* no delay */
    #endif
    #define HASH_COUNT 3 /* enable more PCR hash types */

    /* TPM remap printf */
    #if defined(DEBUG_WOLFTPM) && !defined(ARCH_SIM)
        #include "printf.h"
        #define printf wolfBoot_printf
    #endif
#endif

#if !defined(WOLFCRYPT_SECURE_MODE) && !defined(WOLFBOOT_TPM_PARMENC) && \
    !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK) && \
    !defined(WOLFCRYPT_MAX32666_TEST) && \
    !defined(HAVE_FIPS)
    #if !(defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) && \
        defined(WOLFBOOT_SIGN_ML_DSA)) && \
        !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
        #define WC_NO_RNG
        /* wolfssl rejects WC_NO_RNG with the default blinding macros.
         * wolfBoot is verify-only, no blinding is meaningful with a
         * disabled RNG. */
        #define WC_BLINDING_NO_RNG_ACKNOWLEDGE_WEAKNESS
    #endif
    #define WC_NO_HASHDRBG
    #define NO_AES_CBC
#else
    #if defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
        #ifdef TARGET_lpc55s69
            /* use actual rng hardware for seed, HASHDRBG for generation */
            #define HAVE_HASHDRBG
            #define HAVE_AES_ECB
            #define WOLFSSL_AES_OFB
            #define WOLFSSL_AES_CFB
            #define WOLFSSL_AES_COUNTER
            #define WOLFSSL_STATIC_MEMORY_TEST_SZ (30 * 1024)
            #define WOLFSSL_SHA256
            #define WOLFSSL_SHA384
            #define WOLFSSL_SHA512
        #elif defined(TARGET_mpfs250) && defined(MPFS_ATHENA)
            /* wolfCrypt's DRBG, which wolfSSL seeds from the Athena NRBG,
             * and every algorithm the wolfSSL port offloads. */
            #define HAVE_HASHDRBG
            #define WOLFSSL_AES_COUNTER
            #define HAVE_AES_ECB
            #define WOLFSSL_AES_XTS
            #define WOLFSSL_AES_DIRECT
            #define HAVE_AES_KEYWRAP
            #define WOLFSSL_AES_KEYWRAP_PADDING
            #define WOLFSSL_CMAC
            #define WOLFSSL_SHA224
            #define WOLFSSL_SHA3
        #elif defined(TARGET_ti_am64x_r5)
            #ifndef WOLFSSL_TI_AM64X_R5
                #define WC_NO_RNG
            #endif
            #define HAVE_AES_ECB
            #define WOLFSSL_AES_128
            #define NO_AES_192
            #define WOLFSSL_AES_DIRECT
            #define WOLFSSL_CMAC
            #define WOLFSSL_SHA512
            #define WOLFSSL_STATIC_MEMORY_TEST_SZ (50 * 1024)
            #define WOLFSSL_BENCHMARK_FIXED_UNITS_MB
        #elif defined(TARGET_s32k1xx)
            #define HAVE_HASHDRBG
            #ifdef WOLFSSL_NXP_CSEC
                #define CUSTOM_RAND_GENERATE_SEED wc_Csec_GenerateSeed
                #ifndef __ASSEMBLER__
                extern int wc_Csec_GenerateSeed(unsigned char* out,
                    unsigned int sz);
                #endif
            #else
                #define CUSTOM_RAND_GENERATE_SEED my_rng_seed_gen
                #ifndef __ASSEMBLER__
                extern int my_rng_seed_gen(unsigned char* output,
                    unsigned int sz);
                #endif
            #endif
            #define WOLFSSL_AES_COUNTER
            #define HAVE_AES_ECB
            #define WOLFSSL_AES_XTS
            #define WOLFSSL_AES_DIRECT
            #define WOLFSSL_SHA3
        #else
            /* Use custom RNG for tests/benchmarks (saves ~7KB vs HASHDRBG).
            * WARNING: my_rng_seed_gen is NOT cryptographically secure.
            * Only used in test-app builds, not in production wolfBoot. */
            #define WC_NO_HASHDRBG
            #define CUSTOM_RAND_GENERATE_SEED my_rng_seed_gen
            #define CUSTOM_RAND_GENERATE_BLOCK my_rng_seed_gen
            #ifndef __ASSEMBLER__
            extern int my_rng_seed_gen(unsigned char* output, unsigned int sz);
            #endif

            /* Full test/benchmark algo set: AES ECB/CBC/CTR/GCM/XTS,
             * SHA-256/384/512, SHA-3. (AES-CBC/GCM added below; SHA-384/512
             * from HASH=SHA384.) */
            #define WOLFSSL_AES_COUNTER
            #define HAVE_AES_ECB
            #define WOLFSSL_AES_XTS
            #define WOLFSSL_AES_DIRECT
            #define WOLFSSL_SHA3
        #endif

        #define HAVE_AESGCM
        #ifdef TARGET_s32k1xx
            /* 512 bytes of GCM table per Aes instead of 4 KB */
            #define GCM_TABLE_4BIT
        #else
            #define GCM_TABLE
        #endif
    #else
        #define HAVE_HASHDRBG
        #define WOLFSSL_AES_CFB
    #endif
#endif


#if !defined(ENCRYPT_WITH_AES128) && !defined(ENCRYPT_WITH_AES256) && \
    !defined(WOLFBOOT_TPM_PARMENC) && !defined(WOLFCRYPT_SECURE_MODE) && \
    !defined(SECURE_PKCS11) && !defined(WOLFCRYPT_TZ_PSA) && \
    !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK) && \
    !defined(HAVE_FIPS) && !defined(MPFS_UBL_DECRYPT)
    #define NO_AES
#endif

#if !defined(WOLFBOOT_TPM) && !defined(WOLFCRYPT_SECURE_MODE) && \
    !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK) && \
    !defined(WOLFCRYPT_MAX32666_TEST)
#   define NO_HMAC
#endif

#if !defined(WOLFBOOT_TPM) && !defined(WOLFCRYPT_SECURE_MODE) && \
    !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK) && \
    !defined(WOLFCRYPT_MAX32666_TEST)
#   if !(defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) && \
       defined(WOLFBOOT_SIGN_ML_DSA)) &&          \
      !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
#   define WC_NO_RNG
    /* wolfssl rejects WC_NO_RNG with the default blinding macros. wolfBoot
     * is verify-only, no blinding is meaningful with a disabled RNG. */
#   define WC_BLINDING_NO_RNG_ACKNOWLEDGE_WEAKNESS
#   endif
#   define WC_NO_HASHDRBG
#   define NO_DEV_RANDOM
#   if !defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) && \
       !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
#     define NO_ECC_KEY_EXPORT
#     if defined(NO_RSA)
#       define NO_ASN
#     endif
#   endif
#endif

/* Algorithms and features not used */
#define NO_CMAC
#define NO_DH
#define WOLFSSL_NO_PEM
#define NO_ASN_TIME
#define NO_RC4
#define NO_SHA
#define NO_DSA
#define NO_MD4
#define NO_RABBIT
#define NO_MD5
#define NO_SIG_WRAPPER
#define NO_CERT
#define NO_SESSION_CACHE
#define NO_HC128
#ifndef NO_DES3
#define NO_DES3
#endif
#define NO_WRITEV
#ifndef WOLFBOOT_PARTITION_FILENAME
#define NO_FILESYSTEM
#endif
#define NO_MAIN_DRIVER
#define NO_OLD_RNGNAME
#define NO_WOLFSSL_DIR
#define WOLFSSL_NO_SOCK
#define WOLFSSL_IGNORE_FILE_WARN
#define NO_ERROR_STRINGS
#define NO_PKCS12
#define NO_PKCS8
#define NO_CHECK_PRIVATE_KEY
#define NO_KDF

#ifdef HAVE_FIPS
    /* The FIPS validated module requires its whole boundary present; undo the
     * lean verify-only disables above so the module's approved algorithms and
     * their power-on self-tests operate (see docs/FIPS.md). */
    #undef  NO_HMAC
    #undef  NO_CMAC
    #undef  NO_SHA
    #undef  NO_KDF
    #undef  NO_ASN
    #undef  NO_DEV_RANDOM
    #undef  NO_ECC_KEY_EXPORT
    #undef  WC_NO_RNG
    #undef  WC_NO_HASHDRBG
    #undef  NO_PWDBASED
    #undef  NO_CODING
    #undef  NO_AES_CBC          /* FIPS AES-CBC CAST needs CBC mode */
    #define HAVE_PBKDF2
#endif /* HAVE_FIPS */

/* wolfSSL derives WOLFSSL_DER_TO_PEM from WOLFSSL_KEY_GEN (see settings.h), but
 * wc_DerToPemEx() calls Base64_Encode(), which NO_CODING compiles out of
 * coding.c.  wolfBoot never emits PEM, so drop the conversion rather than pull
 * base64 back in.  Checked after the FIPS block above, which may undef
 * NO_CODING. */
#if defined(NO_CODING) && !defined(WOLFSSL_NO_DER_TO_PEM)
#   define WOLFSSL_NO_DER_TO_PEM
#endif

/* wolfCrypt Test/Benchmark Configuration */
#ifdef WOLFCRYPT_TEST
    /* Skip extended tests to save memory */
    #define NO_CRYPT_TEST_EXTENDED
    /* Use smaller certificate buffers */
    #define USE_CERT_BUFFERS_256
    /* Override default NO_CRYPT_TEST */
    #undef NO_CRYPT_TEST
#else
    #define NO_CRYPT_TEST
#endif

#ifdef WOLFCRYPT_BENCHMARK
    /* Embedded benchmark mode */
    #ifndef BENCH_EMBEDDED
        #define BENCH_EMBEDDED
    #endif
    /* Override default NO_CRYPT_BENCHMARK */
    #undef NO_CRYPT_BENCHMARK
#else
    #define NO_CRYPT_BENCHMARK
#endif

/* Common optimizations when test/benchmark enabled */
#if defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
    #define NO_WRITE_TEMP_FILES

    /* Use printf for wolfSSL logging (redirected to UART via syscalls.c) */
    #define WOLFSSL_LOG_PRINTF

    /* Use static memory pool to avoid system malloc dependency.
     * benchmark.c provides gBenchMemory static buffer.
     * Default is 50KB with BENCH_EMBEDDED, override for smaller targets */
    #ifndef WOLFSSL_STATIC_MEMORY
        #define WOLFSSL_STATIC_MEMORY
    #endif
    #ifndef WOLFSSL_STATIC_MEMORY_TEST_SZ
        #if defined(TARGET_mpfs250) && defined(MPFS_DDR_INIT)
            /* Every default bucket, including the two above 4 KB that the
             * benchmark's 4 KB buffers and the test's larger contexts need;
             * a pool without them hands out something else. Only with DDR:
             * the L2 scratchpad app has no room for it. */
            #define WOLFSSL_STATIC_MEMORY_TEST_SZ (128 * 1024)
        #elif defined(TARGET_mpfs250)
            #define WOLFSSL_STATIC_MEMORY_TEST_SZ (64 * 1024)
        #else
            #define WOLFSSL_STATIC_MEMORY_TEST_SZ (10 * 1024)
        #endif
    #endif
    #define WOLFSSL_STATIC_MEMORY_LEAN

    /* Enable SP math digit operations */
    #define WOLFSSL_SP_MUL_D

    /* User time functions provided */
    #define WOLFSSL_USER_CURRTIME
    #define XTIME my_time
    #ifndef __ASSEMBLER__
    extern unsigned long my_time(unsigned long* timer);
    #endif
#endif

#if !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK)
    #define BENCH_EMBEDDED
#endif

#if defined(WOLFCRYPT_TZ_PSA)
#undef NO_CMAC
#undef NO_KDF
#endif

#if (defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)) && \
    defined(TARGET_mpfs250) && defined(MPFS_ATHENA)
#undef NO_CMAC
#endif

/* CMAC is the main CSEc offload: build it into the s32k1xx test and
 * benchmark with and without CSEc, so the two runs compare the same set */
#if (defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)) && \
    defined(TARGET_s32k1xx)
#undef NO_CMAC
#   ifndef WOLFSSL_CMAC
#       define WOLFSSL_CMAC
#   endif
#endif

/* The stock wolfCrypt test and benchmark reach the CSEc device through
 * WC_USE_DEVID; the test-app registers it before running them */
#if defined(WOLFSSL_NXP_CSEC) && \
    (defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK))
#   define WC_USE_DEVID WOLFSSL_NXP_CSEC_DEVID
    /* Run plain-key AES on CSEc too, so the test and benchmark cover it */
#   define WOLFSSL_NXP_CSEC_AES_RAM_KEY
    /* SHE key management through CSEc. The she_test LoadKey vector is for
     * UID 00..01 and cannot pass on a real part; the she command tests it */
#   define WOLFSSL_SHE
#   define NO_WC_SHE_LOADKEY_TEST
    /* Wait for CSEc commands from RAM: the CPU may not read program flash
     * while the engine MACs it (wc_Csec_CmacFlash) */
#   define WOLFSSL_NXP_CSEC_RAMFUNC \
        __attribute__((used, section(".ramcode"), long_call))
#endif

/* The bootloader offloads only its image hash and cipher: keep the rest of the
 * wolfSSL Athena port out of the image, which has little room to spare. */
#if defined(MPFS_ATHENA) && !defined(WOLFCRYPT_TEST) && \
    !defined(WOLFCRYPT_BENCHMARK)
#   define WC_MPFS_ATHENA_NO_SHA256
#   define WC_MPFS_ATHENA_NO_SHA512
#   define WC_MPFS_ATHENA_NO_CBC
#   define WC_MPFS_ATHENA_NO_GCM
#   define WC_MPFS_ATHENA_NO_KEYWRAP
#   define WC_MPFS_ATHENA_NO_CMAC
#   define WC_MPFS_ATHENA_NO_RNG
#   define WC_MPFS_ATHENA_NO_ECC
#   define WC_MPFS_ATHENA_NO_RSA
#endif

#if defined(WOLFBOOT_TZ_FWTPM)
#undef NO_CMAC
#undef NO_KDF
#define WOLFSSL_AES_CFB
#define WOLFSSL_SHA384
#endif

#ifdef __QNX__
#   define WOLFSSL_HAVE_MIN
#   define WOLFSSL_HAVE_MAX
#endif


/* Memory model */
#if defined(WOLFSSL_SP_MATH) || defined(WOLFSSL_SP_MATH_ALL)
    /* Disable VLAs */
#   define WOLFSSL_SP_NO_DYN_STACK
#endif

#if defined(WOLFBOOT_SMALL_STACK)
#   if defined(WOLFBOOT_HUGE_STACK)
#       error "Cannot use SMALL_STACK=1 with HUGE_STACK=1"
#   endif
#   define WOLFSSL_SMALL_STACK
#else
#   if defined(WOLFSSL_SP_MATH) || defined(WOLFSSL_SP_MATH_ALL)
#       define WOLFSSL_SP_NO_MALLOC
#       define WOLFSSL_SP_NO_DYN_STACK
#   endif
#   if !defined(SECURE_PKCS11) && !defined(WOLFCRYPT_TZ_PSA) && \
       !defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER) && \
       !defined(WOLFCRYPT_TEST) && !defined(WOLFCRYPT_BENCHMARK) && \
       !defined(WOLFCRYPT_MAX32666_TEST)
#       define NO_WOLFSSL_MEMORY
        /* Fast Math RSA needs more stack than fwTPM has. Use its secure heap. */
#       if !defined(WOLFBOOT_TZ_FWTPM) || !defined(USE_FAST_MATH)
#           define WOLFSSL_NO_MALLOC
#       endif
#   endif
#endif


/* Renesas */
#if defined(WOLFBOOT_RENESAS_TSIP) || \
    defined(WOLFBOOT_RENESAS_RSIP) || \
    defined(WOLFBOOT_RENESAS_SCEPROTECT)

    #define WOLFBOOT_SMALL_STACK
    #define WOLF_CRYPTO_CB
    #define WOLF_CRYPTO_CB_ONLY_ECC
    #define WOLF_CRYPTO_CB_ONLY_RSA
    #define WOLFSSL_NO_SW_MATH
    #define MAX_CRYPTO_DEVID_CALLBACKS 2
    #define WC_NO_DEFAULT_DEVID
    #define WOLFSSL_AES_SMALL_TABLES

    #ifdef WOLFBOOT_RENESAS_TSIP
        #define WOLFSSL_RENESAS_TSIP
        #define WOLFSSL_RENESAS_TSIP_VER  117
        #define WOLFSSL_RENESAS_TSIP_CRYPT
        #define WOLFSSL_RENESAS_TSIP_CRYPTONLY
        #define NO_WOLFSSL_RENESAS_TSIP_CRYPT_HASH
        #define RENESAS_TSIP_INSTALLEDKEY_ADDR 0xFFFF0000
        #ifndef RENESAS_TSIP_INSTALLEDENCKEY_ADDR
            #define RENESAS_TSIP_INSTALLEDENCKEY_ADDR \
                (RENESAS_TSIP_INSTALLEDKEY_ADDR + 0x100)
        #endif
        #define ENCRYPTED_KEY_BYTE_SIZE ENC_PUB_KEY_SIZE
        #define RENESAS_DEVID 7890
    #endif
    #ifdef WOLFBOOT_RENESAS_SCEPROTECT
        #define WOLFSSL_RENESAS_SCEPROTECT_CRYPTONLY
        #define RENESAS_SCE_INSTALLEDKEY_ADDR 0x08001000U
        #define SCE_ID 7890
        #define RENESAS_DEVID SCE_ID
    #endif
    #ifdef WOLFBOOT_RENESAS_RSIP
        #define WOLFSSL_RENESAS_FSPSM
        #define WOLFSSL_RENESAS_FSPSM_CRYPTONLY
        #define WOLFSSL_RENESAS_RSIP_CRYPTONLY
        #undef  WOLFSSL_RENESAS_FSPSM_TLS
        #define RENESAS_RSIP_INSTALLEDKEY_FLASH_ADDR  0x60200000
        #define RENESAS_RSIP_INSTALLEDKEY_RAM_ADDR    0x10000100
        #define RENESAS_DEVID 7890
    #endif
    #ifndef WOLFBOOT_DEVID_PUBKEY
        #define WOLFBOOT_DEVID_PUBKEY RENESAS_DEVID
    #endif
    #ifndef WOLFBOOT_DEVID_CRYPT
        #define WOLFBOOT_DEVID_CRYPT (RENESAS_DEVID + 1)
    #endif
#endif
#endif /* WOLFBOOT_PKCS11_APP */

#ifndef XTOLOWER
#define XTOLOWER(x) (x)
#endif

#if defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) || \
    defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER) || \
    defined(WOLFCRYPT_TZ_WOLFHSM)
#   define WOLF_CRYPTO_CB
#   undef  HAVE_ANONYMOUS_INLINE_AGGREGATES
#   define HAVE_ANONYMOUS_INLINE_AGGREGATES 1
    /* wolfBoot's own client and server never generate keys */
#   ifdef WOLFCRYPT_TZ_WOLFHSM
#       define WOLFSSL_KEY_GEN
#   endif
#endif

/* Secure-side sizing common to any wolfHSM server build (TZ engine and
 * the verify-only cert-chain server). Gated out of host unit tests. */
#if (defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER) || \
     defined(WOLFCRYPT_TZ_WOLFHSM)) && !defined(UNIT_TEST)
    /* Match NS-side WC_MAX_DIGEST_SIZE. NS test-app/wcs/user_settings.h
     * enables WOLFSSL_SHA3 which sets WC_MAX_DIGEST_SIZE = 64. Without
     * SHA384/SHA512 on the secure side, WC_MAX_DIGEST_SIZE caps at
     * SHA256's 32 and wc_ecc_sign_hash (ecc.c:7281) rejects legitimately
     * oversized hashes (e.g. ECDSA truncation tests) with BAD_LENGTH_E. */
#   ifdef WOLFCRYPT_TZ_WOLFHSM
#       ifndef WOLFSSL_SHA384
#           define WOLFSSL_SHA384
#       endif
#       ifndef WOLFSSL_SHA512
#           define WOLFSSL_SHA512
#       endif
        /* The NS client's direct SHA3 requests need a SHA3-capable server */
#       ifndef WOLFSSL_SHA3
#           define WOLFSSL_SHA3
#       endif
#   endif /* WOLFCRYPT_TZ_WOLFHSM */
    /* Match the keycache sizing the wolfHSM test suite is validated
     * against (test/config/wolfhsm_cfg.h: 9 regular + 3 big). The
     * library defaults (8 + 1) are one regular slot short of the
     * suite's peak working set and leave too few big slots for the
     * RSA/ML-DSA cases. */
#   ifndef WOLFHSM_CFG_SERVER_KEYCACHE_COUNT
#       define WOLFHSM_CFG_SERVER_KEYCACHE_COUNT 9
#   endif
#   ifndef WOLFHSM_CFG_SERVER_KEYCACHE_BIG_COUNT
#       define WOLFHSM_CFG_SERVER_KEYCACHE_BIG_COUNT 3
#   endif
#endif /* WOLFBOOT_ENABLE_WOLFHSM_SERVER || WOLFCRYPT_TZ_WOLFHSM, !UNIT_TEST */

/* AES/HMAC/HKDF are only needed by the STM32H5 TrustZone engine, whose
 * non-secure client routes general crypto (AES/HMAC/HKDF) through the
 * secure server. The verify-only cert-chain server does not service these
 * requests, so it keeps the NO_AES/NO_HMAC set earlier in this file. */
#if defined(WOLFCRYPT_TZ_WOLFHSM) && !defined(UNIT_TEST)
#   undef NO_AES
#   undef NO_HMAC
#   ifndef WOLFSSL_AES_DIRECT
#       define WOLFSSL_AES_DIRECT
#   endif
#   ifndef HAVE_HKDF
#       define HAVE_HKDF
#   endif
#   ifndef WOLFSSL_AES_COUNTER
#       define WOLFSSL_AES_COUNTER
#   endif
#   ifndef HAVE_AESCTR
#       define HAVE_AESCTR
#   endif
#   ifndef WOLFSSL_AES_GCM
#       define WOLFSSL_AES_GCM
#   endif
#   ifndef HAVE_AESGCM
#       define HAVE_AESGCM
#   endif
#   ifndef GCM_TABLE_4BIT
#       define GCM_TABLE_4BIT
#   endif
#endif /* WOLFCRYPT_TZ_WOLFHSM && !UNIT_TEST */

#if defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER) && \
    defined(WOLFBOOT_CERT_CHAIN_VERIFY)
#   define NO_TLS
#   define NO_OLD_TLS
#   define WOLFSSL_NO_TLS12
#   define WOLFSSL_USER_IO
#   define WOLFSSL_SP_MUL_D
#   define WOLFSSL_ALLOW_NO_SUITES
#   ifndef WOLFBOOT_CERT_CHAIN_NAME_CONSTRAINTS
#       define IGNORE_NAME_CONSTRAINTS
#   endif
#endif

#ifdef WOLFSSL_STM32_PKA
#define HAVE_UINTPTR_T /* make sure stdint.h is included */
#endif

/* WOLF_CRYPTO_CB requires WC_RNG type for cryptocb.h function declarations.
 * Forward-declare as incomplete type — sufficient for WC_RNG* pointers in
 * function signatures. We never call functions that dereference WC_RNG.
 *
 * Skipped under __ASSEMBLER__: wolfSSL's ARM .S sources pull settings.h in
 * through the assembler, which cannot parse a C typedef. Only targets that
 * combine a crypto callback (e.g. wolfHSM client) with ARM assembly reach
 * this, which is why it went unnoticed. */
#if defined(WOLF_CRYPTO_CB) && defined(WC_NO_RNG) && !defined(__ASSEMBLER__)
typedef struct WC_RNG WC_RNG;
#endif

#endif /* !_WOLFBOOT_USER_SETTINGS_H_ */
