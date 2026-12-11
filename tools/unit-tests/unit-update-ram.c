/* unit-update-ram.c
 *
 * unit tests for update procedures in update_ram.c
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
#ifndef WOLFBOOT_HASH_SHA256
    #define WOLFBOOT_HASH_SHA256
#endif
#define IMAGE_HEADER_SIZE 256
#define MOCK_ADDRESS_UPDATE 0xCC000000
#define MOCK_ADDRESS_BOOT 0xCD000000
#define MOCK_ADDRESS_SWAP 0xCE000000
#include "target.h"
static __thread unsigned char wolfboot_ram[2 * WOLFBOOT_PARTITION_SIZE + IMAGE_HEADER_SIZE];

#define WOLFBOOT_LOAD_ADDRESS (((uintptr_t)wolfboot_ram + IMAGE_HEADER_SIZE))

#define TEST_SIZE_SMALL 5300
#define TEST_SIZE_LARGE 9800

#define NO_FORK 1 /* Set to 1 to disable fork mode (e.g. for gdb debugging) */

#include <stdio.h>
#include <stdlib.h>
#include "user_settings.h"
#include "wolfboot/wolfboot.h"
#include "libwolfboot.c"
#include "update_ram.c"
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <check.h>
#include "unit-mock-flash.c"
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/sha256.h>

const char *argv0;

Suite *wolfboot_suite(void);

int wolfBoot_staged_ok = 0;
const uint32_t *wolfBoot_stage_address = (uint32_t *) 0xFFFFFFFF;

void do_boot(const uint32_t *address)
{
    struct wolfBoot_image boot_image;
    /* Mock of do_boot */
    if (wolfBoot_panicked)
        return;
    wolfBoot_staged_ok++;
    wolfBoot_stage_address = address;
    ck_assert_uint_eq((uintptr_t)address, WOLFBOOT_LOAD_ADDRESS);
    memset(&boot_image, 0, sizeof(boot_image));
    printf("Called do_boot with address %p\n", address);
    ck_assert_uint_eq(0,wolfBoot_open_image_address(&boot_image, wolfboot_ram));
    boot_image.hdr = wolfboot_ram;
    boot_image.fw_base = (void *)(uintptr_t)WOLFBOOT_LOAD_ADDRESS;
    boot_image.part = 0;
    boot_image.not_ext = 1;
    ck_assert_uint_eq(0,wolfBoot_verify_integrity(&boot_image));

}

#ifdef WOLFBOOT_CONFIRMED_IMAGE_POLICY
/* Order of confirmed-image policy calls made by wolfBoot_start() */
#define MAX_POLICY_CALLS 4
static int policy_calls = 0;
static uint32_t policy_version[MAX_POLICY_CALLS];
static int policy_confirmed[MAX_POLICY_CALLS];

int wolfBoot_apply_confirmed_image(struct wolfBoot_image *img, int confirmed)
{
    if (policy_calls < MAX_POLICY_CALLS) {
        policy_version[policy_calls] = wolfBoot_get_blob_version(img->hdr);
        policy_confirmed[policy_calls] = confirmed;
    }
    policy_calls++;
    return 0;
}
#endif

static int mock_flash_protect_called = 0;
static haladdr_t mock_flash_protect_addr = 0;
static int mock_flash_protect_len = 0;

static void reset_mock_stats(void)
{
    wolfBoot_panicked = 0;
    wolfBoot_staged_ok = 0;
    mock_flash_protect_called = 0;
    mock_flash_protect_addr = 0;
    mock_flash_protect_len = 0;
}

int hal_flash_protect(haladdr_t address, int len)
{
    mock_flash_protect_called++;
    mock_flash_protect_addr = address;
    mock_flash_protect_len = len;
    return 0;
}

uint32_t get_version_ramloaded(void)
{
    return wolfBoot_get_blob_version(wolfboot_ram);
}

static void assert_part_state(uint8_t part, uint8_t expected)
{
    uint8_t st = 0xBB;
    ck_assert_int_eq(wolfBoot_get_partition_state(part, &st), 0);
    ck_assert_uint_eq(st, expected);
}


static void prepare_flash(void)
{
    int ret;
    ret = mmap_file("/tmp/wolfboot-unit-ext-file.bin", (void *)(uintptr_t)MOCK_ADDRESS_UPDATE,
            WOLFBOOT_PARTITION_SIZE + IMAGE_HEADER_SIZE, NULL);
    ck_assert(ret >= 0);
    ret = mmap_file("/tmp/wolfboot-unit-int-file.bin", (void *)(uintptr_t)MOCK_ADDRESS_BOOT,
            WOLFBOOT_PARTITION_SIZE + IMAGE_HEADER_SIZE, NULL);
    ck_assert(ret >= 0);
    ext_flash_unlock();
    ext_flash_erase(WOLFBOOT_PARTITION_BOOT_ADDRESS, WOLFBOOT_PARTITION_SIZE + IMAGE_HEADER_SIZE);
    ext_flash_erase(WOLFBOOT_PARTITION_UPDATE_ADDRESS, WOLFBOOT_PARTITION_SIZE + IMAGE_HEADER_SIZE);
    ext_flash_lock();
}

static void cleanup_flash(void)
{
    munmap((void *)WOLFBOOT_PARTITION_BOOT_ADDRESS, WOLFBOOT_PARTITION_SIZE + IMAGE_HEADER_SIZE);
    munmap((void *)WOLFBOOT_PARTITION_UPDATE_ADDRESS, WOLFBOOT_PARTITION_SIZE + IMAGE_HEADER_SIZE);
}


#define DIGEST_TLV_OFF_IN_HDR 28
static int add_payload(uint8_t part, uint32_t version, uint32_t size)
{
    uint32_t word;
    uint16_t word16;
    int i;
    uint8_t *base = (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS;
    int ret;
    wc_Sha256 sha;
    uint8_t digest[SHA256_DIGEST_SIZE];

    ret = wc_InitSha256_ex(&sha, NULL, INVALID_DEVID);
    if (ret != 0)
        return ret;


    if (part == PART_UPDATE)
        base = (uint8_t *)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    srandom(part); /* Ensure reproducible "random" image */


    ext_flash_unlock();
    ext_flash_write((uintptr_t)base, "WOLF", 4);
    printf("Written magic: \"WOLF\"\n");

    ext_flash_write((uintptr_t)base + 4, (void *)&size, 4);
    printf("Written size: %u\n", size);

    /* Headers */
    word = 4 << 16 | HDR_VERSION;
    ext_flash_write((uintptr_t)base + 8, (void *)&word, 4);
    ext_flash_write((uintptr_t)base + 12, (void *)&version, 4);
    printf("Written version: %u\n", version);

    word = 2 << 16 | HDR_IMG_TYPE;
    ext_flash_write((uintptr_t)base + 16, (void *)&word, 4);
    word16 = HDR_IMG_TYPE_AUTH_NONE | HDR_IMG_TYPE_APP;
    ext_flash_write((uintptr_t)base + 20, (void *)&word16, 2);
    printf("Written img_type: %04X\n", word16);

    /* Add 28B header to sha calculation */
    ret = wc_Sha256Update(&sha, base, DIGEST_TLV_OFF_IN_HDR);
    if (ret != 0)
        return ret;

    /* Payload */
    size += IMAGE_HEADER_SIZE;
    for (i = IMAGE_HEADER_SIZE; i < size; i+=4) {
        uint32_t word = (random() << 16) | random();
        ext_flash_write((uintptr_t)base + i, (void *)&word, 4);
    }
    for (i = IMAGE_HEADER_SIZE; i < size; i+= WOLFBOOT_SHA_BLOCK_SIZE) {
        int len = WOLFBOOT_SHA_BLOCK_SIZE;
        if ((size - i) < len)
            len = size - i;
        ret = wc_Sha256Update(&sha, base + i, len);
        if (ret != 0)
            return ret;
    }

    /* Calculate final digest */
    ret = wc_Sha256Final(&sha, digest);
    if (ret != 0)
        return ret;
    wc_Sha256Free(&sha);

    word = SHA256_DIGEST_SIZE << 16 | HDR_SHA256;
    ext_flash_write((uintptr_t)base + DIGEST_TLV_OFF_IN_HDR, (void *)&word, 4);
    ext_flash_write((uintptr_t)base + DIGEST_TLV_OFF_IN_HDR + 4, digest,
            SHA256_DIGEST_SIZE);
    printf("SHA digest written\n");
    for (i = 0; i < 32; i++) {
        printf("%02x ", digest[i]);
    }
    printf("\n");
    ext_flash_lock();

}

START_TEST (test_empty_panic)
{
    reset_mock_stats();
    prepare_flash();
    wolfBoot_start();
    ck_assert(!wolfBoot_staged_ok);
    cleanup_flash();

}
END_TEST


START_TEST (test_ramboot_invalid_header)
{
    struct wolfBoot_image img;
    uint8_t bad_magic[4] = { 'G', 'O', 'L', 'F' };
    int ret;

    reset_mock_stats();
    prepare_flash();
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS, bad_magic, sizeof(bad_magic));
    ext_flash_lock();

    memset(&img, 0, sizeof(img));
    ret = wolfBoot_ramboot(&img,
            (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS, wolfboot_ram);
    ck_assert_int_eq(ret, -1);
    cleanup_flash();
}
END_TEST

START_TEST (test_ramboot_oversize_rejected)
{
    struct wolfBoot_image img;
    uint32_t too_large = WOLFBOOT_PARTITION_SIZE;
    int ret;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);

    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS + 4,
            (const uint8_t *)&too_large, 4);
    ext_flash_lock();

    memset(&img, 0, sizeof(img));
    ret = wolfBoot_ramboot(&img,
            (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS, wolfboot_ram);
    ck_assert_int_eq(ret, -1);
    cleanup_flash();
}
END_TEST

START_TEST (test_ramboot_success)
{
    struct wolfBoot_image img;
    int ret;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);

    memset(&img, 0, sizeof(img));
    ret = wolfBoot_ramboot(&img,
            (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS, wolfboot_ram);
    ck_assert_int_eq(ret, 0);
    ck_assert_int_eq(img.not_ext, 1);
    ck_assert_int_eq(get_version_ramloaded(), 1);
    cleanup_flash();
}
END_TEST

/* F-13606: the version is a full 32-bit value; a version with the
 * high bit set must not be rejected by a signed int comparison. */
START_TEST (test_ramboot_high_bit_version)
{
    struct wolfBoot_image img;
    int ret;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 0x80000001, TEST_SIZE_SMALL);

    memset(&img, 0, sizeof(img));
    ret = wolfBoot_ramboot(&img,
            (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS, wolfboot_ram);
    ck_assert_int_eq(ret, 0);
    ck_assert_int_eq(img.not_ext, 1);
    cleanup_flash();
}
END_TEST

START_TEST (test_ramboot_short_read_rejected)
{
    struct wolfBoot_image img;
    int ret;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    mock_ext_flash_short_len = TEST_SIZE_SMALL;
    mock_ext_flash_short_bytes = 1;

    memset(&img, 0, sizeof(img));
    ret = wolfBoot_ramboot(&img,
            (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS, wolfboot_ram);

    /* Clear the short-read mock before asserting: the suite runs CK_NOFORK,
     * so a failing ck_assert longjmps past any cleanup below and would leave
     * every full-size ext_flash_read truncated for the next test. */
    mock_ext_flash_short_len = 0;
    mock_ext_flash_short_bytes = 0;
    ck_assert_int_eq(ret, -1);
    ck_assert_int_eq(img.not_ext, 0);
    cleanup_flash();
}
END_TEST

START_TEST (test_ramboot_overlap_predicate)
{
    /* wolfBoot occupies [0x1000, 0x2000) for these checks (the two-sided
     * range-intersection used by wolfBoot_ramboot's overlap guard). */
    const uintptr_t lo = 0x1000, hi = 0x2000;

    /* No overlap: image entirely below, entirely above, or exactly adjacent. */
    ck_assert_int_eq(ramboot_region_overlap(0x0100, 0x0900, lo, hi), 0);
    ck_assert_int_eq(ramboot_region_overlap(0x3000, 0x4000, lo, hi), 0);
    ck_assert_int_eq(ramboot_region_overlap(0x0800, 0x1000, lo, hi), 0); /* img_hi==wb_lo */
    ck_assert_int_eq(ramboot_region_overlap(0x2000, 0x2800, lo, hi), 0); /* img_lo==wb_hi */

    /* Overlap: straddle low edge, straddle high edge, image inside wolfBoot,
     * wolfBoot inside image. */
    ck_assert_int_ne(ramboot_region_overlap(0x0800, 0x1800, lo, hi), 0);
    ck_assert_int_ne(ramboot_region_overlap(0x1800, 0x2800, lo, hi), 0);
    ck_assert_int_ne(ramboot_region_overlap(0x1400, 0x1C00, lo, hi), 0);
    ck_assert_int_ne(ramboot_region_overlap(0x0800, 0x2800, lo, hi), 0);

    /* Unknown-origin fallback (wb_lo == 0): guard only that img is below wb_hi. */
    ck_assert_int_ne(ramboot_region_overlap(0x0100, 0x0900, 0, hi), 0);
    ck_assert_int_eq(ramboot_region_overlap(0x2000, 0x2800, 0, hi), 0);

    /* img_hi overflow (header+size wrapped so img_hi < img_lo) is rejected
     * conservatively as an overlap, regardless of the wolfBoot range. */
    ck_assert_int_ne(ramboot_region_overlap(0x0800, 0x0400, lo, hi), 0);
    ck_assert_int_ne(ramboot_region_overlap(0x3000, 0x0400, lo, hi), 0);
}
END_TEST


START_TEST (test_sunnyday_noupdate)
{
    uint8_t st = 0xBB;
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    printf("*** MEM: %p\n", WOLFBOOT_LOAD_ADDRESS);

    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert(get_version_ramloaded() == 1);
#if defined(WOLFBOOT_DUALBOOT) && defined(WOLFBOOT_FIXED_PARTITIONS)
    ck_assert_int_eq(wolfBoot_ramboot_part(), PART_BOOT);
#endif
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), -1);
#ifndef TZEN
    ck_assert_int_eq(mock_flash_protect_called, 1);
    ck_assert_uint_eq((uintptr_t)mock_flash_protect_addr,
        (uintptr_t)WOLFBOOT_ORIGIN);
    ck_assert_int_eq(mock_flash_protect_len, BOOTLOADER_PARTITION_SIZE);
#endif
    cleanup_flash();

}
END_TEST

START_TEST (test_forward_update_samesize_notrigger) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert(get_version_ramloaded() == 1);
    cleanup_flash();
}
END_TEST

START_TEST (test_forward_update_samesize) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert(get_version_ramloaded() == 2);
#if defined(WOLFBOOT_DUALBOOT) && defined(WOLFBOOT_FIXED_PARTITIONS)
    ck_assert_int_eq(wolfBoot_ramboot_part(), PART_UPDATE);
#endif
    assert_part_state(PART_UPDATE, IMG_STATE_TESTING);
    cleanup_flash();
}
END_TEST

START_TEST (test_forward_update_tolarger) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_LARGE);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert(get_version_ramloaded() == 2);
    assert_part_state(PART_UPDATE, IMG_STATE_TESTING);
    cleanup_flash();
}
END_TEST

START_TEST (test_forward_update_tosmaller) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_LARGE);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert(get_version_ramloaded() == 2);
    assert_part_state(PART_UPDATE, IMG_STATE_TESTING);
    cleanup_flash();
}
END_TEST

START_TEST (test_forward_update_sameversion_denied) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_LARGE);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert(get_version_ramloaded() == 1);
    ck_assert_uint_eq(*(uint32_t *)(wolfboot_ram + 4), TEST_SIZE_SMALL);
    ck_assert(*(uint32_t *)(WOLFBOOT_PARTITION_BOOT_ADDRESS + 4) == TEST_SIZE_SMALL);
    cleanup_flash();
}
END_TEST

START_TEST (test_update_oldversion_denied) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_LARGE);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert(get_version_ramloaded() == 2);
    ck_assert(*(uint32_t *)(WOLFBOOT_PARTITION_BOOT_ADDRESS + 4) == TEST_SIZE_SMALL);
    cleanup_flash();
}

START_TEST (test_invalid_update_type) {
    reset_mock_stats();
    prepare_flash();
    uint16_t word16 = 0xBAAD;
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 20, (void *)&word16, 2);
    ext_flash_lock();
    wolfBoot_update_trigger();
    wolfBoot_start();
    /* Failed update must fall back to the valid boot image, not panic. */
    ck_assert(wolfBoot_staged_ok);
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(get_version_ramloaded(), 1);
    cleanup_flash();
}

START_TEST (test_update_toolarge) {
    uint32_t very_large = WOLFBOOT_PARTITION_SIZE;
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_LARGE);
    /* Change the size in the header to be larger than the actual size */
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 4, (void *)&very_large, 4);
    ext_flash_lock();

    wolfBoot_update_trigger();
    wolfBoot_start();
    /* Failed update must fall back to the valid boot image, not panic. */
    ck_assert(wolfBoot_staged_ok);
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(get_version_ramloaded(), 1);
    cleanup_flash();
}

START_TEST (test_invalid_sha) {
    uint8_t bad_digest[SHA256_DIGEST_SIZE];
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    memset(bad_digest, 0xBA, SHA256_DIGEST_SIZE);
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + DIGEST_TLV_OFF_IN_HDR + 4, bad_digest, SHA256_DIGEST_SIZE);
    ext_flash_lock();
    wolfBoot_update_trigger();
    wolfBoot_start();
    /* Failed update must fall back to the valid boot image, not panic. */
    ck_assert(wolfBoot_staged_ok);
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(get_version_ramloaded(), 1);
    cleanup_flash();
}

START_TEST (test_both_images_corrupted_panics) {
    uint8_t bad_digest[SHA256_DIGEST_SIZE];
    reset_mock_stats();
    prepare_flash();
    /* Same version in both partitions: after a failure the loop must not
     * be stopped by the anti-rollback guard, only by noticing that both
     * candidates have already failed. */
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    /* Corrupt both digests: two present images (nonzero versions, so the
     * fallback check passes) that both fail verification. The boot loop
     * must panic once both have been tried, not alternate forever. */
    memset(bad_digest, 0xBA, SHA256_DIGEST_SIZE);
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS + DIGEST_TLV_OFF_IN_HDR + 4, bad_digest, SHA256_DIGEST_SIZE);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + DIGEST_TLV_OFF_IN_HDR + 4, bad_digest, SHA256_DIGEST_SIZE);
    ext_flash_lock();

    wolfBoot_start();
    ck_assert(!wolfBoot_staged_ok);
    ck_assert_int_eq(wolfBoot_panicked, 1);
    cleanup_flash();
}
END_TEST

START_TEST (test_emergency_rollback_to_older_version_denied) {
    uint8_t testing_flags[5] = { IMG_STATE_TESTING, 'B', 'O', 'O', 'T' };
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_SMALL);
    /* Set the testing flag in the last five bytes of the BOOT partition */
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS + WOLFBOOT_PARTITION_SIZE - 5,
            testing_flags, 5);
    ext_flash_lock();

    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
#ifdef WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED
    /* The unconfirmed image is dropped for the older confirmed one. */
    ck_assert_int_eq(get_version_ramloaded(), 1);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 0U);
#else
    ck_assert_int_eq(get_version_ramloaded(), 2);
#endif
    ck_assert_int_eq(wolfBoot_panicked, 0);
    cleanup_flash();
}

START_TEST (test_dualboot_candidate_rejects_testing_rollback_to_lower_version) {
    uint8_t testing_flags[5] = { IMG_STATE_TESTING, 'B', 'O', 'O', 'T' };
    int candidate;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_SMALL);

    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS + WOLFBOOT_PARTITION_SIZE - 5,
            testing_flags, 5);
    ext_flash_lock();

    candidate = wolfBoot_dualboot_candidate();
#ifdef WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED
    /* Falls back to the lower version. The unconfirmed slot is kept until
     * the loader has verified the fallback. */
    ck_assert_int_eq(candidate, PART_UPDATE);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2U);
    ck_assert_uint_eq(wolfBoot_update_firmware_version(), 1U);
    wolfBoot_dualboot_erase_rejected(candidate);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 0U);
    ck_assert_uint_eq(wolfBoot_update_firmware_version(), 1U);
#else
    ck_assert_int_eq(candidate, PART_BOOT);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2U);
#endif
    cleanup_flash();
}

#ifdef WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED
/* The fallback of an unconfirmed image fails verification: the unconfirmed
 * image must still be there to boot. */
START_TEST (test_rollback_unconfirmed_bad_fallback_keeps_image) {
    uint8_t testing_flags[5] = { IMG_STATE_TESTING, 'B', 'O', 'O', 'T' };
    uint8_t bad_digest[SHA256_DIGEST_SIZE];
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_SMALL);
    memset(bad_digest, 0xBA, SHA256_DIGEST_SIZE);
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS + WOLFBOOT_PARTITION_SIZE - 5,
            testing_flags, 5);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + DIGEST_TLV_OFF_IN_HDR + 4,
            bad_digest, SHA256_DIGEST_SIZE);
    ext_flash_lock();

    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(get_version_ramloaded(), 2);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2U);
    cleanup_flash();
}
END_TEST
#endif

/* An image booted from the update partition confirms that partition. */
START_TEST (test_success_part_update) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    assert_part_state(PART_UPDATE, IMG_STATE_TESTING);

    wolfBoot_success_part(PART_UPDATE);
    assert_part_state(PART_UPDATE, IMG_STATE_SUCCESS);

    /* Still selected, and kept, on the next boot. */
    ck_assert_int_eq(wolfBoot_dualboot_candidate(), PART_UPDATE);
    ck_assert_uint_eq(wolfBoot_update_firmware_version(), 2U);

    /* Any other partition id is ignored. */
    wolfBoot_success_part(PART_SWAP);
    wolfBoot_success_part(0xFF);
    assert_part_state(PART_UPDATE, IMG_STATE_SUCCESS);
    cleanup_flash();
}
END_TEST

/* An application running from the update partition arms an image it wrote
 * to the boot partition. */
#ifdef WOLFBOOT_CONFIRMED_IMAGE_POLICY
START_TEST (test_confirmed_policy_before_trial) {
    reset_mock_stats();
    policy_calls = 0;
    prepare_flash();
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    wolfBoot_success_part(PART_BOOT);
    add_payload(PART_UPDATE, 3, TEST_SIZE_SMALL);
    wolfBoot_update_trigger_part(PART_UPDATE);
    wolfBoot_start();
    ck_assert_uint_eq(get_version_ramloaded(), 3U);
    /* The confirmed v2 policy is applied before v3 is verified */
    ck_assert_int_eq(policy_calls, 2);
    ck_assert_uint_eq(policy_version[0], 2U);
    ck_assert_int_eq(policy_confirmed[0], 1);
    ck_assert_uint_eq(policy_version[1], 3U);
    ck_assert_int_eq(policy_confirmed[1], 0);

    /* A later boot of the trial image does not repeat the commit pass */
    policy_calls = 0;
    wolfBoot_start();
    ck_assert_uint_eq(get_version_ramloaded(), 3U);
    ck_assert_int_eq(policy_calls, 1);
    cleanup_flash();
}
END_TEST
#endif

#ifdef WOLFBOOT_CONFIRMED_IMAGE_POLICY
/* A newer image written without the update trigger gets the same pass */
START_TEST (test_confirmed_policy_before_unstaged_image) {
    reset_mock_stats();
    policy_calls = 0;
    prepare_flash();
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    wolfBoot_success_part(PART_BOOT);
    add_payload(PART_UPDATE, 3, TEST_SIZE_SMALL);
    wolfBoot_start();
    ck_assert_uint_eq(get_version_ramloaded(), 3U);
    ck_assert_int_eq(policy_calls, 2);
    ck_assert_uint_eq(policy_version[0], 2U);
    ck_assert_int_eq(policy_confirmed[0], 1);
    ck_assert_uint_eq(policy_version[1], 3U);
    ck_assert_int_eq(policy_confirmed[1], 0);
    cleanup_flash();
}
END_TEST
#endif

START_TEST (test_update_trigger_part_boot) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_update_trigger_part(PART_UPDATE);
    assert_part_state(PART_UPDATE, IMG_STATE_UPDATING);
    wolfBoot_start();
    ck_assert_uint_eq(get_version_ramloaded(), 2U);
    wolfBoot_success_part(PART_UPDATE);

    add_payload(PART_BOOT, 3, TEST_SIZE_SMALL);
    /* Any other partition id is ignored. */
    wolfBoot_update_trigger_part(PART_SWAP);
    wolfBoot_update_trigger_part(0xFF);
    assert_part_state(PART_UPDATE, IMG_STATE_SUCCESS);
    wolfBoot_update_trigger_part(PART_BOOT);
    assert_part_state(PART_BOOT, IMG_STATE_UPDATING);
    assert_part_state(PART_UPDATE, IMG_STATE_SUCCESS);

    wolfBoot_start();
    ck_assert_uint_eq(get_version_ramloaded(), 3U);
    ck_assert_int_eq(wolfBoot_ramboot_part(), PART_BOOT);
    assert_part_state(PART_BOOT, IMG_STATE_TESTING);
    assert_part_state(PART_UPDATE, IMG_STATE_SUCCESS);

#ifdef WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED
    /* Reset without confirming: back to the confirmed update partition. */
    wolfBoot_start();
    ck_assert_uint_eq(get_version_ramloaded(), 2U);
    ck_assert_int_eq(wolfBoot_ramboot_part(), PART_UPDATE);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 0U);
#endif
    cleanup_flash();
}
END_TEST

START_TEST (test_emergency_rollback_failure_due_to_bad_update) {
    uint8_t testing_flags[5] = { IMG_STATE_TESTING, 'B', 'O', 'O', 'T' };
    uint8_t wrong_update_magic[4] = { 'G', 'O', 'L', 'F' };
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_SMALL);
    /* Set the testing flag in the last five bytes of the BOOT partition */
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS + WOLFBOOT_PARTITION_SIZE - 5,
            testing_flags, 5);
    ext_flash_lock();

    /* Corrupt the update */
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS, wrong_update_magic, 4);
    ext_flash_lock();

    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert(get_version_ramloaded() == 2);
    cleanup_flash();
}

START_TEST (test_empty_boot_partition_update) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_UPDATE, 5, TEST_SIZE_SMALL);
    wolfBoot_start();
    ck_assert(wolfBoot_staged_ok);
    ck_assert(get_version_ramloaded() == 5);
    cleanup_flash();
}

START_TEST (test_empty_boot_but_update_sha_corrupted_denied) {
    uint8_t bad_digest[SHA256_DIGEST_SIZE];
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_UPDATE, 5, TEST_SIZE_SMALL);
    memset(bad_digest, 0xBA, SHA256_DIGEST_SIZE);
    ext_flash_unlock();
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + DIGEST_TLV_OFF_IN_HDR + 4, bad_digest, SHA256_DIGEST_SIZE);
    ext_flash_lock();
    wolfBoot_start();
    /* We expect to panic */
    ck_assert(!wolfBoot_staged_ok);
    cleanup_flash();
}


Suite *wolfboot_suite(void)
{
    /* Suite initialization */
    Suite *s = suite_create("wolfboot");

    /* Test cases */
    TCase *empty_panic = tcase_create("Empty partition panic test");
    TCase *ramboot_invalid_header = tcase_create("Ramboot invalid header");
    TCase *ramboot_oversize = tcase_create("Ramboot oversize");
    TCase *ramboot_success = tcase_create("Ramboot success");
    TCase *ramboot_high_bit = tcase_create("Ramboot high-bit version");
    TCase *ramboot_short_read = tcase_create("Ramboot short read");
    TCase *ramboot_overlap = tcase_create("Ramboot overlap predicate");
    TCase *sunnyday_noupdate =
        tcase_create("Sunny day test with no update available");
    TCase *forward_update_samesize =
        tcase_create("Forward update with same size");
    TCase *forward_update_tolarger =
        tcase_create("Forward update to larger size");
    TCase *forward_update_tosmaller = tcase_create("Forward update to smaller size");
    TCase *forward_update_sameversion_denied =
        tcase_create("Forward update to same version denied");
    TCase *update_oldversion_denied =
        tcase_create("Update to older version denied");
    TCase *invalid_update_type =
        tcase_create("Invalid update type");
    TCase *update_toolarge = tcase_create("Update too large");
    TCase *invalid_sha = tcase_create("Invalid SHA digest");
    TCase *emergency_rollback = tcase_create("Emergency rollback");
    TCase *dualboot_candidate_rollback_denied =
        tcase_create("Dualboot candidate rollback denied");
    TCase *emergency_rollback_failure_due_to_bad_update = tcase_create("Emergency rollback failure due to bad update");
    TCase *empty_boot_partition_update = tcase_create("Empty boot partition update");
    TCase *empty_boot_but_update_sha_corrupted_denied = tcase_create("Empty boot partition but update SHA corrupted");
    TCase *both_images_corrupted = tcase_create("Both images corrupted");



    tcase_add_test(empty_panic, test_empty_panic);
    tcase_add_test(ramboot_invalid_header, test_ramboot_invalid_header);
    tcase_add_test(ramboot_oversize, test_ramboot_oversize_rejected);
    tcase_add_test(ramboot_success, test_ramboot_success);
    tcase_add_test(ramboot_high_bit, test_ramboot_high_bit_version);
    tcase_add_test(ramboot_short_read, test_ramboot_short_read_rejected);
    tcase_add_test(ramboot_overlap, test_ramboot_overlap_predicate);
    tcase_add_test(sunnyday_noupdate, test_sunnyday_noupdate);
    tcase_add_test(forward_update_samesize, test_forward_update_samesize);
    tcase_add_test(forward_update_tolarger, test_forward_update_tolarger);
    tcase_add_test(forward_update_tosmaller, test_forward_update_tosmaller);
    tcase_add_test(forward_update_sameversion_denied, test_forward_update_sameversion_denied);
    tcase_add_test(update_oldversion_denied, test_update_oldversion_denied);
    tcase_add_test(invalid_update_type, test_invalid_update_type);
    tcase_add_test(update_toolarge, test_update_toolarge);
    tcase_add_test(invalid_sha, test_invalid_sha);
    tcase_add_test(emergency_rollback, test_emergency_rollback_to_older_version_denied);
    tcase_add_test(dualboot_candidate_rollback_denied,
        test_dualboot_candidate_rejects_testing_rollback_to_lower_version);
    tcase_add_test(emergency_rollback_failure_due_to_bad_update, test_emergency_rollback_failure_due_to_bad_update);
#ifdef WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED
    tcase_add_test(emergency_rollback_failure_due_to_bad_update,
        test_rollback_unconfirmed_bad_fallback_keeps_image);
#endif
    tcase_add_test(emergency_rollback, test_success_part_update);
    tcase_add_test(emergency_rollback, test_update_trigger_part_boot);
#ifdef WOLFBOOT_CONFIRMED_IMAGE_POLICY
    tcase_add_test(emergency_rollback, test_confirmed_policy_before_trial);
    tcase_add_test(emergency_rollback, test_confirmed_policy_before_unstaged_image);
#endif
    tcase_add_test(empty_boot_partition_update, test_empty_boot_partition_update);
    tcase_add_test(empty_boot_but_update_sha_corrupted_denied, test_empty_boot_but_update_sha_corrupted_denied);
    tcase_add_test(both_images_corrupted, test_both_images_corrupted_panics);



    suite_add_tcase(s, empty_panic);
    suite_add_tcase(s, ramboot_invalid_header);
    suite_add_tcase(s, ramboot_oversize);
    suite_add_tcase(s, ramboot_success);
    suite_add_tcase(s, ramboot_high_bit);
    suite_add_tcase(s, ramboot_short_read);
    suite_add_tcase(s, ramboot_overlap);
    suite_add_tcase(s, sunnyday_noupdate);
    suite_add_tcase(s, forward_update_samesize);
    suite_add_tcase(s, forward_update_tolarger);
    suite_add_tcase(s, forward_update_tosmaller);
    suite_add_tcase(s, forward_update_sameversion_denied);
    suite_add_tcase(s, update_oldversion_denied);
    suite_add_tcase(s, invalid_update_type);
    suite_add_tcase(s, update_toolarge);
    suite_add_tcase(s, invalid_sha);
    suite_add_tcase(s, emergency_rollback);
    suite_add_tcase(s, dualboot_candidate_rollback_denied);
    suite_add_tcase(s, emergency_rollback_failure_due_to_bad_update);
    suite_add_tcase(s, empty_boot_partition_update);
    suite_add_tcase(s, empty_boot_but_update_sha_corrupted_denied);
    suite_add_tcase(s, both_images_corrupted);


    /* Set timeout for tests */
    tcase_set_timeout(empty_panic, 5);
    tcase_set_timeout(ramboot_invalid_header, 5);
    tcase_set_timeout(ramboot_oversize, 5);
    tcase_set_timeout(ramboot_success, 5);
    tcase_set_timeout(ramboot_short_read, 5);
    tcase_set_timeout(ramboot_overlap, 5);
    tcase_set_timeout(sunnyday_noupdate, 5);
    tcase_set_timeout(forward_update_samesize, 5);
    tcase_set_timeout(forward_update_tolarger, 5);
    tcase_set_timeout(forward_update_tosmaller, 5);
    tcase_set_timeout(forward_update_sameversion_denied, 5);
    tcase_set_timeout(update_oldversion_denied, 5);
    tcase_set_timeout(invalid_update_type, 5);
    tcase_set_timeout(update_toolarge, 5);
    tcase_set_timeout(invalid_sha, 5);
    tcase_set_timeout(emergency_rollback, 5);
    tcase_set_timeout(dualboot_candidate_rollback_denied, 5);
    tcase_set_timeout(emergency_rollback_failure_due_to_bad_update, 5);
    tcase_set_timeout(empty_boot_partition_update, 5);
    tcase_set_timeout(empty_boot_but_update_sha_corrupted_denied, 5);
    tcase_set_timeout(both_images_corrupted, 5);


    return s;
}


int main(int argc, char *argv[])
{
    int fails;
    argv0 = strdup(argv[0]);
    Suite *s = wolfboot_suite();
    SRunner *sr = srunner_create(s);
#if (NO_FORK == 1)
    srunner_set_fork_status(sr, CK_NOFORK);
#endif
    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
