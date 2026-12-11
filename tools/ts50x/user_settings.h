/* user_settings.h
 *
 * wolfCrypt configuration for the TS50x signing tool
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

#ifndef H_USER_SETTINGS_
#define H_USER_SETTINGS_

#include <stdint.h>

#define WOLFCRYPT_ONLY
#define SINGLE_THREADED
#define WOLFSSL_EXPERIMENTAL_SETTINGS

/* Math */
#define WOLFSSL_SP_MATH
#define WOLFSSL_HAVE_SP_ECC
#define WOLFSSL_SP_384
#define WOLFSSL_SP_NO_256
#define TFM_TIMING_RESISTANT

/* ECDSA P-384 */
#define HAVE_ECC
#define ECC_TIMING_RESISTANT
#define ECC_USER_CURVES
#define NO_ECC256
#define HAVE_ECC384
#define WOLFSSL_KEY_GEN

/* ML-DSA-87 (FIPS 204 final) */
#define WOLFSSL_HAVE_MLDSA
#define WOLFSSL_SHAKE128
#define WOLFSSL_SHAKE256

/* LMS, including the SHA-256/192 parameter sets the TS50x uses */
#define WOLFSSL_HAVE_LMS
#define WOLFSSL_WC_LMS
#define WOLFSSL_LMS_SHA256_192

/* Hashing */
#define WOLFSSL_SHA384
#define WOLFSSL_SHA512
#define WOLFSSL_SHA3
#define HAVE_HASHDRBG

/* ASN.1 and PEM */
#define WOLFSSL_ASN_TEMPLATE
#define WOLFSSL_PEM_TO_DER
#define WOLFSSL_DER_TO_PEM

#define NO_RSA
#define NO_DH
#define NO_DSA
#define NO_MD4
#define NO_MD5
#define NO_SHA
#define NO_DES3
#define NO_RC4
#define NO_PSK
#define NO_PWDBASED
#define NO_OLD_RNGNAME
#define NO_SIG_WRAPPER
#define NO_AES
#define NO_HMAC
#define WC_NO_ASYNC_THREADING

#endif /* !H_USER_SETTINGS_ */
