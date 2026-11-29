/* unit-dice-measure.c
 *
 * DICE measurement of the wolfBoot region on memory-mapped flash: the
 * measurement is the hash of the whole region, including a last block
 * shorter than WOLFBOOT_SHA_BLOCK_SIZE.
 *
 * Copyright (C) 2026 wolfSSL Inc.
 *
 * This file is part of wolfBoot.
 *
 * wolfBoot is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include <check.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* not a multiple of WOLFBOOT_SHA_BLOCK_SIZE */
static uint8_t test_wolfboot_region[3 * 256 + 100];

#define ARCH_FLASH_OFFSET ((uintptr_t)test_wolfboot_region)
#define WOLFBOOT_PARTITION_BOOT_ADDRESS \
    ((uintptr_t)test_wolfboot_region + sizeof(test_wolfboot_region))
#define WOLFBOOT_DICE_HW
#define WOLFBOOT_HASH_SHA256

#include "../../src/dice/dice.c"

#include <wolfssl/wolfcrypt/sha256.h>

int hal_trng_get_entropy(unsigned char *out, unsigned len)
{
    (void)out;
    (void)len;
    return 0;
}

int wolfBoot_open_image(struct wolfBoot_image *img, uint8_t part)
{
    (void)img;
    (void)part;
    return -1;
}

uint16_t wolfBoot_get_header(struct wolfBoot_image *img, uint16_t type,
                             uint8_t **ptr)
{
    (void)img;
    (void)type;
    (void)ptr;
    return 0;
}

int hal_attestation_get_ueid(uint8_t *buf, size_t *len)
{
    (void)buf;
    (void)len;
    return -1;
}

int hal_attestation_get_implementation_id(uint8_t *buf, size_t *len)
{
    (void)buf;
    (void)len;
    return -1;
}

int hal_attestation_get_lifecycle(uint32_t *lifecycle)
{
    (void)lifecycle;
    return -1;
}

int hal_dice_update_cdi(const uint8_t *measurement, size_t meas_len,
                        const char *measurement_desc,
                        size_t measurement_desc_len)
{
    (void)measurement;
    (void)meas_len;
    (void)measurement_desc;
    (void)measurement_desc_len;
    return -1;
}

int hal_dice_create_attest_key(void)
{
    return -1;
}

int hal_dice_sign_hash(const uint8_t *hash, size_t hash_len,
                       uint8_t *sig, size_t *sig_len)
{
    (void)hash;
    (void)hash_len;
    (void)sig;
    (void)sig_len;
    return -1;
}

int hal_dice_get_attest_pubkey(uint8_t *buf, size_t *len)
{
    (void)buf;
    (void)len;
    return -1;
}

START_TEST(test_dice_measure_whole_region)
{
    uint8_t expected[WOLFBOOT_SHA_DIGEST_SIZE];
    uint8_t measured[WOLFBOOT_SHA_DIGEST_SIZE];
    size_t measured_len = sizeof(measured);
    size_t i;

    for (i = 0; i < sizeof(test_wolfboot_region); i++) {
        test_wolfboot_region[i] = (uint8_t)(i * 7u + 1u);
    }
    ck_assert_int_eq(wc_Sha256Hash(test_wolfboot_region,
                                   sizeof(test_wolfboot_region), expected), 0);

    ck_assert_int_eq(wolfboot_get_wolfboot_hash(measured, &measured_len), 0);
    ck_assert_uint_eq(measured_len, WOLFBOOT_SHA_DIGEST_SIZE);
    ck_assert_mem_eq(measured, expected, sizeof(expected));
}
END_TEST

START_TEST(test_dice_measure_first_block_counts)
{
    uint8_t before[WOLFBOOT_SHA_DIGEST_SIZE];
    uint8_t after[WOLFBOOT_SHA_DIGEST_SIZE];
    size_t len = sizeof(before);

    memset(test_wolfboot_region, 0x11, sizeof(test_wolfboot_region));
    ck_assert_int_eq(wolfboot_get_wolfboot_hash(before, &len), 0);
    test_wolfboot_region[0] ^= 0x01;
    len = sizeof(after);
    ck_assert_int_eq(wolfboot_get_wolfboot_hash(after, &len), 0);
    ck_assert_mem_ne(before, after, sizeof(before));
}
END_TEST

static Suite *dice_measure_suite(void)
{
    Suite *suite = suite_create("dice-measure");
    TCase *test_case = tcase_create("wolfboot-region");

    tcase_add_test(test_case, test_dice_measure_whole_region);
    tcase_add_test(test_case, test_dice_measure_first_block_counts);
    suite_add_tcase(suite, test_case);
    return suite;
}

int main(void)
{
    Suite *suite = dice_measure_suite();
    SRunner *runner = srunner_create(suite);
    int failures;

    srunner_run_all(runner, CK_NORMAL);
    failures = srunner_ntests_failed(runner);
    srunner_free(runner);
    return failures == 0 ? 0 : 1;
}
