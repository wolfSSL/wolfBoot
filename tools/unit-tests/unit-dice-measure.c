/* unit-dice-measure.c
 *
 * DICE measurement of the wolfBoot region on memory-mapped flash: the
 * measurement is the hash of the whole region, including a last block
 * shorter than WOLFBOOT_SHA_BLOCK_SIZE.
 *
 * Built with DICE_MEASURE_AT_ZERO, the region is a page mapped at address 0,
 * as on targets whose flash starts at 0 (ARCH_FLASH_OFFSET=0). That needs
 * vm.mmap_min_addr=0 on Linux; without it the test is skipped, unless
 * DICE_MEASURE_ZERO_REQUIRED is set in the environment.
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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* not a multiple of WOLFBOOT_SHA_BLOCK_SIZE */
#define TEST_REGION_SIZE (3 * 256 + 100)

#ifdef DICE_MEASURE_AT_ZERO
#include <sys/mman.h>

#define ARCH_FLASH_OFFSET 0
#define WOLFBOOT_PARTITION_BOOT_ADDRESS TEST_REGION_SIZE
#else
static uint8_t test_wolfboot_region[TEST_REGION_SIZE];

#define ARCH_FLASH_OFFSET ((uintptr_t)test_wolfboot_region)
#define WOLFBOOT_PARTITION_BOOT_ADDRESS \
    ((uintptr_t)test_wolfboot_region + TEST_REGION_SIZE)
#endif
#define WOLFBOOT_DICE_HW
#define WOLFBOOT_HASH_SHA256

#include "../../src/dice/dice.c"

#include <wolfssl/wolfcrypt/sha256.h>

/* The measured region, accessed through a volatile pointer: at address 0 a
 * plain access is a null dereference the compiler may drop or trap. */
static volatile uint8_t *region(void)
{
    volatile uintptr_t base = (uintptr_t)ARCH_FLASH_OFFSET;

    return (volatile uint8_t *)base;
}

/* Fill the region with a pattern and keep a copy for the reference hash. */
static void region_fill(uint8_t *copy, uint8_t seed)
{
    volatile uint8_t *r = region();
    size_t i;

    for (i = 0; i < TEST_REGION_SIZE; i++) {
        copy[i] = (uint8_t)(i * 7u + seed);
        r[i] = copy[i];
    }
}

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
    static uint8_t copy[TEST_REGION_SIZE];
    uint8_t expected[WOLFBOOT_SHA_DIGEST_SIZE];
    uint8_t measured[WOLFBOOT_SHA_DIGEST_SIZE];
    size_t measured_len = sizeof(measured);

    region_fill(copy, 1u);
    ck_assert_int_eq(wc_Sha256Hash(copy, sizeof(copy), expected), 0);

    ck_assert_int_eq(wolfboot_get_wolfboot_hash(measured, &measured_len), 0);
    ck_assert_uint_eq(measured_len, WOLFBOOT_SHA_DIGEST_SIZE);
    ck_assert_mem_eq(measured, expected, sizeof(expected));
}
END_TEST

START_TEST(test_dice_measure_first_block_counts)
{
    static uint8_t copy[TEST_REGION_SIZE];
    uint8_t before[WOLFBOOT_SHA_DIGEST_SIZE];
    uint8_t after[WOLFBOOT_SHA_DIGEST_SIZE];
    size_t len = sizeof(before);

    region_fill(copy, 0x11u);
    ck_assert_int_eq(wolfboot_get_wolfboot_hash(before, &len), 0);
    region()[0] ^= 0x01;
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
    Suite *suite;
    SRunner *runner;
    int failures;

#ifdef DICE_MEASURE_AT_ZERO
    {
        void *page = mmap((void *)0, TEST_REGION_SIZE,
                          PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);

        if (page == MAP_FAILED || page != (void *)0) {
            if (getenv("DICE_MEASURE_ZERO_REQUIRED") != NULL) {
                fprintf(stderr, "unit-dice-measure-zero: cannot map "
                        "address 0 (set vm.mmap_min_addr=0)\n");
                return 1;
            }
            printf("unit-dice-measure-zero: address 0 not mappable, "
                   "skipped\n");
            return 0;
        }
    }
#endif

    suite = dice_measure_suite();
    runner = srunner_create(suite);
    srunner_run_all(runner, CK_NORMAL);
    failures = srunner_ntests_failed(runner);
    srunner_free(runner);
    return failures == 0 ? 0 : 1;
}
