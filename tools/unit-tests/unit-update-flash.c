/* unit-update-flash.c
 *
 * unit tests for update procedures in update_flash.c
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
#define TEST_SIZE_SMALL 5300
#define TEST_SIZE_LARGE 9800

#define NO_FORK 0 /* Set to 1 to disable fork mode (e.g. for gdb debugging) */

#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include "user_settings.h"
#include "wolfboot/wolfboot.h"
#ifdef WOLFBOOT_ENCRYPT_CACHE
extern uint8_t unit_encrypt_cache[];
#endif
#if defined(EXT_ENCRYPTED) && !defined(CUSTOM_ENCRYPT_KEY)
/* UNIT_TEST reads the cipher key from RAM while hal_set_key uses flash. */
#ifdef NVM_FLASH_WRITEONCE
/* The cipher selects either trailer copy, one sector apart. */
static uint8_t mock_key_slots[WOLFBOOT_SECTOR_SIZE + ENCRYPT_KEY_SIZE +
    ENCRYPT_NONCE_SIZE];
#define ENCRYPT_KEY (mock_key_slots + WOLFBOOT_SECTOR_SIZE)
#else
static uint8_t ENCRYPT_KEY[ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE];
#endif
#endif
#include "libwolfboot.c"
#ifdef WOLFBOOT_ENCRYPT_CACHE
uint8_t unit_encrypt_cache[NVM_CACHE_SIZE];
#endif
#ifdef DELTA_UPDATES
#define wb_patch_init unit_test_wb_patch_init
#define wb_patch unit_test_wb_patch
#endif
#include "update_flash.c"
#ifdef DELTA_UPDATES
#undef wb_patch_init
#undef wb_patch
#endif
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <check.h>
#include "unit-mock-flash.c"
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/sha256.h>

const char *argv0;

#ifdef CUSTOM_PARTITION_TRAILER
/* Trailers kept outside the partitions, laid out like the standard ones:
 * magic in the last 4 bytes, then state and sector flags going down. */
#define MOCK_TRAILER_SIZE 64
static uint8_t mock_trailer[2][MOCK_TRAILER_SIZE];
#include <setjmp.h>
/* Power cut injection: the write that brings the countdown to zero is lost.
 * Setting bits back erases the trailer first, so a cut then erases it. */
static int trailer_cut_countdown;
static jmp_buf trailer_cut_jmp;

static void trailer_store_cut(uint8_t part, uint8_t *dst, const uint8_t *val,
    uint32_t len)
{
    uint32_t i;
    if (trailer_cut_countdown > 0 && --trailer_cut_countdown == 0) {
        for (i = 0; i < len; i++) {
            if ((val[i] & ~dst[i]) != 0) {
                memset(mock_trailer[part == PART_BOOT ? 0 : 1], 0xFF,
                    MOCK_TRAILER_SIZE);
                break;
            }
        }
        longjmp(trailer_cut_jmp, 1);
    }
    memcpy(dst, val, len);
}

uint8_t* get_trailer_at(uint8_t part, uint32_t at)
{
    uint8_t *t = mock_trailer[part == PART_BOOT ? 0 : 1];
    if (at == 0)
        return t + MOCK_TRAILER_SIZE - 4;
    ck_assert_uint_lt(at, MOCK_TRAILER_SIZE - 4);
    return t + MOCK_TRAILER_SIZE - 4 - at;
}

void set_trailer_at(uint8_t part, uint32_t at, uint8_t val)
{
    ck_assert_msg(!locked || !ext_locked, "Trailer written with FLASH locked");
    trailer_store_cut(part, get_trailer_at(part, at), &val, 1);
}

void set_partition_magic(uint8_t part)
{
    uint32_t magic = WOLFBOOT_MAGIC_TRAIL;
    trailer_store_cut(part, get_trailer_at(part, 0), (uint8_t *)&magic,
        sizeof(magic));
}
#endif

static void reset_mock_stats(void);
static void prepare_flash(void);
static void cleanup_flash(void);
static int add_payload_type(uint8_t part, uint32_t version, uint32_t size,
    uint16_t img_type);

static uint32_t host_to_img_u32(uint32_t val)
{
#ifdef BIG_ENDIAN_ORDER
    return (((val & 0x000000FFu) << 24) |
            ((val & 0x0000FF00u) << 8) |
            ((val & 0x00FF0000u) >> 8) |
            ((val & 0xFF000000u) >> 24));
#else
    return val;
#endif
}

static uint16_t host_to_img_u16(uint16_t val)
{
#ifdef BIG_ENDIAN_ORDER
    return (uint16_t)(((val & 0x00FFu) << 8) |
                      ((val & 0xFF00u) >> 8));
#else
    return val;
#endif
}

/* The update partition is written by the update tool through the
 * encryption-aware writer: in EXT_ENCRYPTED builds a raw write would leave
 * plaintext in flash that the bootloader then decrypts. The swap partition
 * is written raw, since its content is already encrypted when staged. */
#ifndef EXT_FLASH
/* UPDATE in internal flash: the mock's ext_flash_* calls write the same memory */
static int ext_flash_check_write(uintptr_t addr, const uint8_t *data, int len)
{
    return ext_flash_write(addr, data, len);
}

static int ext_flash_check_read(uintptr_t addr, uint8_t *data, int len)
{
    return ext_flash_read(addr, data, len);
}
#endif

static int update_part_write(uintptr_t addr, const void *buf, int len)
{
    return ext_flash_check_write(addr, buf, len);
}

/* Split flags need both devices for the internal UPDATE magic and the
 * external sector flags. */
static void update_flags_unlock(void)
{
#if defined(WOLFBOOT_PARTITION_FLAGS_HOME) || !defined(EXT_FLASH)
    hal_flash_unlock();
#endif
#if defined(EXT_FLASH) && !defined(FLAGS_HOME)
    ext_flash_unlock();
#endif
}

static void update_flags_lock(void)
{
#if defined(WOLFBOOT_PARTITION_FLAGS_HOME) || !defined(EXT_FLASH)
    hal_flash_lock();
#endif
#if defined(EXT_FLASH) && !defined(FLAGS_HOME)
    ext_flash_lock();
#endif
}

#ifdef WOLFBOOT_PARTITION_FLAGS_HOME
/* The BOOT trailer also holds the UPDATE flags, which a refused resume clears */
#define BOOT_IMAGE_AREA (WOLFBOOT_PARTITION_SIZE - 2 * WOLFBOOT_SECTOR_SIZE)
#else
#define BOOT_IMAGE_AREA WOLFBOOT_PARTITION_SIZE
#endif

static void ext_flash_write_le16(uintptr_t addr, uint16_t val)
{
    uint8_t le[2];
    le[0] = (uint8_t)(val & 0xFFu);
    le[1] = (uint8_t)((val >> 8) & 0xFFu);
    update_part_write(addr, le, sizeof(le));
}

static void ext_flash_write_le32(uintptr_t addr, uint32_t val)
{
    uint8_t le[4];
    le[0] = (uint8_t)(val & 0xFFu);
    le[1] = (uint8_t)((val >> 8) & 0xFFu);
    le[2] = (uint8_t)((val >> 16) & 0xFFu);
    le[3] = (uint8_t)((val >> 24) & 0xFFu);
    update_part_write(addr, le, sizeof(le));
}

#ifdef DELTA_UPDATES
static int mock_wb_patch_init_calls = 0;
static uint8_t *mock_wb_patch_init_patch = NULL;
static uint32_t mock_wb_patch_init_psz = 0;
static int mock_wb_patch_ret = 0;
static uint32_t mock_wb_patch_fw_size;
static int mock_wb_patch_first_block;
static uint32_t mock_wb_patch_calls;

int unit_test_wb_patch_init(WB_PATCH_CTX *bm, uint8_t *src, uint32_t ssz,
    uint8_t *patch, uint32_t psz)
{
    (void)bm;
    (void)src;
    (void)ssz;
    mock_wb_patch_init_calls++;
    mock_wb_patch_first_block = 1;
    mock_wb_patch_init_patch = patch;
    mock_wb_patch_init_psz = psz;
    return 0;
}

int unit_test_wb_patch(WB_PATCH_CTX *ctx, uint8_t *dst, uint32_t len)
{
    (void)ctx;
    mock_wb_patch_calls++;
    if (mock_wb_patch_ret > 0) {
        /* Deterministic staged content: the delta loop copies this into
         * BOOT, and the sector-0 size check reads the size word back. */
        memset(dst, 0, len);
        if (mock_wb_patch_first_block &&
                mock_wb_patch_ret >= 2 * WOLFBOOT_HDR_U32_SZ) {
            uint32_t magic = host_to_img_u32(WOLFBOOT_MAGIC);
            uint32_t size = host_to_img_u32(mock_wb_patch_fw_size);

            memcpy(dst, &magic, sizeof(magic));
            memcpy(dst + sizeof(magic), &size, sizeof(size));
        }
        mock_wb_patch_first_block = 0;
    }
    return mock_wb_patch_ret;
}
#endif

#ifdef EXT_ENCRYPTED
static int mock_get_encrypt_key_ret = 0;
#ifdef CUSTOM_ENCRYPT_KEY
static int mock_set_encrypt_key_ret = 0;
static int mock_set_encrypt_key_calls = 0;
static int mock_erase_encrypt_key_calls = 0;
#endif

int wolfBoot_get_encrypt_key(uint8_t *k, uint8_t *nonce)
{
    int i;
    if (mock_get_encrypt_key_ret != 0)
        return mock_get_encrypt_key_ret;
    for (i = 0; i < ENCRYPT_KEY_SIZE; i++) {
        k[i] = (uint8_t)(i + 1);
    }
    for (i = 0; i < ENCRYPT_NONCE_SIZE; i++) {
        nonce[i] = (uint8_t)(0xA5 + i);
    }
    return 0;
}

#ifdef CUSTOM_ENCRYPT_KEY
int wolfBoot_set_encrypt_key(const uint8_t *key, const uint8_t *nonce)
{
    (void)nonce;
    (void)key;
    mock_set_encrypt_key_calls++;
    return mock_set_encrypt_key_ret;
}

int wolfBoot_erase_encrypt_key(void)
{
    mock_erase_encrypt_key_calls++;
    return 0;
}
#endif
#endif

#ifndef UNIT_TEST_SELF_UPDATE_ONLY
START_TEST (test_boot_success_sets_state)
{
    uint8_t state = 0;

    reset_mock_stats();
    prepare_flash();
    hal_flash_unlock();
    wolfBoot_set_partition_state(PART_BOOT, IMG_STATE_TESTING);
    hal_flash_lock();

    wolfBoot_success();

    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &state), 0);
    ck_assert_uint_eq(state, IMG_STATE_SUCCESS);

    cleanup_flash();
}
END_TEST
#endif

#ifdef CUSTOM_ENCRYPT_KEY
/* wolfBoot_success() must erase the temporary firmware-decryption key
 * from the partition trailer as part of confirming an update. The mock
 * records the call; without the erase the plaintext key would stay
 * resident in flash. */
START_TEST (test_boot_success_erases_encrypt_key)
{
    uint8_t state = 0;

    reset_mock_stats();
    prepare_flash();
    hal_flash_unlock();
    wolfBoot_set_partition_state(PART_BOOT, IMG_STATE_TESTING);
    hal_flash_lock();

    wolfBoot_success();

    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &state), 0);
    ck_assert_uint_eq(state, IMG_STATE_SUCCESS);
    ck_assert_int_eq(mock_erase_encrypt_key_calls, 1);

    cleanup_flash();
}
END_TEST
#endif

Suite *wolfboot_suite(void);

int wolfBoot_staged_ok = 0;
const uint32_t *wolfBoot_stage_address = (uint32_t *) 0xFFFFFFFF;
#ifdef WOLFBOOT_HOOK_BOOT
static int mock_hook_corrupt_signature = 0;
#endif
#ifdef RAM_CODE
static int arch_reboot_called = 0;
unsigned int _start_text = MOCK_ADDRESS_BOOT;
#endif

void do_boot(const uint32_t *address)
{
    /* Mock of do_boot */
#ifndef ARCH_SIM
    if (wolfBoot_panicked)
        return;
#endif
    wolfBoot_staged_ok++;
    wolfBoot_stage_address = address;
    printf("Called do_boot with address %p\n", address);
}

static int mock_flash_protect_called = 0;
static haladdr_t mock_flash_protect_addr = 0;
static int mock_flash_protect_len = 0;

int hal_flash_protect(haladdr_t address, int len)
{
    mock_flash_protect_called++;
    mock_flash_protect_addr = address;
    mock_flash_protect_len = len;
    return 0;
}

#ifdef WOLFBOOT_HOOK_BOOT
void wolfBoot_hook_boot(struct wolfBoot_image *boot_img)
{
    if (mock_hook_corrupt_signature != 0)
        boot_img->signature_ok = 0;
}
#endif

static void reset_mock_stats(void)
{
    wolfBoot_staged_ok = 0;
#ifdef EXT_ENCRYPTED
    mock_get_encrypt_key_ret = 0;
#ifndef CUSTOM_ENCRYPT_KEY
    wolfBoot_get_encrypt_key(ENCRYPT_KEY, ENCRYPT_KEY + ENCRYPT_KEY_SIZE);
#ifdef NVM_FLASH_WRITEONCE
    memcpy(mock_key_slots, ENCRYPT_KEY, ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE);
#endif
#endif
#endif
#ifdef CUSTOM_ENCRYPT_KEY
    mock_set_encrypt_key_ret = 0;
    mock_set_encrypt_key_calls = 0;
    mock_erase_encrypt_key_calls = 0;
#endif
#ifndef ARCH_SIM
    wolfBoot_panicked = 0;
#endif
    erased_boot = 0;
    erased_update = 0;
    erased_swap = 0;
    erased_nvm_bank0 = 0;
    erased_nvm_bank1 = 0;
    erased_vault = 0;
    ext_flash_reset_lock();
#ifdef RAM_CODE
    arch_reboot_called = 0;
#endif
#ifdef DELTA_UPDATES
    mock_wb_patch_init_calls = 0;
    mock_wb_patch_init_patch = NULL;
    mock_wb_patch_init_psz = 0;
    mock_wb_patch_ret = 0;
    mock_wb_patch_fw_size = TEST_SIZE_SMALL;
    mock_wb_patch_calls = 0;
#endif
#ifdef WOLFBOOT_HOOK_BOOT
    mock_hook_corrupt_signature = 0;
#endif
    mock_flash_protect_called = 0;
    mock_flash_protect_addr = 0;
    mock_flash_protect_len = 0;
}

static void clear_erase_stats(void)
{
    erased_boot = 0;
    erased_update = 0;
    erased_swap = 0;
    erased_nvm_bank0 = 0;
    erased_nvm_bank1 = 0;
    erased_vault = 0;
}


static void prepare_flash(void)
{
    int ret;
    ret = mmap_file("/tmp/wolfboot-unit-ext-file.bin", (void *)MOCK_ADDRESS_UPDATE,
            WOLFBOOT_PARTITION_SIZE, NULL);
    ck_assert(ret >= 0);
    ret = mmap_file("/tmp/wolfboot-unit-int-file.bin", (void *)MOCK_ADDRESS_BOOT,
            WOLFBOOT_PARTITION_SIZE, NULL);
    ck_assert(ret >= 0);
    ret = mmap_file("/tmp/wolfboot-unit-swap.bin", (void *)MOCK_ADDRESS_SWAP,
            WOLFBOOT_SECTOR_SIZE, NULL);
    ck_assert(ret >= 0);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    ret = mmap_file("/tmp/wolfboot-unit-diag.bin",
            (void *)(uintptr_t)WOLFBOOT_DIAGNOSTICS_ADDRESS,
            WOLFBOOT_DIAGNOSTICS_SECTORS * WOLFBOOT_SECTOR_SIZE, NULL);
    ck_assert(ret >= 0);
#endif
    hal_flash_unlock();
    hal_flash_erase(WOLFBOOT_PARTITION_BOOT_ADDRESS, WOLFBOOT_PARTITION_SIZE);
    hal_flash_erase(WOLFBOOT_PARTITION_UPDATE_ADDRESS, WOLFBOOT_PARTITION_SIZE);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    hal_flash_erase(WOLFBOOT_DIAGNOSTICS_ADDRESS,
        WOLFBOOT_DIAGNOSTICS_SECTORS * WOLFBOOT_SECTOR_SIZE);
#endif
    hal_flash_lock();
#ifdef CUSTOM_PARTITION_TRAILER
    memset(mock_trailer, 0xFF, sizeof(mock_trailer));
#endif
}

static void cleanup_flash(void)
{
    munmap((void *)MOCK_ADDRESS_UPDATE, WOLFBOOT_PARTITION_SIZE);
    munmap((void *)MOCK_ADDRESS_BOOT, WOLFBOOT_PARTITION_SIZE);
    munmap((void *)MOCK_ADDRESS_SWAP, WOLFBOOT_SECTOR_SIZE);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    munmap((void *)(uintptr_t)WOLFBOOT_DIAGNOSTICS_ADDRESS,
        WOLFBOOT_DIAGNOSTICS_SECTORS * WOLFBOOT_SECTOR_SIZE);
#endif
}

/* Write the boot trailer: state byte followed by the 4-byte magic */
static void write_boot_trailer(const uint8_t *trailer)
{
#ifdef CUSTOM_PARTITION_TRAILER
    set_partition_magic(PART_BOOT);
    set_trailer_at(PART_BOOT, 1, trailer[0]);
#else
    hal_flash_write(PART_BOOT_ENDFLAGS - 5, trailer, 5);
#endif
}


#define DIGEST_TLV_OFF_IN_HDR 28
#ifdef EXT_ENCRYPTED
static int add_payload_encrypted(uint8_t part, uint32_t version, uint32_t size,
    int use_fallback_iv);
#endif

static int add_payload(uint8_t part, uint32_t version, uint32_t size)
{
    return add_payload_type(part, version, size,
            HDR_IMG_TYPE_AUTH_NONE | HDR_IMG_TYPE_APP);
}

static int add_payload_type(uint8_t part, uint32_t version, uint32_t size,
    uint16_t img_type)
{
#ifdef EXT_ENCRYPTED
    /* The update partition holds ciphertext in EXT_ENCRYPTED builds (the
     * update tool writes through the encryption-aware writer); build the
     * plaintext image and encrypt it in. add_payload_encrypted builds the
     * AUTH_NONE|APP image type, which is what every PART_UPDATE caller
     * compiled in the encrypted targets uses. */
    if (part == PART_UPDATE)
        return add_payload_encrypted(part, version, size, 0);
#endif
    uint32_t word;
    uint32_t magic = WOLFBOOT_MAGIC;
    uint32_t size_img = host_to_img_u32(size);
    uint32_t version_img = host_to_img_u32(version);
    uint16_t img_type_img = host_to_img_u16(img_type);
    int i;
    uint8_t *base = (uint8_t *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS;
    int ret;
    wc_Sha256 sha;
    uint8_t digest[SHA256_DIGEST_SIZE];
    uint8_t hdr_pad[IMAGE_HEADER_SIZE];

    ret = wc_InitSha256_ex(&sha, NULL, INVALID_DEVID);
    if (ret != 0)
        return ret;


    if (part == PART_UPDATE)
        base = (uint8_t *)(uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    srandom(part); /* Ensure reproducible "random" image */


    hal_flash_unlock();
    /* The sign tool pads the header with 0xFF, whatever flash erases to */
    memset(hdr_pad, 0xFF, sizeof(hdr_pad));
    hal_flash_write((uintptr_t)base, hdr_pad, sizeof(hdr_pad));
    hal_flash_write((uintptr_t)base, (void *)&magic, 4);
    printf("Written magic: 0x%08X\n", magic);

    hal_flash_write((uintptr_t)base + 4, (void *)&size_img, 4);
    printf("Written size: %u\n", size);

    /* Headers */
    word = 4 << 16 | HDR_VERSION;
    hal_flash_write((uintptr_t)base + 8, (void *)&word, 4);
    hal_flash_write((uintptr_t)base + 12, (void *)&version_img, 4);
    printf("Written version: %u\n", version);

    word = 2 << 16 | HDR_IMG_TYPE;
    hal_flash_write((uintptr_t)base + 16, (void *)&word, 4);
    hal_flash_write((uintptr_t)base + 20, (void *)&img_type_img, 2);
    printf("Written img_type: %04X\n", img_type);

    /* Add 28B header to sha calculation */
    ret = wc_Sha256Update(&sha, base, DIGEST_TLV_OFF_IN_HDR);
    if (ret != 0)
        return ret;

    /* Payload */
    size += IMAGE_HEADER_SIZE;
    for (i = IMAGE_HEADER_SIZE; i < size; i+=4) {
        uint32_t word = (random() << 16) | random();
        hal_flash_write((uintptr_t)base + i, (void *)&word, 4);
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
    hal_flash_write((uintptr_t)base + DIGEST_TLV_OFF_IN_HDR, (void *)&word, 4);
    hal_flash_write((uintptr_t)base + DIGEST_TLV_OFF_IN_HDR + 4, digest,
            SHA256_DIGEST_SIZE);
    printf("SHA digest written\n");
    for (i = 0; i < 32; i++) {
        printf("%02x ", digest[i]);
    }
    printf("\n");
    hal_flash_lock();

}

#ifdef RAM_CODE
void arch_reboot(void)
{
    arch_reboot_called++;
}

START_TEST (test_self_update_sameversion_erased)
{
    reset_mock_stats();
    prepare_flash();
    clear_erase_stats();
    add_payload_type(PART_UPDATE, WOLFBOOT_VERSION, TEST_SIZE_SMALL,
        HDR_IMG_TYPE_WOLFBOOT | HDR_IMG_TYPE_AUTH);
    update_flags_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_UPDATING);
    update_flags_lock();

    wolfBoot_check_self_update();

    ck_assert_int_eq(arch_reboot_called, 0);
    ck_assert_int_ge(erased_update, 1);
    ck_assert_uint_eq(*(uint32_t *)(uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS,
        0xFFFFFFFFu);
    cleanup_flash();
}
END_TEST

START_TEST (test_self_update_oldversion_erased)
{
    reset_mock_stats();
    prepare_flash();
    clear_erase_stats();
    add_payload_type(PART_UPDATE, WOLFBOOT_VERSION - 1, TEST_SIZE_SMALL,
        HDR_IMG_TYPE_WOLFBOOT | HDR_IMG_TYPE_AUTH);
    update_flags_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_UPDATING);
    update_flags_lock();

    wolfBoot_check_self_update();

    ck_assert_int_eq(arch_reboot_called, 0);
    ck_assert_int_ge(erased_update, 1);
    ck_assert_uint_eq(*(uint32_t *)(uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS,
        0xFFFFFFFFu);
    cleanup_flash();
}
END_TEST

START_TEST (test_self_update_newversion_invalid_integrity_denied)
{
    uint8_t bad_digest[SHA256_DIGEST_SIZE];

    reset_mock_stats();
    prepare_flash();
    clear_erase_stats();
    add_payload_type(PART_UPDATE, WOLFBOOT_VERSION + 1, TEST_SIZE_SMALL,
        HDR_IMG_TYPE_WOLFBOOT | HDR_IMG_TYPE_AUTH);
    memset(bad_digest, 0xBA, sizeof(bad_digest));
    ext_flash_unlock();
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + DIGEST_TLV_OFF_IN_HDR + 4,
        bad_digest, sizeof(bad_digest));
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_UPDATING);
    ext_flash_lock();

    wolfBoot_check_self_update();

    ck_assert_int_eq(arch_reboot_called, 0);
    ck_assert_int_eq(erased_update, 0);
    ck_assert_uint_eq(*(uint32_t *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        0xFFFFFFFFu);
    cleanup_flash();
}
END_TEST

START_TEST (test_self_update_newversion_copies_and_reboots)
{
    reset_mock_stats();
    prepare_flash();
    clear_erase_stats();
    add_payload_type(PART_UPDATE, WOLFBOOT_VERSION + 1, TEST_SIZE_SMALL,
        HDR_IMG_TYPE_WOLFBOOT | HDR_IMG_TYPE_AUTH);
    update_flags_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_UPDATING);
    update_flags_lock();

    wolfBoot_check_self_update();

    ck_assert_int_eq(arch_reboot_called, 1);
    ck_assert_int_ge(erased_boot, 1);
    ck_assert_mem_eq((const void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        (const void *)(uintptr_t)(WOLFBOOT_PARTITION_UPDATE_ADDRESS + IMAGE_HEADER_SIZE),
        FLASHBUFFER_SIZE);
    cleanup_flash();
}
END_TEST

#ifdef NVM_FLASH_ECC
/* On ECC flash, the self-update writes whole erased units and stops at the
 * image's last unit. The self-header update erases a whole sector, so it
 * replaces an old header. */
START_TEST (test_self_update_ecc_whole_units)
{
    const uint8_t *boot_base =
        (const uint8_t *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS;
    uint32_t hdr_off = WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS -
        WOLFBOOT_PARTITION_BOOT_ADDRESS;
    uint8_t old_hdr[IMAGE_HEADER_SIZE];
    uint32_t off;

    /* The image ends inside a write unit */
    ck_assert_int_ne(TEST_SIZE_SMALL % WOLFBOOT_FLASH_WRITE_UNIT, 0);
    reset_mock_stats();
    prepare_flash();
    clear_erase_stats();
    add_payload_type(PART_UPDATE, WOLFBOOT_VERSION + 1, TEST_SIZE_SMALL,
        HDR_IMG_TYPE_WOLFBOOT | HDR_IMG_TYPE_AUTH);
    memset(old_hdr, 0x5A, sizeof(old_hdr));
    hal_flash_unlock();
    ck_assert_int_eq(hal_flash_write(WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS,
        old_hdr, sizeof(old_hdr)), 0);
    hal_flash_lock();
    ext_flash_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_UPDATING);
    ext_flash_lock();

    wolfBoot_check_self_update();

    ck_assert_int_eq(arch_reboot_called, 1);
    ck_assert_int_eq(ecc_violations, 0);
    ck_assert_mem_eq(boot_base,
        (const void *)(uintptr_t)(WOLFBOOT_PARTITION_UPDATE_ADDRESS + IMAGE_HEADER_SIZE),
        TEST_SIZE_SMALL);
    for (off = WB_UNIT_ROUNDUP(TEST_SIZE_SMALL); off < hdr_off;
            off += WOLFBOOT_FLASH_WRITE_UNIT) {
        ck_assert_int_eq(ecc_programmed[off / WOLFBOOT_FLASH_WRITE_UNIT], 0);
    }
    ck_assert_mem_eq(boot_base + hdr_off,
        (const void *)(uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS,
        IMAGE_HEADER_SIZE);
    for (off = hdr_off + IMAGE_HEADER_SIZE;
            off < hdr_off + WOLFBOOT_SECTOR_SIZE; off++) {
        ck_assert_int_eq(ecc_programmed[off / WOLFBOOT_FLASH_WRITE_UNIT], 0);
        ck_assert_uint_eq(boot_base[off], 0xFF);
    }
    cleanup_flash();
}
END_TEST
#endif

#if defined(WOLFBOOT_SELF_UPDATE_MONOLITHIC) && defined(WOLFBOOT_SELF_HEADER)
/* Write a self-header with only the magic, size and version fields */
static void set_self_header_version(uint32_t version)
{
    uintptr_t hdr = WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS;
    uint32_t magic = WOLFBOOT_MAGIC;
    uint32_t size_img = host_to_img_u32(TEST_SIZE_SMALL);
    uint32_t word = 4 << 16 | HDR_VERSION;
    uint32_t version_img = host_to_img_u32(version);

    ext_flash_unlock();
    ext_flash_erase(hdr, WOLFBOOT_SELF_HEADER_SIZE);
    ext_flash_write(hdr, (void *)&magic, 4);
    ext_flash_write(hdr + 4, (void *)&size_img, 4);
    ext_flash_write(hdr + 8, (void *)&word, 4);
    ext_flash_write(hdr + 12, (void *)&version_img, 4);
    ext_flash_lock();
}

static void stage_self_update(uint32_t version)
{
    add_payload_type(PART_UPDATE, version, TEST_SIZE_SMALL,
        HDR_IMG_TYPE_WOLFBOOT | HDR_IMG_TYPE_AUTH);
    ext_flash_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_UPDATING);
    ext_flash_lock();
}

/* The update has the same version as the self-header, so it is already
 * installed and should be erased, not installed again */
START_TEST (test_self_update_self_header_sameversion_erased)
{
    reset_mock_stats();
    prepare_flash();
    clear_erase_stats();
    set_self_header_version(WOLFBOOT_VERSION + 2);
    stage_self_update(WOLFBOOT_VERSION + 2);

    wolfBoot_check_self_update();

    ck_assert_int_eq(arch_reboot_called, 0);
    ck_assert_int_ge(erased_update, 1);
    ck_assert_uint_eq(*(uint32_t *)(uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS,
        0xFFFFFFFFu);
    cleanup_flash();
}
END_TEST

/* The update is older than the self-header version, so it should be erased
 * even though it is newer than WOLFBOOT_VERSION */
START_TEST (test_self_update_self_header_oldversion_erased)
{
    reset_mock_stats();
    prepare_flash();
    clear_erase_stats();
    set_self_header_version(WOLFBOOT_VERSION + 2);
    stage_self_update(WOLFBOOT_VERSION + 1);

    wolfBoot_check_self_update();

    ck_assert_int_eq(arch_reboot_called, 0);
    ck_assert_int_ge(erased_update, 1);
    ck_assert_uint_eq(*(uint32_t *)(uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS,
        0xFFFFFFFFu);
    cleanup_flash();
}
END_TEST

START_TEST (test_self_update_self_header_newversion_installs)
{
    reset_mock_stats();
    prepare_flash();
    clear_erase_stats();
    set_self_header_version(WOLFBOOT_VERSION + 2);
    stage_self_update(WOLFBOOT_VERSION + 3);

    wolfBoot_check_self_update();

    ck_assert_int_eq(arch_reboot_called, 1);
    ck_assert_uint_eq(wolfBoot_get_self_version(), WOLFBOOT_VERSION + 3);
    cleanup_flash();
}
END_TEST

/* The self-header is present but has no version field, so the update cannot
 * be checked against it. It is not installed, and stays staged. */
START_TEST (test_self_update_self_header_no_version_denied)
{
    uintptr_t hdr = WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS;
    uint32_t magic = WOLFBOOT_MAGIC;
    uint32_t size_img = host_to_img_u32(TEST_SIZE_SMALL);

    reset_mock_stats();
    prepare_flash();
    clear_erase_stats();
    ext_flash_unlock();
    ext_flash_erase(hdr, WOLFBOOT_SELF_HEADER_SIZE);
    ext_flash_write(hdr, (void *)&magic, 4);
    ext_flash_write(hdr + 4, (void *)&size_img, 4);
    ext_flash_lock();
    stage_self_update(WOLFBOOT_VERSION + 1);
    ck_assert_ptr_nonnull(wolfBoot_get_self_header());
    ck_assert_uint_eq(wolfBoot_get_self_version(), 0);

    wolfBoot_check_self_update();

    ck_assert_int_eq(arch_reboot_called, 0);
    ck_assert_int_eq(erased_update, 0);
    ck_assert_uint_eq(*(uint32_t *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        0xFFFFFFFFu);
    cleanup_flash();
}
END_TEST
#endif /* WOLFBOOT_SELF_UPDATE_MONOLITHIC && WOLFBOOT_SELF_HEADER */
#endif

#ifndef UNIT_TEST_SELF_UPDATE_ONLY
#ifdef EXT_ENCRYPTED
static int build_image_buffer(uint8_t part, uint32_t version, uint32_t size,
    uint8_t *buf, uint32_t buf_sz)
{
    uint32_t word;
    uint16_t word16;
    uint32_t total = size + IMAGE_HEADER_SIZE;
    int i;
    int ret;
    wc_Sha256 sha;
    uint8_t digest[SHA256_DIGEST_SIZE];

    if (buf_sz < total)
        return -1;

    memset(buf, 0xFF, buf_sz);

    ret = wc_InitSha256_ex(&sha, NULL, INVALID_DEVID);
    if (ret != 0)
        return ret;

    memcpy(buf, "WOLF", 4);
    memcpy(buf + 4, &size, 4);

    word = 4 << 16 | HDR_VERSION;
    memcpy(buf + 8, &word, 4);
    memcpy(buf + 12, &version, 4);

    word = 2 << 16 | HDR_IMG_TYPE;
    memcpy(buf + 16, &word, 4);
    word16 = HDR_IMG_TYPE_AUTH_NONE | HDR_IMG_TYPE_APP;
    memcpy(buf + 20, &word16, 2);

    ret = wc_Sha256Update(&sha, buf, DIGEST_TLV_OFF_IN_HDR);
    if (ret != 0)
        return ret;

    srandom(part);
    for (i = IMAGE_HEADER_SIZE; i < (int)total; i += 4) {
        uint32_t rnd = (random() << 16) | random();
        memcpy(buf + i, &rnd, 4);
    }
    for (i = IMAGE_HEADER_SIZE; i < (int)total; i += WOLFBOOT_SHA_BLOCK_SIZE) {
        int len = WOLFBOOT_SHA_BLOCK_SIZE;
        if ((int)total - i < len)
            len = (int)total - i;
        ret = wc_Sha256Update(&sha, buf + i, len);
        if (ret != 0)
            return ret;
    }

    ret = wc_Sha256Final(&sha, digest);
    if (ret != 0)
        return ret;
    wc_Sha256Free(&sha);

    word = SHA256_DIGEST_SIZE << 16 | HDR_SHA256;
    memcpy(buf + DIGEST_TLV_OFF_IN_HDR, &word, 4);
    memcpy(buf + DIGEST_TLV_OFF_IN_HDR + 4, digest, SHA256_DIGEST_SIZE);

    return 0;
}

static int add_payload_encrypted(uint8_t part, uint32_t version, uint32_t size,
    int use_fallback_iv)
{
    uint32_t total = size + IMAGE_HEADER_SIZE;
    uint8_t *buf = NULL;
    uintptr_t base = (uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    int ret;
    int prev = 0;

    if (part == PART_BOOT)
        base = (uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS;
    else if (part == PART_UPDATE)
        base = (uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    else
        return -1;

    buf = malloc(total);
    if (!buf)
        return -1;

    ret = build_image_buffer(part, version, size, buf, total);
    if (ret != 0) {
        free(buf);
        return ret;
    }

    if (use_fallback_iv)
        prev = wolfBoot_enable_fallback_iv(1);

    ext_flash_unlock();
    {
        uint32_t off = 0;
        while (off < total) {
            uint32_t chunk = total - off;
            if (chunk > WOLFBOOT_SECTOR_SIZE)
                chunk = WOLFBOOT_SECTOR_SIZE;
            if (use_fallback_iv)
                wolfBoot_enable_fallback_iv(1);
            ret = ext_flash_encrypt_write(base + off, buf + off, chunk);
            if (ret != 0)
                break;
            off += chunk;
        }
    }
    ext_flash_lock();

    if (use_fallback_iv)
        wolfBoot_enable_fallback_iv(prev);

    free(buf);
    return ret;
}
#endif

#ifdef EXT_ENCRYPTED
/* ext_flash_encrypt_write() writes whole ENCRYPT_BLOCK_SIZE blocks. A request
 * whose length is not a multiple of the block size used to drop the trailing
 * bytes, and a zero-length request used to rewrite the containing block. */
START_TEST (test_encrypt_write_keeps_trailing_partial_block)
{
    uintptr_t base = (uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    int len = (2 * ENCRYPT_BLOCK_SIZE) + 5;
    uint8_t out[(2 * ENCRYPT_BLOCK_SIZE) + 5];
    uint8_t in[(2 * ENCRYPT_BLOCK_SIZE) + 5];
    int i, ret;

    reset_mock_stats();
    prepare_flash();
    for (i = 0; i < len; i++)
        in[i] = (uint8_t)(0x30 + i);

    ext_flash_unlock();
    ret = ext_flash_encrypt_write(base, in, len);
    ext_flash_lock();
    ck_assert_int_ge(ret, 0);

    memset(out, 0, sizeof(out));
    ck_assert_int_eq(ext_flash_decrypt_read(base, out, len), len);
    ck_assert_int_eq(memcmp(out, in, len), 0);

    cleanup_flash();
}
END_TEST

/* wb_flash_write() on an external encrypted partition is this function, and
 * F-7987 makes wolfBoot_copy_sector() abort the swap on a negative return. A
 * failure programming the unaligned head block must therefore propagate,
 * rather than be overwritten by the remainder loop's own status. */
START_TEST (test_encrypt_write_reports_head_block_write_failure)
{
    uintptr_t base = (uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    uint8_t in[3 * ENCRYPT_BLOCK_SIZE];
    int i, ret;

    reset_mock_stats();
    prepare_flash();
    for (i = 0; i < (int)sizeof(in); i++)
        in[i] = (uint8_t)(0x10 + i);

    ext_flash_unlock();
    /* Start mid-block so the head path runs, and extend past it so the
     * remainder loop runs too. */
    ext_flash_write_fail = 1;
    ret = ext_flash_encrypt_write(base + 4, in, (2 * ENCRYPT_BLOCK_SIZE));
    ext_flash_lock();

    ck_assert_int_lt(ret, 0);

    cleanup_flash();
}
END_TEST

START_TEST (test_encrypt_write_zero_length_leaves_flash_untouched)
{
    uintptr_t base = (uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    uint8_t before[ENCRYPT_BLOCK_SIZE];
    uint8_t after[ENCRYPT_BLOCK_SIZE];
    uint8_t in[ENCRYPT_BLOCK_SIZE];
    int i, ret;

    reset_mock_stats();
    prepare_flash();
    for (i = 0; i < ENCRYPT_BLOCK_SIZE; i++)
        in[i] = (uint8_t)(0x70 + i);

    ext_flash_unlock();
    ck_assert_int_ge(ext_flash_encrypt_write(base, in, ENCRYPT_BLOCK_SIZE), 0);
    ck_assert_int_eq(ext_flash_read(base, before, ENCRYPT_BLOCK_SIZE),
        ENCRYPT_BLOCK_SIZE);

    ret = ext_flash_encrypt_write(base, in, 0);
    ext_flash_lock();
    ck_assert_int_eq(ret, 0);

    ck_assert_int_eq(ext_flash_read(base, after, ENCRYPT_BLOCK_SIZE),
        ENCRYPT_BLOCK_SIZE);
    ck_assert_int_eq(memcmp(before, after, ENCRYPT_BLOCK_SIZE), 0);

    cleanup_flash();
}
END_TEST
#endif /* EXT_ENCRYPTED */

START_TEST (test_empty_panic)
{
    reset_mock_stats();
    prepare_flash();
    wolfBoot_start();
    ck_assert(!wolfBoot_staged_ok);
    ck_assert(wolfBoot_panicked);
    cleanup_flash();

}
END_TEST

START_TEST (test_part_sanity_check_panics_on_sha_mismatch)
{
    struct wolfBoot_image img;

    memset(&img, 0, sizeof(img));
    img.hdr_ok = 1;
    img.sha_ok = 0;
    img.signature_ok = 1;
    wolfBoot_panicked = 0;

    PART_SANITY_CHECK(&img);
    ck_assert_int_eq(wolfBoot_panicked, 1);
    wolfBoot_panicked = 0;
}
END_TEST

START_TEST (test_part_sanity_check_panics_on_signature_mismatch)
{
    struct wolfBoot_image img;

    memset(&img, 0, sizeof(img));
    img.hdr_ok = 1;
    img.sha_ok = 1;
    img.signature_ok = 0;
    wolfBoot_panicked = 0;

    PART_SANITY_CHECK(&img);
    ck_assert_int_eq(wolfBoot_panicked, 1);
    wolfBoot_panicked = 0;
}
END_TEST

#ifdef EXT_ENCRYPTED
START_TEST (test_fallback_image_verification_rejects_corruption)
{
    int ret;
    uint8_t bad = 0x00;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    ret = add_payload_encrypted(PART_UPDATE, 2, TEST_SIZE_SMALL, 1);
    ck_assert_int_eq(ret, 0);

    ext_flash_unlock();
    ext_flash_write((uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS +
        IMAGE_HEADER_SIZE + 16, &bad, 1);
    ext_flash_lock();

    ret = wolfBoot_update(1);
    ck_assert_int_eq(ret, -1);

    cleanup_flash();
}
END_TEST

/* Positive counterpart of the corruption test above: an image written with
 * the fallback IV must read back byte-for-byte through the product's
 * decryption path with the fallback IV forced, the way the update flow does
 * when the standard-IV open fails. */
START_TEST (test_fallback_iv_image_roundtrips)
{
    uint32_t size = TEST_SIZE_SMALL;
    uint32_t total = size + IMAGE_HEADER_SIZE;
    uint8_t *plain = malloc(total);
    uint8_t *readback = malloc(total);
    struct wolfBoot_image img;
    int prev, ret;
    uint32_t i;

    reset_mock_stats();
    prepare_flash();
    ck_assert(plain != NULL && readback != NULL);

    /* build_image_buffer is deterministic (srandom(part)), so this is the
     * same plaintext add_payload_encrypted writes with the fallback IV */
    ret = build_image_buffer(PART_UPDATE, 2, size, plain, total);
    ck_assert_int_eq(ret, 0);
    ret = add_payload_encrypted(PART_UPDATE, 2, size, 1);
    ck_assert_int_eq(ret, 0);

    /* The update flow verifies and reads a fallback image with the fallback
     * IV forced for the whole operation (persistent flag, re-applied by the
     * decrypt path on every block). */
    prev = wolfBoot_force_fallback_iv(1);
    ret = wolfBoot_open_image(&img, PART_UPDATE);
    ck_assert_int_eq(ret, 0);
    ck_assert_uint_eq(img.fw_size, size);
    for (i = 0; i < total; i += WOLFBOOT_SECTOR_SIZE) {
        uint32_t chunk = total - i;
        if (chunk > WOLFBOOT_SECTOR_SIZE)
            chunk = WOLFBOOT_SECTOR_SIZE;
        ret = ext_flash_check_read(
            (uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS + i,
            readback + i, (int)chunk);
        ck_assert_int_eq(ret, (int)chunk);
    }
    wolfBoot_enable_fallback_iv(prev);

    i = 0;
    while (i < total && readback[i] == plain[i])
        i++;
    ck_assert_mem_eq(readback, plain, total);
    free(plain);
    free(readback);
    cleanup_flash();
}
END_TEST

/* These tests call wolfBoot_swap_and_final_erase(), which only the standard
 * trailer uses */
#ifndef CUSTOM_PARTITION_TRAILER
#ifdef CUSTOM_ENCRYPT_KEY
#if defined(WOLFBOOT_PARTITION_FLAGS_HOME) && !defined(NVM_FLASH_WRITEONCE)
/* A stale UPDATE record forces an erase. Exercise both an intact magic
 * and a damaged one, which can require erasing one more unit. */
START_TEST (test_custom_key_trigger_preserves_boot)
{
    uint8_t state;
    uint8_t *flag = (uint8_t *)(PART_UPDATE_SECTOR_ENDFLAGS - 6);
    uint8_t *last = (uint8_t *)(WOLFBOOT_PARTITION_BOOT_ADDRESS +
        WOLFBOOT_PARTITION_SIZE - 1);

    reset_mock_stats();
    prepare_flash();
    hal_flash_unlock();
    wolfBoot_set_partition_state(PART_BOOT, IMG_STATE_SUCCESS);
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_FINAL_FLAGS);
    hal_flash_lock();
    *last = 0x5a;
    *flag = 0x33;
    if (_i)
        *get_partition_magic(PART_UPDATE) = 0;

    hal_flash_erase_fail = 1;
    wolfBoot_update_trigger();
    ck_assert(locked);
    ck_assert_uint_eq(*get_partition_state(PART_UPDATE), IMG_STATE_FINAL_FLAGS);

    wolfBoot_update_trigger();

    ck_assert(locked);
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &state), 0);
    ck_assert_uint_eq(state, IMG_STATE_SUCCESS);
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_UPDATE, &state), 0);
    ck_assert_uint_eq(state, IMG_STATE_UPDATING);
    ck_assert_uint_eq(*last, 0x5a);
#ifdef WOLFBOOT_SPLIT_FLAGS
    ck_assert_uint_eq(*flag, 0x33);
#else
    ck_assert_uint_eq(*flag, FLASH_BYTE_ERASED);
#endif
    cleanup_flash();
}
END_TEST
#endif

/* The final swap must not stage the custom-provider key in plaintext in
 * the BOOT staging sector: the provider holds the key across the trailer
 * clear, so the backup/restore round-trip is not needed.  A read-only
 * provider (wolfBoot_set_encrypt_key always fails, like the in-tree SNVM
 * one) must not break the swap, and the staging sector must never see
 * the key or the resume magic. */
START_TEST (test_final_swap_custom_key_not_staged)
{
    int ret;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    /* Read-only provider: the swap must succeed without the round-trip */
    mock_set_encrypt_key_ret = -1;
    mock_staging_writes = 0;

    ret = wolfBoot_swap_and_final_erase(0, 0);
    ck_assert_int_eq(ret, 0);
    ck_assert_int_eq(mock_set_encrypt_key_calls, 0);

    /* The small BOOT image ends before staging, so even a temporary
     * write here is unexpected. Final cleanup erases the evidence. */
    ck_assert_int_eq(mock_staging_writes, 0);
    cleanup_flash();
}
END_TEST

#else
START_TEST (test_final_swap_key_read_failure)
{
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    mock_get_encrypt_key_ret = -7;
    ck_assert_int_eq(wolfBoot_swap_and_final_erase(0, 0), -7);
    ck_assert_int_eq(locked, 1);
    ck_assert_int_eq(ext_locked, 1);
    cleanup_flash();
}
END_TEST

START_TEST (test_final_swap_key_persist_failure)
{
    uint32_t staged[TRAILER_OFFSET_WORDS + 1] = {0};
    uintptr_t addr = WOLFBOOT_PARTITION_BOOT_ADDRESS +
        WOLFBOOT_PARTITION_SIZE - TRAILER_LEN - WOLFBOOT_SECTOR_SIZE;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    /* Resume with the key already staged. The first internal write
     * is the default backend restoring the key to the BOOT trailer. */
    staged[TRAILER_OFFSET_WORDS] = WOLFBOOT_MAGIC_TRAIL;
    hal_flash_unlock();
    ck_assert_int_eq(hal_flash_write(addr, (const uint8_t *)staged,
        sizeof(staged)), 0);
    hal_flash_lock();
    hal_flash_write_fail = 1;
    hal_flash_write_fail_ret = -5;
    ck_assert_int_eq(wolfBoot_swap_and_final_erase(1, 0), -5);
    ck_assert_int_eq(locked, 1);
    ck_assert_int_eq(ext_locked, 1);
    cleanup_flash();
}
END_TEST
#endif
#endif /* !CUSTOM_PARTITION_TRAILER */

static int buf_is_zero(const uint8_t *buf, size_t len)
{
    size_t i;

    for (i = 0; i < len; i++) {
        if (buf[i] != 0) {
            return 0;
        }
    }
    return 1;
}

/* The handoff must not leave the expanded image key in the global cipher
 * contexts: the application takes over the RAM that held wolfBoot's .bss
 * (and on MMU targets all of DDR).  Reaching the handoff at all proves
 * the encrypted update image was decrypted, i.e. the contexts were keyed
 * on the way in. */
START_TEST (test_enc_handoff_wipes_cipher_context)
{
    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_update_trigger();

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_staged_ok, 1);
    ck_assert_int_eq(encrypt_initialized, 0);
    ck_assert(buf_is_zero((const uint8_t *)&chacha, sizeof(chacha)));
    ck_assert(buf_is_zero(encrypt_iv_nonce, sizeof(encrypt_iv_nonce)));

    cleanup_flash();
}
END_TEST

#ifdef WOLFBOOT_SPLIT_FLAGS
#ifndef CUSTOM_ENCRYPT_KEY
/* A reset after the BOOT trailer clear erased FINAL_FLAGS, but before the
 * key restore, leaves only the staging magic and key in internal flash.
 * The resume must restore that key without redoing the backup to SWAP. */
START_TEST (test_pfh_enc_resume_after_boot_trailer_clear)
{
    int ret;
    int i;
    uint8_t st = 0;
    uintptr_t tmp_boot_pos = WOLFBOOT_PARTITION_SIZE - TRAILER_LEN -
        WOLFBOOT_SECTOR_SIZE;
    uint32_t tmp_buffer[TRAILER_OFFSET_WORDS + 1];
    uint8_t *key_record = (uint8_t *)tmp_buffer;
    uint8_t swap_pattern[WOLFBOOT_SECTOR_SIZE];
    uint32_t staged_word;
    uintptr_t restored = PART_BOOT_ENDFLAGS;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    /* SWAP holds the backup of the last BOOT sector */
    memset(swap_pattern, 0x5A, sizeof(swap_pattern));
    hal_flash_unlock();
    hal_flash_erase(WOLFBOOT_PARTITION_SWAP_ADDRESS, WOLFBOOT_SECTOR_SIZE);
    hal_flash_write(WOLFBOOT_PARTITION_SWAP_ADDRESS, swap_pattern,
        WOLFBOOT_SECTOR_SIZE);

    for (i = 0; i < ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE; i++)
        key_record[i] = (uint8_t)(0x40 + i);
    tmp_buffer[TRAILER_OFFSET_WORDS] = WOLFBOOT_MAGIC_TRAIL;
    hal_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS + tmp_boot_pos,
        (const uint8_t *)tmp_buffer, sizeof(tmp_buffer));
    hal_flash_lock();

    /* BOOT trailer erased: no FINAL_FLAGS left */
    if (wolfBoot_get_partition_state(PART_UPDATE, &st) == 0)
        ck_assert_uint_ne(st, IMG_STATE_FINAL_FLAGS);

    ret = wolfBoot_swap_and_final_erase(1, 0);

    ck_assert_int_eq(ret, 0);
    /* UNIT_TEST mocks the key getter. Check the actual flash backend. */
#ifdef NVM_FLASH_WRITEONCE
    restored -= nvm_select_fresh_sector(PART_BOOT) * WOLFBOOT_SECTOR_SIZE;
#endif
    ck_assert_mem_eq((const void *)restored, key_record,
        ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE);
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), 0);
    ck_assert_uint_eq(st, IMG_STATE_TESTING);
    memcpy(&staged_word, (void *)(WOLFBOOT_PARTITION_BOOT_ADDRESS +
        tmp_boot_pos + TRAILER_OFFSET_WORDS * sizeof(uint32_t)),
        sizeof(staged_word));
    ck_assert_uint_ne(staged_word, WOLFBOOT_MAGIC_TRAIL);
    ck_assert_mem_eq((void *)WOLFBOOT_PARTITION_SWAP_ADDRESS, swap_pattern,
        WOLFBOOT_SECTOR_SIZE);

    cleanup_flash();
}
END_TEST

#endif /* !CUSTOM_ENCRYPT_KEY */

/* Only a backend that stages keys can resume from staging magic alone. */
START_TEST (test_pfh_enc_ordinary_boot_skips_ext_flash)
{
    int ret;
    int erased_before;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

#ifdef CUSTOM_ENCRYPT_KEY
    /* Data in this sector can happen to match the default store's magic. */
    {
        uint32_t magic = WOLFBOOT_MAGIC_TRAIL;
        uintptr_t addr = WOLFBOOT_PARTITION_BOOT_ADDRESS +
            WOLFBOOT_PARTITION_SIZE - TRAILER_LEN - WOLFBOOT_SECTOR_SIZE +
            TRAILER_OFFSET_WORDS * sizeof(uint32_t);
        hal_flash_unlock();
        ck_assert_int_eq(hal_flash_write(addr, (const uint8_t *)&magic,
            sizeof(magic)), 0);
        hal_flash_lock();
    }
#endif
    erased_before = erased_boot + erased_update + erased_swap;
    mock_ext_flash_read_count = 0;
    ret = wolfBoot_swap_and_final_erase(1, 0);

    ck_assert_int_eq(ret, -1);
    ck_assert_int_eq(mock_ext_flash_read_count, 0);
    ck_assert_int_eq(erased_boot + erased_update + erased_swap,
        erased_before);

    cleanup_flash();
}
END_TEST
#endif
#endif

/* A failed backup copy must abort the final swap before the update
 * partition advances to FINAL_FLAGS: the SWAP copy of the staging sector
 * is the only resume record for the restore step. The staging sector
 * (partition end minus two sectors) only overlaps the image data when the
 * payload reaches it, so STAGING_OVERLAP_PAYLOAD sizes the image to end
 * inside that sector for any sector size. In this mock config SWAP is
 * external, so the backup's write goes through ext_flash_write and the
 * one-shot ext_flash_write_fail hooks it. Guarded out of the EXT_ENCRYPTED
 * variants: the resume logic is identical with or without encryption, but
 * this test stages a plain image, which the encrypted swap path does not
 * accept. */
#if !defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER) && \
    !defined(EXT_ENCRYPTED)
/* Image end lands in the middle of the staging sector regardless of sector
 * size, so the swap's staging-sector copy overlaps real image data */
#define STAGING_OVERLAP_PAYLOAD \
    (WOLFBOOT_PARTITION_SIZE - (3 * WOLFBOOT_SECTOR_SIZE) / 2 - IMAGE_HEADER_SIZE)
START_TEST (test_final_swap_aborts_on_backup_copy_failure)
{
    int ret;
    uint8_t update_state = 0;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, STAGING_OVERLAP_PAYLOAD);

#ifdef PART_SWAP_EXT
    ext_flash_write_fail = 1;
#else
    hal_flash_write_fail = 1;
#endif
    ret = wolfBoot_swap_and_final_erase(0, 0);

    ck_assert_int_lt(ret, 0);
    ck_assert_int_eq(ext_flash_write_fail, 0);
    ck_assert_int_eq(hal_flash_write_fail, 0);
    /* The update state must be unset: a failed backup must not leave the
     * update partition marked FINAL_FLAGS. */
    ck_assert_int_ne(wolfBoot_get_partition_state(PART_UPDATE, &update_state),
        0);

    cleanup_flash();
}
END_TEST

/* A failed restore copy must abort before BOOT is marked TESTING: with a
 * partially written staging sector and TESTING set, the device would roll
 * back silently on the next boot instead of resuming the restore from SWAP.
 * Resume mode with FINAL_FLAGS pre-set skips the backup block, so the
 * one-shot hal_flash_write_fail hooks the restore's swap->boot internal
 * write. Near-max payload so the staging sector overlaps the image and the
 * restore copy runs (boundary math in the backup test above). */
START_TEST (test_final_swap_aborts_on_restore_copy_failure)
{
    int ret;
    uint8_t boot_state = 0;
    uint8_t update_state = 0;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, STAGING_OVERLAP_PAYLOAD);

    /* Start confirmed, so a skipped BOOT state reset leaves SUCCESS behind */
    hal_flash_unlock();
    wolfBoot_set_partition_state(PART_BOOT, IMG_STATE_SUCCESS);
    hal_flash_lock();
    update_flags_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_FINAL_FLAGS);
    update_flags_lock();

#ifdef WOLFBOOT_SHARED_TRAILER
    /* The BOOT state reset rewrites the shared trailer before the restore */
    hal_flash_write_fail = 1 + (WOLFBOOT_SECTOR_SIZE / FLASHBUFFER_SIZE);
#else
    hal_flash_write_fail = 1;
#endif
    ret = wolfBoot_swap_and_final_erase(1, 0);

    ck_assert_int_lt(ret, 0);
    ck_assert_int_eq(hal_flash_write_fail, 0);
    /* The boot state must be reset before the restore, and TESTING must not
     * be written after a failed restore. */
    ck_assert_int_ne(wolfBoot_get_partition_state(PART_BOOT, &boot_state), 0);
    /* The backup completed, so FINAL_FLAGS is set: the next boot's resume
     * path re-enters and retries the restore from SWAP. */
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_UPDATE, &update_state),
        0);
    ck_assert_int_eq(update_state, IMG_STATE_FINAL_FLAGS);

    cleanup_flash();
}
END_TEST

#if !defined(DELTA_UPDATES) && !defined(ALLOW_DOWNGRADE)
/* The rollback check with BOOT sector 0 erased, or torn after the magic and
 * size, as a cut while a resumed final erase restores it leaves it. With
 * from_swap the BOOT version comes from the SWAP backup of that sector. */
static int rollback_check(uint32_t boot_ver, uint32_t update_ver,
    int swap_valid, int short_read, int torn_header, int from_swap)
{
    static uint8_t hdr_sector[WOLFBOOT_SECTOR_SIZE];
    struct wolfBoot_image swap;
    int ret;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, boot_ver, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, update_ver, TEST_SIZE_SMALL);
    memcpy(hdr_sector, (const void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        sizeof(hdr_sector));
    wolfBoot_open_image(&swap, PART_SWAP);
    hal_flash_unlock();
    ext_flash_unlock();
    wb_flash_erase(&swap, 0, WOLFBOOT_SECTOR_SIZE);
    if (swap_valid)
        wb_flash_write(&swap, 0, hdr_sector, WOLFBOOT_SECTOR_SIZE);
    hal_flash_erase(WOLFBOOT_PARTITION_BOOT_ADDRESS, WOLFBOOT_SECTOR_SIZE);
    if (torn_header)
        hal_flash_write(WOLFBOOT_PARTITION_BOOT_ADDRESS, hdr_sector, 8);
    ext_flash_lock();
    hal_flash_lock();
#ifdef PART_SWAP_EXT
    if (short_read) {
        /* SWAP only: UPDATE is read whole to verify it first */
        mock_ext_flash_short_len = IMAGE_HEADER_SIZE;
        mock_ext_flash_short_bytes = 4;
        mock_ext_flash_short_addr = (uintptr_t)swap.hdr;
    }
#else
    (void)short_read;
#endif
    ret = wolfBoot_swap_was_rollback(1, from_swap);
    mock_ext_flash_short_len = 0;
    mock_ext_flash_short_bytes = 0;
    mock_ext_flash_short_addr = 0;
    cleanup_flash();
    return ret;
}

START_TEST (test_swap_was_rollback_without_boot_header)
{
    /* from the backup: an update, a rollback, a rollback to version 0 */
    ck_assert_int_eq(rollback_check(2, 1, 1, 0, 0, 1), 0);
    ck_assert_int_eq(rollback_check(1, 2, 1, 0, 0, 1), 1);
    ck_assert_int_eq(rollback_check(0, 1, 1, 0, 0, 1), 1);
    ck_assert_int_eq(rollback_check(1, 2, 1, 0, 1, 1), 1);
    /* unknown: no backup, an erased BOOT header, a short read */
    ck_assert_int_eq(rollback_check(1, 2, 0, 0, 0, 1), 0);
    ck_assert_int_eq(rollback_check(1, 2, 1, 0, 0, 0), 0);
#ifdef PART_SWAP_EXT
    ck_assert_int_eq(rollback_check(1, 2, 1, 1, 0, 1), 0);
#endif
}
END_TEST

/* The direction check from intact headers, with one UPDATE byte changed in
 * the header or the payload when tamper_at is not 0 */
static int rollback_check_intact(uint32_t boot_ver, uint32_t update_ver,
    uint32_t tamper_at, int resume)
{
    int ret;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, boot_ver, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, update_ver, TEST_SIZE_SMALL);
    if (tamper_at != 0)
        *(volatile uint8_t *)(uintptr_t)(MOCK_ADDRESS_UPDATE + tamper_at) ^=
            0x5A;
    ret = wolfBoot_swap_was_rollback(resume, 0);
    cleanup_flash();
    return ret;
}

/* UPDATE may sit in external flash: only an authentic image newer than BOOT
 * makes a resume finish as a rollback and confirm BOOT */
START_TEST (test_swap_was_rollback_needs_authentic_newer_update)
{
    ck_assert_int_eq(rollback_check_intact(1, 2, 0, 1), 1);
    ck_assert_int_eq(rollback_check_intact(2, 1, 0, 1), 0);
    /* a copy of the installed image */
    ck_assert_int_eq(rollback_check_intact(2, 2, 0, 1), 0);
    /* a changed header, as for a forged version, and a changed payload */
    ck_assert_int_eq(rollback_check_intact(1, 2, 16, 1), 0);
    ck_assert_int_eq(rollback_check_intact(1, 2, IMAGE_HEADER_SIZE + 16, 1),
        0);
    /* a fallback, decided from the BOOT state, keeps equal versions */
    ck_assert_int_eq(rollback_check_intact(2, 2, 0, 0), 1);
}
END_TEST
#endif
#endif /* !DISABLE_BACKUP && !CUSTOM_PARTITION_TRAILER && !EXT_ENCRYPTED */

/* A completed DISABLE_BACKUP update must consume the update partition:
 * its trailer sector is erased (as the swap path's final erase does),
 * resetting the state to NEW, otherwise wolfBoot_start() re-enters
 * wolfBoot_update(0) on every boot - a wasted verification, and with
 * ALLOW_DOWNGRADE a full re-flash of BOOT on every power-up. The state
 * must be reset by erase, not by programming 0xFF: NOR can only clear
 * bits, so a raw write of NEW over UPDATING is a no-op. */
#if defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER)
START_TEST (test_disable_backup_update_consumes_update_state)
{
    uint8_t update_state = 0;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    wolfBoot_update_trigger();
    ck_assert_int_ge(wolfBoot_update(0), 0);
    /* the update trailer sector must have been erased: the magic is gone,
     * so the state read fails and wolfBoot_start() sees the update
     * partition as NEW (its initial state) */
    ck_assert_int_ge(erased_update, 1);
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_UPDATE, &update_state),
        -1);

    cleanup_flash();
}
END_TEST
#endif /* DISABLE_BACKUP && !CUSTOM_PARTITION_TRAILER */

#if !defined(DISABLE_BACKUP) && defined(CUSTOM_PARTITION_TRAILER)
/* Cut the power at every custom trailer write of an update. The resumed boot
 * must never run the new image confirmed without testing it: either it runs
 * in TESTING and rolls back if not confirmed, or the cut came after TESTING
 * was set and the rollback already happened. */
START_TEST (test_custom_trailer_power_cut)
{
    int cut;
    int done = 0;
    uint8_t st;

    for (cut = 1; !done; cut++) {
        reset_mock_stats();
        prepare_flash();
        add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
        add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
        wolfBoot_update_trigger();
        trailer_cut_countdown = cut;
        if (setjmp(trailer_cut_jmp) == 0) {
            wolfBoot_start();
            done = 1;
        }
        else {
            locked = ext_locked = 1;
        }
        trailer_cut_countdown = 0;
        if (!done)
            wolfBoot_start();
        ck_assert_msg(!wolfBoot_panicked, "cut %d: panic", cut);
        ck_assert_msg(wolfBoot_staged_ok, "cut %d: not staged", cut);
        ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), 0);
        if (wolfBoot_current_firmware_version() == 2) {
            ck_assert_msg(st == IMG_STATE_TESTING, "cut %d: BOOT state 0x%x",
                cut, st);
            ck_assert_msg(
                (wolfBoot_get_partition_state(PART_UPDATE, &st) != 0) ||
                (st == IMG_STATE_NEW), "cut %d: UPDATE state 0x%x", cut, st);
            /* not confirmed: falls back */
            wolfBoot_start();
            ck_assert_msg(!wolfBoot_panicked, "cut %d: panic", cut);
            ck_assert_msg(wolfBoot_current_firmware_version() == 1,
                "cut %d: no rollback", cut);
        }
        else {
            ck_assert_msg(wolfBoot_current_firmware_version() == 1,
                "cut %d: version %u", cut,
                wolfBoot_current_firmware_version());
            ck_assert_msg(st == IMG_STATE_SUCCESS, "cut %d: BOOT state 0x%x",
                cut, st);
        }
        cleanup_flash();
    }
    ck_assert_int_gt(cut, 2);
}
END_TEST

/* Install v2 and boot it once without confirming it: the next boot rolls
 * back */
static void rollback_cut_setup(void)
{
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2);
}

/* Boot after a power cut during the rollback of v2, unless the rollback
 * finished (done). v1 must run confirmed, and v2 must never come back. The
 * rollback is recorded once, with the version of v2. If record_may_be_lost is
 * set, the power cut may also have lost the record. */
static void rollback_cut_check(const char *at, int done, int record_may_be_lost)
{
    uint8_t st;
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    struct wolfBoot_failure_record rec;
#endif

    if (!done)
        wolfBoot_start();
    ck_assert_msg(!wolfBoot_panicked, "%s: panic", at);
    ck_assert_msg(wolfBoot_current_firmware_version() == 1,
        "%s: version %u", at, wolfBoot_current_firmware_version());
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), 0);
    ck_assert_msg(st == IMG_STATE_SUCCESS, "%s: BOOT state 0x%x", at, st);
    wolfBoot_start();
    ck_assert_msg(wolfBoot_current_firmware_version() == 1,
        "%s: rejected image reinstalled", at);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    if (record_may_be_lost) {
        ck_assert_msg(wolfBoot_get_failure_count() <= 1, "%s: %d records",
            at, wolfBoot_get_failure_count());
    }
    else {
        ck_assert_msg(wolfBoot_get_failure_count() == 1, "%s: %d records",
            at, wolfBoot_get_failure_count());
    }
    /* The record has the version of the image that failed, not of the
     * image restored to BOOT */
    if (wolfBoot_get_failure_count() == 1) {
        ck_assert_int_eq(wolfBoot_get_failure(0, &rec), 0);
        ck_assert_uint_eq(rec.phase, WOLFBOOT_FAILURE_PHASE_ROLLBACK);
        ck_assert_msg(rec.fw_version == 2, "%s: recorded version %u", at,
            rec.fw_version);
    }
#else
    (void)record_may_be_lost;
#endif
}

/* True when the last flash power cut hit the failure records */
static int powercut_in_failure_records(void)
{
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    return (mock_powercut_addr >= (uintptr_t)WOLFBOOT_DIAGNOSTICS_ADDRESS) &&
        (mock_powercut_addr < (uintptr_t)WOLFBOOT_DIAGNOSTICS_ADDRESS +
            WOLFBOOT_DIAGNOSTICS_SECTORS * WOLFBOOT_SECTOR_SIZE);
#else
    return 0;
#endif
}

/* Cut the power at every custom trailer write of a rollback, then at every
 * flash operation: the image that failed to confirm must never come back */
START_TEST (test_custom_trailer_rollback_power_cut)
{
    char at[48];
    int cut;
    int torn;
    int done = 0;
    int final_step_started;
    int swap_cuts = 0;
    int no_header_cuts = 0;
    uint8_t st;

    for (cut = 1; !done; cut++) {
        rollback_cut_setup();
        trailer_cut_countdown = cut;
        if (setjmp(trailer_cut_jmp) == 0) {
            wolfBoot_start();
            done = 1;
        }
        else {
            locked = ext_locked = 1;
        }
        trailer_cut_countdown = 0;
        /* The final step first sets UPDATE to FINAL_ROLLBACK, then BOOT to
         * SUCCESS. If the trailers have neither state after the power cut,
         * the final step has written nothing yet. */
        final_step_started = !done &&
            (((wolfBoot_get_partition_state(PART_UPDATE, &st) == 0) &&
              (st == IMG_STATE_FINAL_ROLLBACK)) ||
             ((wolfBoot_get_partition_state(PART_BOOT, &st) == 0) &&
              (st == IMG_STATE_SUCCESS)));
        if (!done && !final_step_started)
            swap_cuts++;
        /* When the final step has written something, the next boot only
         * completes the final step and does not write the record: there can
         * be no record. Otherwise the next boot restarts or resumes the swap
         * and writes the record. Without a power cut, the rollback writes
         * it. */
        snprintf(at, sizeof(at), "trailer write %d", cut);
        rollback_cut_check(at, done, final_step_started);
        cleanup_flash();
    }
    ck_assert_int_gt(cut, 2);
    /* Some power cuts came before the final step wrote anything */
    ck_assert_int_gt(swap_cuts, 0);

    /* The final step writes only the trailers, so a power cut at a flash
     * operation comes before the final step, while the record is written, or
     * after the record. Before the final step, the next boot restarts or
     * resumes the swap and writes the record. Only a cut while the record is
     * written can lose it. */
    done = 0;
    for (cut = 0; !done; cut++) {
        for (torn = 0; (torn < 4) && !done; torn++) {
            rollback_cut_setup();
            mock_flash_ops = 0;
            mock_powercut_torn = torn;
            mock_powercut_at = cut;
            if (setjmp(mock_powercut_jmp) == 0) {
                wolfBoot_start();
                mock_powercut_at = -1;
                done = 1;
            }
            else {
                locked = ext_locked = 1;
                /* Without the magic at its start, BOOT has no valid header:
                 * the power was cut while the first sector of BOOT was being
                 * copied */
                if (*(volatile uint32_t *)(uintptr_t)
                        WOLFBOOT_PARTITION_BOOT_ADDRESS != WOLFBOOT_MAGIC)
                    no_header_cuts++;
            }
            snprintf(at, sizeof(at), "flash op %d, torn mode %d", cut, torn);
            rollback_cut_check(at, done,
                !done && powercut_in_failure_records());
            cleanup_flash();
        }
    }
    mock_powercut_torn = 0;
    /* Some power cuts left BOOT without a valid header */
    ck_assert_int_gt(no_header_cuts, 0);
}
END_TEST
#endif

START_TEST (test_sunnyday_noupdate)
{
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
#ifdef WOLFBOOT_SPLIT_FLAGS
    mock_max_read_len = 0;
    mock_max_read_addr = 0;
#endif
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
#ifdef WOLFBOOT_SPLIT_FLAGS
    ck_assert_int_eq(mock_max_read_len, 0);
#endif
#ifndef TZEN
    ck_assert_int_eq(mock_flash_protect_called, 1);
    ck_assert_uint_eq((uintptr_t)mock_flash_protect_addr,
        (uintptr_t)WOLFBOOT_ORIGIN);
    ck_assert_int_eq(mock_flash_protect_len, BOOTLOADER_PARTITION_SIZE);
#endif
    cleanup_flash();

}
END_TEST

/* The application-side update trigger must only record the pending state.
 * It must not depend on reading or erasing the per-sector progress flags,
 * wherever they are stored: an application without a working external
 * flash driver must still be able to request an update. */
START_TEST (test_update_trigger_ignores_external_flags)
{
    uint8_t state;
    uintptr_t sector_flag_addr = PART_UPDATE_SECTOR_ENDFLAGS -
        (sizeof(uint32_t) + 2);
#ifdef WOLFBOOT_SPLIT_FLAGS
    uint8_t stale_flag = (uint8_t)~WOLFBOOT_EXT_FLAGS_ERASED;
#endif

    reset_mock_stats();
    prepare_flash();
#ifdef WOLFBOOT_SPLIT_FLAGS
    *(volatile uint8_t *)sector_flag_addr = stale_flag;
#endif
    /* Sector-flag reads are 4 bytes wide */
    mock_ext_flash_short_len = (int)sizeof(uint32_t);
    mock_ext_flash_short_bytes = 1;
    mock_ext_flash_short_addr = sector_flag_addr;
    mock_ext_flash_read_count = 0;

    wolfBoot_update_trigger();

    mock_ext_flash_short_len = 0;
    mock_ext_flash_short_bytes = 0;
    mock_ext_flash_short_addr = 0;
#ifdef WOLFBOOT_PARTITION_FLAGS_HOME
    /* The partition state is internal, so external flash is not read */
    ck_assert_int_eq(mock_ext_flash_read_count, 0);
#endif
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_UPDATE, &state), 0);
    ck_assert_uint_eq(state, IMG_STATE_UPDATING);
#ifdef WOLFBOOT_SPLIT_FLAGS
    ck_assert_uint_eq(*(volatile uint8_t *)sector_flag_addr, stale_flag);
#endif
    cleanup_flash();
}
END_TEST

#ifdef WOLFBOOT_SPLIT_FLAGS
START_TEST (test_partition_flags_home_sector_flags_in_update_trailer)
{
    uint8_t flag;
    uint8_t state;
    uintptr_t external_flag_addr = PART_UPDATE_SECTOR_ENDFLAGS -
        (sizeof(uint32_t) + 2);
    uintptr_t internal_flag_addr;
    uint8_t external_swapping = SECT_FLAG_SWAPPING;
    uint8_t expected_byte;

    reset_mock_stats();
    prepare_flash();

    wolfBoot_update_trigger();
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_UPDATE, &state), 0);
    ck_assert_uint_eq(state, IMG_STATE_UPDATING);
    ck_assert_int_eq(wolfBoot_get_update_sector_flag(0, &flag), 0);
    ck_assert_uint_eq(flag, SECT_FLAG_NEW);

#ifdef WOLFBOOT_SECTOR_FLAGS_CONVERT
    external_swapping = (uint8_t)(~external_swapping) & 0x0F;
#endif
    expected_byte = (WOLFBOOT_EXT_FLAGS_ERASED & 0xF0) |
        external_swapping;
    ext_flash_unlock();
    ext_flash_write_fail = 1;
    ck_assert_int_lt(wolfBoot_set_update_sector_flag(0, SECT_FLAG_SWAPPING), 0);
    ck_assert_int_eq(wolfBoot_get_update_sector_flag(0, &flag), 0);
    ck_assert_uint_eq(flag, SECT_FLAG_NEW);
    ck_assert_int_eq(wolfBoot_set_update_sector_flag(0, SECT_FLAG_SWAPPING), 0);
    ext_flash_lock();
    ck_assert_int_eq(wolfBoot_get_update_sector_flag(0, &flag), 0);
    ck_assert_uint_eq(flag, SECT_FLAG_SWAPPING);
    ck_assert_uint_eq(*(volatile uint8_t *)external_flag_addr, expected_byte);

    internal_flag_addr = PART_UPDATE_ENDFLAGS - (sizeof(uint32_t) + 2);
    ck_assert_uint_eq(*(volatile uint8_t *)internal_flag_addr,
        FLASH_BYTE_ERASED);
    ck_assert_uint_eq(*(volatile uint8_t *)(internal_flag_addr -
        WOLFBOOT_SECTOR_SIZE), FLASH_BYTE_ERASED);
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_UPDATE, &state), 0);
    ck_assert_uint_eq(state, IMG_STATE_UPDATING);

    cleanup_flash();
}
END_TEST
#endif

#ifdef WOLFBOOT_HOOK_BOOT
START_TEST (test_hook_mutation_triggers_final_sanity_check)
{
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);

    mock_hook_corrupt_signature = 1;
    wolfBoot_start();

    ck_assert(wolfBoot_panicked);
    ck_assert(!wolfBoot_staged_ok);
    cleanup_flash();
}
END_TEST
#endif

START_TEST (test_forward_update_samesize_notrigger) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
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
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 2);
    cleanup_flash();
}
END_TEST

/* A failing flash write must abort the swap instead of marking the sector as
 * updated: the sector flags are the only record used to resume an
 * interrupted swap. */
START_TEST (test_update_aborts_on_sector_copy_failure) {
    uint8_t flag = SECT_FLAG_NEW;
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_update_trigger();
    /* BOOT is the only internal partition here, so the first write to
     * internal flash is the copy of sector 0 from SWAP into BOOT. */
    hal_flash_write_fail = 1;
    ck_assert_int_lt(wolfBoot_update(0), 0);
    ck_assert_int_eq(hal_flash_write_fail, 0);
    wolfBoot_get_update_sector_flag(0, &flag);
    ck_assert_int_ne(flag, SECT_FLAG_UPDATED);
    cleanup_flash();
}
END_TEST

#if !defined(DISABLE_BACKUP)
static uint8_t resume_boot_snap[WOLFBOOT_PARTITION_SIZE];
static uint8_t resume_update_snap[WOLFBOOT_PARTITION_SIZE];

/* Read the image area of UPDATE as plaintext. Encrypted builds decrypt it with
 * the normal IV mapping, which is also the one the BOOT->UPDATE copy uses. */
static void update_read_plain(uint8_t* buf)
{
    int len = TEST_SIZE_SMALL + IMAGE_HEADER_SIZE;

#ifdef EXT_ENCRYPTED
    wolfBoot_enable_fallback_iv(0);
#endif
    ck_assert_int_eq(
        ext_flash_check_read(WOLFBOOT_PARTITION_UPDATE_ADDRESS, buf, len), len);
}

/* UPDATE holds this image */
static void check_update_image(const uint8_t* img)
{
    static uint8_t buf[TEST_SIZE_SMALL + IMAGE_HEADER_SIZE];

    update_read_plain(buf);
    ck_assert_int_eq(memcmp(buf, img, sizeof(buf)), 0);
}

static void resume_setup_versions(uint32_t boot_ver, uint32_t update_ver)
{
    prepare_flash();
    add_payload(PART_BOOT, boot_ver, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, update_ver, TEST_SIZE_SMALL);
    wolfBoot_update_trigger();
    memcpy(resume_boot_snap,
        (const void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        WOLFBOOT_PARTITION_SIZE);
    update_read_plain(resume_update_snap);
}

static void resume_setup(void)
{
    resume_setup_versions(1, 2);
}

static void resume_verify(void)
{
    /* Compare the image (header + payload), not the full partition: the
     * trailer sector (sector flags, partition state) is rewritten by the
     * swap and legitimately differs from the pre-swap snapshot. */
    uint32_t total_size = TEST_SIZE_SMALL + IMAGE_HEADER_SIZE;
    ck_assert_int_eq(memcmp((const void *)(uintptr_t)
        WOLFBOOT_PARTITION_BOOT_ADDRESS, resume_update_snap, total_size), 0);
    check_update_image(resume_boot_snap);
    cleanup_flash();
}

/* F-9752: an interrupted per-sector swap must resume from the sector-flag
 * fall-through entry points and end with the partitions swapped. The
 * single-shot hal_flash_write_fail faults the first internal write (the
 * swap->BOOT copy of sector 0), leaving sector 0 at SECT_FLAG_BACKUP;
 * re-running wolfBoot_update re-enters the sector loop at case
 * SECT_FLAG_BACKUP (a path no prior test reached) and exercises the
 * sector==1 fw_size re-swap. The SWAPPING entry point, where the
 * BOOT->update copy has erased the update header, is tested below. Needs an
 * external SWAP, so that the first internal write is the swap->BOOT copy.
 * Guarded out of DISABLE_BACKUP: the sector-flag swap machinery does not exist
 * in that build. */
#ifdef PART_SWAP_EXT
START_TEST (test_update_resume_from_backup_flag)
{
    uint8_t flag;
    reset_mock_stats();
    resume_setup();
    hal_flash_write_fail = 1;
    ck_assert_int_lt(wolfBoot_update(0), 0);
    wolfBoot_get_update_sector_flag(0, &flag);
    ck_assert_int_eq(flag, SECT_FLAG_BACKUP);
    ck_assert_int_ge(wolfBoot_update(0), 0);
    resume_verify();
}
END_TEST
#endif /* PART_SWAP_EXT */

#ifdef WOLFBOOT_SPLIT_FLAGS
/* Make the 4-byte external read of the sector-flag byte at trailer offset
 * 'at' short, or restore full reads when 'at' is 0. */
static void sector_flag_read_fail(uint32_t at)
{
    mock_ext_flash_short_len = (at != 0) ? (int)sizeof(uint32_t) : 0;
    mock_ext_flash_short_bytes = (at != 0) ? 1 : 0;
    mock_ext_flash_short_addr = (at != 0) ?
        (uintptr_t)(PART_UPDATE_SECTOR_ENDFLAGS - (sizeof(uint32_t) + at)) : 0;
}

/* An unreadable external sector flag must abort the update instead of being
 * taken from a stale cache: a stale NEW would redo a sector whose backup was
 * already overwritten. The flag byte of sectors 0/1 is at trailer offset 2. */
START_TEST (test_update_aborts_on_sector_flag_read_error)
{
    uint8_t flag = SECT_FLAG_NEW;
    uint32_t total_size = TEST_SIZE_SMALL + IMAGE_HEADER_SIZE;

    reset_mock_stats();
    resume_setup();
    sector_flag_read_fail(2);
    ck_assert_int_eq(wolfBoot_get_update_sector_flag(0, &flag),
        WOLFBOOT_SECTOR_FLAG_EIO);
    ck_assert_int_lt(wolfBoot_update(0), 0);
    ck_assert_int_eq(memcmp((const void *)(uintptr_t)
        WOLFBOOT_PARTITION_BOOT_ADDRESS, resume_boot_snap, total_size), 0);
    sector_flag_read_fail(0);
    ck_assert_int_ge(wolfBoot_update(0), 0);
    resume_verify();
}
END_TEST

/* The same error in the middle of the swap stops before sector 2, whose flag
 * byte is at trailer offset 3, and the swap resumes from there. */
START_TEST (test_update_resumes_after_sector_flag_read_error)
{
    uint8_t flag = SECT_FLAG_NEW;

    reset_mock_stats();
    resume_setup();
    sector_flag_read_fail(3);
    ck_assert_int_lt(wolfBoot_update(0), 0);
    sector_flag_read_fail(0);
    ck_assert_int_eq(wolfBoot_get_update_sector_flag(1, &flag), 0);
    ck_assert_int_eq(flag, SECT_FLAG_UPDATED);
    ck_assert_int_eq(wolfBoot_get_update_sector_flag(2, &flag), 0);
    ck_assert_int_eq(flag, SECT_FLAG_NEW);
    ck_assert_int_ge(wolfBoot_update(0), 0);
    resume_verify();
}
END_TEST

/* The external sector flags are erased while FINAL_FLAGS still records the
 * final phase. If that erase fails, BOOT is not committed and the next boot
 * resumes the final erase instead of keeping stale flags. */
START_TEST (test_final_flags_kept_on_sector_flags_erase_error)
{
    uint8_t state = 0;
    uint8_t trailer[TRAILER_LEN];
    uint8_t erased[TRAILER_LEN];

    reset_mock_stats();
    resume_setup();
    ext_flash_erase_fail_addr = WOLFBOOT_PARTITION_UPDATE_ADDRESS +
        WOLFBOOT_PARTITION_UPDATE_SIZE - TRAILER_LEN;
    ck_assert_int_lt(wolfBoot_update(0), 0);
    ck_assert_uint_eq(ext_flash_erase_fail_addr, 0);
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_UPDATE, &state), 0);
    ck_assert_int_eq(state, IMG_STATE_FINAL_FLAGS);
    ck_assert((wolfBoot_get_partition_state(PART_BOOT, &state) != 0) ||
        (state != IMG_STATE_TESTING));

    /* The next boot resumes the final erase */
    ck_assert_int_eq(wolfBoot_swap_and_final_erase(1, 0), 0);
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &state), 0);
    ck_assert_int_eq(state, IMG_STATE_TESTING);
    ck_assert((wolfBoot_get_partition_state(PART_UPDATE, &state) != 0) ||
        (state != IMG_STATE_FINAL_FLAGS));
    /* The external sector flags are fully erased (raw read: with
     * EXT_ENCRYPTED the check read would decrypt the erased bytes) */
    memset(erased, WOLFBOOT_EXT_FLAGS_ERASED, sizeof(erased));
    ck_assert_int_eq(ext_flash_read(WOLFBOOT_PARTITION_UPDATE_ADDRESS +
        WOLFBOOT_PARTITION_UPDATE_SIZE - TRAILER_LEN, trailer, TRAILER_LEN),
        TRAILER_LEN);
    ck_assert_int_eq(memcmp(trailer, erased, TRAILER_LEN), 0);
    resume_verify();
}
END_TEST
#endif /* WOLFBOOT_SPLIT_FLAGS */

#if !defined(DELTA_UPDATES) && !defined(WOLFBOOT_SKIP_BOOT_VERIFY)
/* State after a reset right after the erase of UPDATE sector 0 in its backup
 * step. SWAP holds the old UPDATE sector 0 and the sector flag is SWAPPING. */
static void cut_after_sector0_backup_erase(void)
{
    struct wolfBoot_image update, swap;

    ck_assert_int_eq(wolfBoot_open_image(&update, PART_UPDATE), 0);
    wolfBoot_open_image(&swap, PART_SWAP);
    hal_flash_unlock();
    ext_flash_unlock();
    /* Use the swap's own copy step, so SWAP holds what this build puts there:
     * still encrypted if SWAP is external, plaintext if it is internal */
    ck_assert_int_ge(wolfBoot_copy_sector(&update, &swap, 0), 0);
    wolfBoot_set_update_sector_flag(0, SECT_FLAG_SWAPPING);
    ext_flash_erase(WOLFBOOT_PARTITION_UPDATE_ADDRESS, WOLFBOOT_SECTOR_SIZE);
    ext_flash_lock();
    hal_flash_lock();
}

/* The resume takes the update size from the copy in SWAP */
START_TEST(test_update_resume_from_swapping_flag)
{
    reset_mock_stats();
    resume_setup();
    cut_after_sector0_backup_erase();
    ck_assert_int_ge(wolfBoot_update(0), 0);
    resume_verify();
}
END_TEST

/* The same reset in a rollback must not leave the image that failed to
 * confirm in BOOT */
START_TEST(test_rollback_resume_from_swapping_flag)
{
    uint8_t st = 0;

    reset_mock_stats();
    resume_setup();
    wolfBoot_start();
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2);
#ifdef CUSTOM_PARTITION_TRAILER
    /* written by the rollback before its first sector */
    hal_flash_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_ROLLBACK);
    hal_flash_lock();
#else
    update_flags_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_UPDATING);
    update_flags_lock();
#endif
    cut_after_sector0_backup_erase();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 1);
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), 0);
    ck_assert_uint_eq(st, IMG_STATE_SUCCESS);
    ck_assert_int_eq(
        memcmp((const void*)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
               resume_boot_snap, TEST_SIZE_SMALL + IMAGE_HEADER_SIZE),
        0);
    check_update_image(resume_update_snap);
    cleanup_flash();
}
END_TEST

/* An interrupted swap into an empty BOOT (a first install) still resumes and
 * boots the update. */
START_TEST(test_emergency_resume_from_swapping_flag)
{
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_UPDATE, 5, TEST_SIZE_SMALL);
    update_read_plain(resume_update_snap);
    cut_after_sector0_backup_erase();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 5);
    ck_assert_int_eq(
        memcmp((const void*)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
               resume_update_snap, TEST_SIZE_SMALL + IMAGE_HEADER_SIZE),
        0);
    cleanup_flash();
}
END_TEST

/* Stage the resume state with these BOOT and UPDATE versions, boot, and check
 * the resume is refused and BOOT is left unchanged. */
static void resume_with_version(uint32_t boot_ver, uint32_t update_ver)
{
    reset_mock_stats();
    resume_setup_versions(boot_ver, update_ver);
    cut_after_sector0_backup_erase();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), boot_ver);
    ck_assert_int_eq(
        memcmp((const void*)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
               resume_boot_snap, BOOT_IMAGE_AREA),
        0);
    cleanup_flash();
}

/* Resume refused: staged image is older than BOOT. */
START_TEST(test_update_resume_older_refused)
{
    resume_with_version(2, 1);
}
END_TEST

/* Resume refused: staged image is the same version as BOOT. */
START_TEST(test_update_resume_same_version_refused)
{
    resume_with_version(2, 2);
}
END_TEST

/* Overwrite one u32 of the UPDATE header copy in SWAP (0: magic, 4: size,
 * 12: version). Flip the bits that turn the field into val, so an encrypted
 * copy also decrypts to val. */
static void swap_copy_set_u32(uint32_t off, uint32_t val)
{
    struct wolfBoot_image swap;
    uint32_t              word, plain;

    memcpy(&plain, resume_update_snap + off, sizeof(plain));
    memcpy(&word,
           (const void*)(uintptr_t)(WOLFBOOT_PARTITION_SWAP_ADDRESS + off),
           sizeof(word));
    word ^= plain ^ val;
    wolfBoot_open_image(&swap, PART_SWAP);
    hal_flash_unlock();
    ext_flash_unlock();
    wb_flash_write(&swap, off, (uint8_t *)&word, sizeof(word));
    ext_flash_lock();
    hal_flash_lock();
}

/* A forged-newer version passes the resume check, but then fails verification
 * as BOOT, so wolfBoot falls back and restores the original BOOT. */
START_TEST(test_update_resume_forged_version_falls_back)
{
    reset_mock_stats();
    resume_setup_versions(2, 1);
    cut_after_sector0_backup_erase();
    swap_copy_set_u32(12, host_to_img_u32(3));
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2);
    ck_assert_int_eq(
        memcmp((const void*)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
               resume_boot_snap, TEST_SIZE_SMALL + IMAGE_HEADER_SIZE),
        0);
    cleanup_flash();
}
END_TEST

/* The resume must then refuse to swap and leave BOOT as it was. */
static void resume_with_bad_swap_field(uint32_t off, uint32_t val)
{
    reset_mock_stats();
    resume_setup();
    cut_after_sector0_backup_erase();
    swap_copy_set_u32(off, val);
    ck_assert_int_lt(wolfBoot_update(0), 0);
    ck_assert_int_eq(
        memcmp((const void*)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
               resume_boot_snap, BOOT_IMAGE_AREA),
        0);
    cleanup_flash();
}

START_TEST(test_update_resume_bad_swap_magic)
{
    resume_with_bad_swap_field(0, 0);
}
END_TEST

START_TEST(test_update_resume_swap_size_too_big)
{
    resume_with_bad_swap_field(
        4, host_to_img_u32((uint32_t)(MAX_UPDATE_SIZE + 1U)));
}
END_TEST

/* Resume refused: the first header field is not the version TLV. */
START_TEST(test_update_resume_version_tlv_not_first)
{
    resume_with_bad_swap_field(
        8, host_to_img_u32(HDR_TIMESTAMP | (8U << 16)));
}
END_TEST
#endif /* !DELTA_UPDATES && !WOLFBOOT_SKIP_BOOT_VERIFY */
#endif /* !DISABLE_BACKUP */

/* F-13643: a completed swap must leave the update partition as a faithful
 * copy of the previous boot image, so the emergency-rollback path (the
 * IMG_STATE_TESTING branch calling wolfBoot_update(1) to swap back) can
 * restore the original boot image byte-for-byte. The backup half of the
 * swap (the boot->update copy, which under EXT_ENCRYPTED runs under
 * wolfBoot_enable_fallback_iv(1)) is otherwise never read back: the
 * forward direction is implicitly checked by wolfBoot_verify_integrity,
 * but the reverse direction has no such backstop. Parameterised over
 * same-size, larger and smaller update payloads to cover the tail-sector
 * copy guard in both directions. Guarded out of DISABLE_BACKUP: that path
 * has no backup copy and no swap-back rollback. */
#if !defined(DISABLE_BACKUP)
static uint8_t roundtrip_boot_snap[WOLFBOOT_PARTITION_SIZE];

static void roundtrip_run(uint32_t update_size)
{
    uint32_t total_size = TEST_SIZE_SMALL + IMAGE_HEADER_SIZE;

    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, update_size);
    /* Snapshot the original boot image (version 1) before the swap. */
    memcpy(roundtrip_boot_snap,
        (const void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        total_size);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 2);
    /* Second start: the trailer holds IMG_STATE_TESTING, so this takes the
     * fallback branch (wolfBoot_update(1)) and swaps back. */
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
    /* The boot partition must be restored to the original byte-for-byte. */
    ck_assert_int_eq(memcmp((const void *)(uintptr_t)
        WOLFBOOT_PARTITION_BOOT_ADDRESS, roundtrip_boot_snap, total_size), 0);
    cleanup_flash();
}

START_TEST (test_update_then_rollback_samesize)
{
    reset_mock_stats();
    roundtrip_run(TEST_SIZE_SMALL);
}
END_TEST

START_TEST (test_update_then_rollback_larger)
{
    reset_mock_stats();
    roundtrip_run(TEST_SIZE_LARGE);
}
END_TEST

START_TEST (test_update_then_rollback_smaller)
{
    reset_mock_stats();
    roundtrip_run(TEST_SIZE_SMALL / 2);
}
END_TEST

#if !defined(DISABLE_BACKUP) && defined(WOLFBOOT_PERSIST_FAILURE_STATUS)
/* The rollback of an image that never confirmed is recorded once, with the
 * version of that image */
START_TEST (test_rollback_records_failure)
{
    struct wolfBoot_failure_record rec;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2);
    ck_assert_int_eq(wolfBoot_get_failure_count(), 0);
    /* v2 not confirmed: this boot rolls back */
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 1);
    ck_assert_int_eq(wolfBoot_get_failure_count(), 1);
    ck_assert_int_eq(wolfBoot_get_failure(0, &rec), 0);
    ck_assert_uint_eq(rec.phase, WOLFBOOT_FAILURE_PHASE_ROLLBACK);
    ck_assert_uint_eq(rec.cause, WOLFBOOT_FAILURE_CAUSE_NOT_CONFIRMED);
    ck_assert_uint_eq(rec.partition, PART_BOOT);
    ck_assert_uint_eq(rec.fw_version, 2);
    /* The restored image is confirmed: nothing more to record */
    wolfBoot_start();
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 1);
    ck_assert_int_eq(wolfBoot_get_failure_count(), 1);
    cleanup_flash();
}
END_TEST
#endif

#if !defined(DISABLE_BACKUP) && !defined(DELTA_UPDATES) && \
    !defined(EXT_ENCRYPTED) && !defined(CUSTOM_PARTITION_TRAILER)
/* A power cycle loses RAM state and keeps flash */
static void mock_power_cycle(void)
{
    locked = 1;
    ext_flash_reset_lock();
#ifdef NVM_FLASH_WRITEONCE
    nvm_cached_sector = 0;
#endif
    wolfBoot_panicked = 0;
    wolfBoot_staged_ok = 0;
}

/* Power-cut runs start from a v1 with no trailer, or from a confirmed v1 */
static int powercut_confirmed;

/* Size of the original v1 image: the largest update starts from a largest
 * original, so a rollback also restores image data in the staging sector */
static uint32_t powercut_boot_size(uint32_t update_size)
{
    return (update_size == MAX_UPDATE_SIZE) ? MAX_UPDATE_SIZE : TEST_SIZE_SMALL;
}

/* Each start state is built and hashed once, then copied in for every cut */
static struct {
    uint32_t update_size;
    int confirmed;
    uint8_t boot[WOLFBOOT_PARTITION_SIZE];
    uint8_t update[WOLFBOOT_PARTITION_SIZE];
} powercut_cache[8];
static int powercut_cached;

static void powercut_setup(uint32_t update_size)
{
    int i;

    reset_mock_stats();
    prepare_flash();
    for (i = 0; i < powercut_cached; i++) {
        if ((powercut_cache[i].update_size == update_size) &&
                (powercut_cache[i].confirmed == powercut_confirmed))
            break;
    }
    if (i < powercut_cached) {
        memcpy((void *)(uintptr_t)MOCK_ADDRESS_BOOT, powercut_cache[i].boot,
            WOLFBOOT_PARTITION_SIZE);
        memcpy((void *)(uintptr_t)MOCK_ADDRESS_UPDATE,
            powercut_cache[i].update, WOLFBOOT_PARTITION_SIZE);
    }
    else {
        add_payload(PART_BOOT, 1, powercut_boot_size(update_size));
        add_payload(PART_UPDATE, 2, update_size);
        if (powercut_confirmed) {
            hal_flash_unlock();
            wolfBoot_set_partition_state(PART_BOOT, IMG_STATE_SUCCESS);
            hal_flash_lock();
        }
        if (powercut_cached < (int)(sizeof(powercut_cache) /
                sizeof(powercut_cache[0]))) {
            powercut_cache[i].update_size = update_size;
            powercut_cache[i].confirmed = powercut_confirmed;
            memcpy(powercut_cache[i].boot,
                (const void *)(uintptr_t)MOCK_ADDRESS_BOOT,
                WOLFBOOT_PARTITION_SIZE);
            memcpy(powercut_cache[i].update,
                (const void *)(uintptr_t)MOCK_ADDRESS_UPDATE,
                WOLFBOOT_PARTITION_SIZE);
            powercut_cached++;
        }
    }
    mock_power_cycle();
}

static void boot_after_cut(int n, const char *step)
{
    mock_power_cycle();
    wolfBoot_start();
    ck_assert_msg(!wolfBoot_panicked && wolfBoot_staged_ok,
        "no image boots after a power cut at flash op %d (%s)", n, step);
}

/* Cut power before flash operation n of an update, then boot twice. The
 * unconfirmed update must roll back to the original image, byte for byte.
 * Returns 0 once n is past the last flash operation of the update. */
static int powercut_update_run(uint32_t update_size, int n)
{
    uint32_t total_size = powercut_boot_size(update_size) + IMAGE_HEADER_SIZE;
    int cut;

    powercut_setup(update_size);
    memcpy(roundtrip_boot_snap,
        (const void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS, total_size);
    wolfBoot_update_trigger();
    mock_flash_ops = 0;
    mock_powercut_at = n;
    cut = setjmp(mock_powercut_jmp);
    if (cut == 0) {
        wolfBoot_start();
        mock_powercut_at = -1;
    }
    else {
        boot_after_cut(n, "update");
        boot_after_cut(n, "rollback");
        ck_assert_msg(wolfBoot_current_firmware_version() == 1,
            "update of %u bytes cut at flash op %d (torn mode %d, v1 %s): "
            "version %u after rollback", update_size, n, mock_powercut_torn,
            powercut_confirmed ? "confirmed" : "unconfirmed",
            wolfBoot_current_firmware_version());
        ck_assert_int_eq(memcmp((const void *)(uintptr_t)
            WOLFBOOT_PARTITION_BOOT_ADDRESS, roundtrip_boot_snap,
            total_size), 0);
    }
    cleanup_flash();
    return cut;
}

/* Install the update, then cut power during flash operation n of
 * wolfBoot_success(). The next boot keeps the update if the confirmation
 * landed and rolls back otherwise, and the boot after that agrees. */
static int powercut_confirm_run(uint32_t update_size, int n)
{
    uint8_t st = 0;
    uint32_t ver;
    int committed;
    int cut;

    powercut_setup(update_size);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2);
    mock_flash_ops = 0;
    mock_powercut_at = n;
    cut = setjmp(mock_powercut_jmp);
    if (cut == 0) {
        wolfBoot_success();
        mock_powercut_at = -1;
        ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), 0);
        ck_assert_uint_eq(st, IMG_STATE_SUCCESS);
    }
    else {
        /* The state the next boot reads: only a committed SUCCESS keeps v2 */
        mock_power_cycle();
        hal_flash_unlock();
        committed = (wolfBoot_get_partition_state(PART_BOOT, &st) == 0) &&
            (st == IMG_STATE_SUCCESS);
        hal_flash_lock();
        boot_after_cut(n, "confirm");
        ver = wolfBoot_current_firmware_version();
        ck_assert_msg(ver == (committed ? 2U : 1U),
            "update of %u bytes, confirm cut at flash op %d: version %u with "
            "the confirmation %s", update_size, n, ver,
            committed ? "committed" : "not committed");
        boot_after_cut(n, "confirm reboot");
        ck_assert_msg(wolfBoot_current_firmware_version() == ver,
            "update of %u bytes, confirm cut at flash op %d: version %u, "
            "then %u", update_size, n, ver,
            wolfBoot_current_firmware_version());
    }
    cleanup_flash();
    return cut;
}

/* True when the last cut hit the trailer sectors of BOOT or UPDATE */
static int powercut_in_trailer(void)
{
    const uintptr_t base[2] = { WOLFBOOT_PARTITION_BOOT_ADDRESS,
        WOLFBOOT_PARTITION_UPDATE_ADDRESS };
    uintptr_t start;
    int i;

    for (i = 0; i < 2; i++) {
        start = base[i] + WOLFBOOT_PARTITION_SIZE - TRAILER_LEN;
        if ((mock_powercut_addr < start + TRAILER_LEN) &&
                (mock_powercut_addr + (uintptr_t)mock_powercut_size > start))
            return 1;
    }
    return 0;
}

/* A cut in a trailer write or erase runs in all four torn modes. Data
 * copies are redone on resume, so their torn mode turns with the cut point
 * to keep the sweeps fast. */
static int powercut_points(int (*run)(uint32_t, int), uint32_t update_size,
    int offset)
{
    int n = 0;
    int more;
    int k;

    do {
        mock_powercut_torn = (n + offset) % 4;
        more = run(update_size, n);
        if (more && powercut_in_trailer()) {
            for (k = 1; k < 4; k++) {
                mock_powercut_torn = (n + offset + k) % 4;
                ck_assert_int_ne(run(update_size, n), 0);
            }
        }
        n++;
    } while (more);
    mock_powercut_torn = 0;
    return n - 1;
}

/* Sizes spanning an even and an odd number of sectors, and the largest
 * update, which overlaps the staging sector */
static const uint32_t powercut_sizes[] = {
    TEST_SIZE_LARGE, TEST_SIZE_LARGE + WOLFBOOT_SECTOR_SIZE, MAX_UPDATE_SIZE
};

/* Every size, from an unconfirmed and a confirmed v1, with the cut operation
 * not started or only partly done */
static void powercut_all(int (*run)(uint32_t, int))
{
    unsigned int i;

    for (powercut_confirmed = 0; powercut_confirmed < 2; powercut_confirmed++) {
        for (i = 0; i < sizeof(powercut_sizes) / sizeof(powercut_sizes[0]);
                i++) {
            ck_assert_int_gt(powercut_points(run, powercut_sizes[i],
                (int)i + powercut_confirmed), 0);
        }
    }
    powercut_confirmed = 0;
}

/* The sweeps boot thousands of times: keep their wolfBoot_printf log, which
 * goes to stderr, out of the output. Failures are still reported by check. */
static int powercut_stderr = -1;

static void powercut_quiet(void)
{
    int null_fd = open("/dev/null", O_WRONLY);

    fflush(stderr);
    powercut_stderr = dup(STDERR_FILENO);
    if (null_fd >= 0) {
        dup2(null_fd, STDERR_FILENO);
        close(null_fd);
    }
}

static void powercut_loud(void)
{
    fflush(stderr);
    if (powercut_stderr >= 0) {
        dup2(powercut_stderr, STDERR_FILENO);
        close(powercut_stderr);
        powercut_stderr = -1;
    }
}

START_TEST (test_update_power_cut_rolls_back)
{
    powercut_all(powercut_update_run);
}
END_TEST

START_TEST (test_confirm_power_cut_keeps_one_image)
{
    powercut_all(powercut_confirm_run);
}
END_TEST

/* Install the update, leave it unconfirmed, then cut power before flash
 * operation n of the rollback. Every later boot must stay on the original. */
static int powercut_rollback_run(uint32_t update_size, int n)
{
    uint32_t total_size = powercut_boot_size(update_size) + IMAGE_HEADER_SIZE;
    int boot;
    int cut;

    powercut_setup(update_size);
    memcpy(roundtrip_boot_snap,
        (const void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS, total_size);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2);
    mock_power_cycle();
    mock_flash_ops = 0;
    mock_powercut_at = n;
    cut = setjmp(mock_powercut_jmp);
    if (cut == 0) {
        wolfBoot_start();
        mock_powercut_at = -1;
        ck_assert_uint_eq(wolfBoot_current_firmware_version(), 1);
    }
    else {
        for (boot = 0; boot < 3; boot++) {
            boot_after_cut(n, "rollback");
            ck_assert_msg(wolfBoot_current_firmware_version() == 1,
                "update of %u bytes, rollback cut at flash op %d (torn mode "
                "%d, v1 %s): version %u on boot %d", update_size, n,
                mock_powercut_torn,
                powercut_confirmed ? "confirmed" : "unconfirmed",
                wolfBoot_current_firmware_version(), boot + 1);
        }
        ck_assert_int_eq(memcmp((const void *)(uintptr_t)
            WOLFBOOT_PARTITION_BOOT_ADDRESS, roundtrip_boot_snap,
            total_size), 0);
    }
    cleanup_flash();
    return cut;
}

/* A rollback to a version 0 image is confirmed, like any other */
START_TEST (test_rollback_to_version_zero_stays)
{
    uint8_t st = 0;
    int boot;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 0, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_LARGE);
    hal_flash_unlock();
    wolfBoot_set_partition_state(PART_BOOT, IMG_STATE_SUCCESS);
    hal_flash_lock();
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 1);
    for (boot = 0; boot < 3; boot++) {
        boot_after_cut(0, "rollback to version 0");
        ck_assert_msg(wolfBoot_current_firmware_version() == 0,
            "version %u on boot %d", wolfBoot_current_firmware_version(),
            boot + 1);
    }
    hal_flash_unlock();
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), 0);
    hal_flash_lock();
    ck_assert_uint_eq(st, IMG_STATE_SUCCESS);
    cleanup_flash();
}
END_TEST

START_TEST (test_rollback_power_cut_keeps_original)
{
    powercut_all(powercut_rollback_run);
}
END_TEST

/* Install the update, leave it unconfirmed, then fail erase k of the rollback
 * boot. The boots after it must all run the original image, byte for byte.
 * Returns 0 once k is past the last erase of the rollback. */
static int rollback_erase_fail_run(uint32_t update_size, int k)
{
    uint32_t total_size = powercut_boot_size(update_size) + IMAGE_HEADER_SIZE;
    int boot;
    int failed;

    powercut_setup(update_size);
    memcpy(roundtrip_boot_snap,
        (const void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS, total_size);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert_uint_eq(wolfBoot_current_firmware_version(), 2);
    mock_power_cycle();
    hal_flash_erase_fail = k;
    hal_flash_erase_fail_ret = -1;
    wolfBoot_start();
    failed = (hal_flash_erase_fail == 0);
    hal_flash_erase_fail = 0;
    if (failed) {
        for (boot = 0; boot < 3; boot++) {
            boot_after_cut(k, "rollback erase failure");
            ck_assert_msg(wolfBoot_current_firmware_version() == 1,
                "update of %u bytes, rollback erase %d failed (v1 %s): "
                "version %u on boot %d", update_size, k,
                powercut_confirmed ? "confirmed" : "unconfirmed",
                wolfBoot_current_firmware_version(), boot + 1);
        }
        ck_assert_int_eq(memcmp((const void *)(uintptr_t)
            WOLFBOOT_PARTITION_BOOT_ADDRESS, roundtrip_boot_snap,
            total_size), 0);
    }
    cleanup_flash();
    return failed;
}

START_TEST (test_rollback_erase_failure_keeps_original)
{
    unsigned int i;
    int k;

    for (powercut_confirmed = 0; powercut_confirmed < 2; powercut_confirmed++) {
        for (i = 0; i < sizeof(powercut_sizes) / sizeof(powercut_sizes[0]);
                i++) {
            for (k = 1; rollback_erase_fail_run(powercut_sizes[i], k); k++)
                ;
            ck_assert_int_gt(k, 1);
        }
    }
    powercut_confirmed = 0;
}
END_TEST


#if defined(WOLFBOOT_PARTITION_FLAGS_HOME) && defined(NVM_FLASH_WRITEONCE)
/* A power cut while the update trigger rewrites the shared trailer must not
 * lose the BOOT state held in the same trailer */
START_TEST (test_flags_home_trigger_power_cut_keeps_boot_state)
{
    uint8_t st = 0;
    int torn;
    int n;

    powercut_confirmed = 1;
    for (torn = 0; torn < 4; torn++) {
        mock_powercut_torn = torn;
        for (n = 0; ; n++) {
            powercut_setup(TEST_SIZE_LARGE);
            mock_flash_ops = 0;
            mock_powercut_at = n;
            if (setjmp(mock_powercut_jmp) == 0) {
                wolfBoot_update_trigger();
                mock_powercut_at = -1;
                cleanup_flash();
                break;
            }
            mock_power_cycle();
            hal_flash_unlock();
            ck_assert_msg((wolfBoot_get_partition_state(PART_BOOT, &st) == 0) &&
                (st == IMG_STATE_SUCCESS), "trigger cut at flash op %d (torn "
                "mode %d) lost the BOOT state", n, torn);
            hal_flash_lock();
            cleanup_flash();
        }
        ck_assert_int_gt(n, 0);
    }
    powercut_confirmed = 0;
    mock_powercut_torn = 0;
}
END_TEST
#endif

#ifdef WOLFBOOT_SHARED_TRAILER
/* A torn erase of the old copy can keep its last 8 bytes, a whole BOOT
 * record, next to the new copy holding FINAL_FLAGS, which must stay in use */
START_TEST (test_flags_home_torn_erase_keeps_final_flags)
{
    static uint8_t tail[8];
    uintptr_t last = (PART_BOOT_ENDFLAGS - 1U) &
        ~((uintptr_t)WOLFBOOT_SECTOR_SIZE - 1U);
    uintptr_t old_copy;
    uint8_t st = 0;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    hal_flash_unlock();
    wolfBoot_set_partition_state(PART_BOOT, IMG_STATE_SUCCESS);
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_FINAL_FLAGS);
    old_copy = last - ((uintptr_t)nvm_select_fresh_sector(PART_UPDATE) *
        WOLFBOOT_SECTOR_SIZE);
    memcpy(tail, (const void *)(old_copy + WOLFBOOT_SECTOR_SIZE - sizeof(tail)),
        sizeof(tail));
    ck_assert_int_eq(wolfBoot_flags_home_reset_boot(), 0);
    hal_flash_write(old_copy + WOLFBOOT_SECTOR_SIZE - sizeof(tail), tail,
        sizeof(tail));
    hal_flash_lock();
    mock_power_cycle();
    hal_flash_unlock();
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_UPDATE, &st), 0);
    ck_assert_uint_eq(st, IMG_STATE_FINAL_FLAGS);
    hal_flash_lock();
    cleanup_flash();
}
END_TEST

/* A failed write or erase in either shared-trailer commit is reported as -1,
 * whatever the driver returned, and the trailer holds either FINAL_FLAGS or
 * the whole committed state */
static int shared_trailer_fail_at(int erase, int code, int commit, int k)
{
    uint8_t st = 0;
    int left;
    int ret;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    hal_flash_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_FINAL_FLAGS);
    if (erase) {
        hal_flash_erase_fail = k;
        hal_flash_erase_fail_ret = code;
    }
    else {
        hal_flash_write_fail = k;
        hal_flash_write_fail_ret = code;
    }
    ret = commit ? wolfBoot_flags_home_set_boot(IMG_STATE_TESTING) :
        wolfBoot_flags_home_reset_boot();
    left = erase ? hal_flash_erase_fail : hal_flash_write_fail;
    hal_flash_erase_fail = 0;
    hal_flash_write_fail = 0;
    if (left != 0) {
        /* fewer than k operations: the commit ran to the end */
        ck_assert_int_eq(ret, 0);
    }
    else {
        ck_assert_int_eq(ret, -1);
        if (wolfBoot_get_partition_state(PART_UPDATE, &st) == 0) {
            ck_assert_uint_eq(st, IMG_STATE_FINAL_FLAGS);
        }
        else {
            /* only the erase of the old copy failed */
            ck_assert(commit);
            ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), 0);
            ck_assert_uint_eq(st, IMG_STATE_TESTING);
        }
    }
    hal_flash_lock();
    cleanup_flash();
    return left == 0;
}

START_TEST (test_shared_trailer_flash_error_reported)
{
    static const int codes[2] = { -1, 0x00520005 }; /* positive driver status */
    int erase;
    int code;
    int commit;
    int k;

    for (erase = 0; erase < 2; erase++) {
        for (code = 0; code < 2; code++) {
            for (commit = 0; commit < 2; commit++) {
                for (k = 1; shared_trailer_fail_at(erase, codes[code], commit,
                        k); k++)
                    ;
                ck_assert_int_gt(k, 1);
            }
        }
    }
}
END_TEST
#endif
#endif
#endif /* !DISABLE_BACKUP */

START_TEST (test_forward_update_tolarger) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_LARGE);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 2);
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
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 2);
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
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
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
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 2);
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
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 20, (void *)&word16, 2);
    ext_flash_lock();
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
    cleanup_flash();
}

START_TEST (test_invalid_update_auth_type) {
    reset_mock_stats();
    prepare_flash();
    uint16_t word16 = HDR_IMG_TYPE_AUTH_ECC256 | HDR_IMG_TYPE_APP;
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);
    ext_flash_unlock();
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 20, (void *)&word16, 2);
    ext_flash_lock();
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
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
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 4, (void *)&very_large, 4);
    ext_flash_lock();

    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
    cleanup_flash();
}

START_TEST (test_update_max_size_minus_one_accepted)
{
    uint32_t boundary_ok = (uint32_t)(MAX_UPDATE_SIZE - 1U);

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, boundary_ok);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 2);
    cleanup_flash();
}
END_TEST

START_TEST (test_update_max_size_accepted)
{
    uint32_t boundary_ok = (uint32_t)MAX_UPDATE_SIZE;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, boundary_ok);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 2);
    cleanup_flash();
}
END_TEST

/* With a custom trailer the image can fill the partition: one more byte
 * would not fit in it (see test_update_toolarge). */
#ifndef CUSTOM_PARTITION_TRAILER
START_TEST (test_update_max_size_plus_one_rejected)
{
    uint32_t boundary_reject = (uint32_t)(MAX_UPDATE_SIZE + 1U);

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, boundary_reject);
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
    cleanup_flash();
}
END_TEST
#endif

START_TEST (test_zero_size_update_rejected)
{
    int ret;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, 0);
    add_payload(PART_UPDATE, 2, 0);

    ret = wolfBoot_update(1);
    ck_assert_int_eq(ret, -1);

    cleanup_flash();
}
END_TEST

START_TEST (test_invalid_sha) {
    uint8_t bad_digest[SHA256_DIGEST_SIZE];
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    memset(bad_digest, 0xBA, SHA256_DIGEST_SIZE);
    ext_flash_unlock();
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + DIGEST_TLV_OFF_IN_HDR + 4, bad_digest, SHA256_DIGEST_SIZE);
    ext_flash_lock();
    wolfBoot_update_trigger();
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
    cleanup_flash();
}

START_TEST (test_emergency_rollback) {
    uint8_t testing_flags[5] = { IMG_STATE_TESTING, 'B', 'O', 'O', 'T' };
    uint8_t st = 0;
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_SMALL);
    /* Set the testing flag in the last five bytes of the BOOT partition */
    hal_flash_unlock();
    /* PART_BOOT_ENDFLAGS, not the partition end: in EXT_ENCRYPTED builds
     * the key/nonce trailer sits between the state trailer and the end. */
    write_boot_trailer(testing_flags);
    hal_flash_lock();

    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 1);
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), 0);
    ck_assert_uint_eq(st, IMG_STATE_SUCCESS);
    cleanup_flash();
}

START_TEST (test_emergency_rollback_equal_versions) {
    uint8_t testing_flags[5] = { IMG_STATE_TESTING, 'B', 'O', 'O', 'T' };
    uint8_t st = 0;
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_SMALL);
    /* Set the testing flag in the last five bytes of the BOOT partition */
    hal_flash_unlock();
    /* PART_BOOT_ENDFLAGS, not the partition end: in EXT_ENCRYPTED builds
     * the key/nonce trailer sits between the state trailer and the end. */
    write_boot_trailer(testing_flags);
    hal_flash_lock();

    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    /* After equal-version emergency rollback, boot partition must be SUCCESS */
    ck_assert_int_eq(wolfBoot_get_partition_state(PART_BOOT, &st), 0);
    ck_assert_uint_eq(st, IMG_STATE_SUCCESS);
    cleanup_flash();
}

START_TEST (test_emergency_rollback_failure_due_to_bad_update) {
    uint8_t testing_flags[5] = { IMG_STATE_TESTING, 'B', 'O', 'O', 'T' };
    uint8_t wrong_update_magic[4] = { 'G', 'O', 'L', 'F' };
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 2, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 1, TEST_SIZE_SMALL);
    /* Set the testing flag in the last five bytes of the BOOT partition */
    hal_flash_unlock();
    /* PART_BOOT_ENDFLAGS, not the partition end: in EXT_ENCRYPTED builds
     * the key/nonce trailer sits between the state trailer and the end. */
    write_boot_trailer(testing_flags);
    hal_flash_lock();

    /* Corrupt the update */
    ext_flash_unlock();
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS, wrong_update_magic, 4);
    ext_flash_lock();

    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 2);
    cleanup_flash();
}

START_TEST (test_empty_boot_partition_update) {
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_UPDATE, 5, TEST_SIZE_SMALL);
    wolfBoot_start();
    ck_assert(!wolfBoot_panicked);
    ck_assert(wolfBoot_staged_ok);
    ck_assert(wolfBoot_current_firmware_version() == 5);
    cleanup_flash();
}

START_TEST (test_empty_boot_but_update_sha_corrupted_denied) {
    uint8_t bad_digest[SHA256_DIGEST_SIZE];
    reset_mock_stats();
    prepare_flash();
    add_payload(PART_UPDATE, 5, TEST_SIZE_SMALL);
    memset(bad_digest, 0xBA, SHA256_DIGEST_SIZE);
    ext_flash_unlock();
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + DIGEST_TLV_OFF_IN_HDR + 4, bad_digest, SHA256_DIGEST_SIZE);
    ext_flash_lock();
    wolfBoot_start();
    /* We expect to panic */
    ck_assert(wolfBoot_panicked);
    ck_assert(!wolfBoot_staged_ok);
    cleanup_flash();
}

/* The final erase is only resumed for a standard trailer */
#if !defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER)
START_TEST (test_swap_resume_noop)
{
    reset_mock_stats();
    prepare_flash();
    update_flags_unlock();
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_NEW);
    update_flags_lock();
    ck_assert_int_eq(wolfBoot_swap_and_final_erase(1, 0), -1);
    cleanup_flash();
}
END_TEST
#endif

START_TEST (test_diffbase_version_reads)
{
    uint32_t magic = WOLFBOOT_MAGIC;
    uint32_t word;
    uint32_t word_le;
    uint32_t version_le;
    uint32_t delta_base_le;
    uint16_t img_type_le;
    uint32_t version = 0x01020304;
    uint32_t delta_base = 0x33445566;
    uint16_t img_type = HDR_IMG_TYPE_AUTH | HDR_IMG_TYPE_APP;

    reset_mock_stats();
    prepare_flash();

    ext_flash_unlock();
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS,
            (const uint8_t *)&magic, sizeof(magic));
    version_le = host_to_img_u32(version);
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 4,
            (const uint8_t *)&version_le, sizeof(version_le));

    word = (4u << 16) | HDR_VERSION;
    word_le = word;
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 8,
            (const uint8_t *)&word_le, sizeof(word_le));
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 12,
            (const uint8_t *)&version_le, sizeof(version_le));

    word = (2u << 16) | HDR_IMG_TYPE;
    word_le = word;
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 16,
            (const uint8_t *)&word_le, sizeof(word_le));
    img_type_le = host_to_img_u16(img_type);
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 20,
            (const uint8_t *)&img_type_le, sizeof(img_type_le));

    /* The TLVs follow the sign tool's dense layout: the delta-base TLV
     * starts right after the image-type TLV (offset 22). A gap here would
     * be padding that only reads as 0xFF in plaintext builds; in encrypted
     * builds the gap is ciphertext and the header walker would skip past
     * the next TLV. */
    word = (4u << 16) | HDR_IMG_DELTA_BASE;
    word_le = word;
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 22,
            (const uint8_t *)&word_le, sizeof(word_le));
    delta_base_le = host_to_img_u32(delta_base);
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 26,
            (const uint8_t *)&delta_base_le, sizeof(delta_base_le));
    ext_flash_lock();

    ck_assert_uint_eq(wolfBoot_get_diffbase_version(PART_UPDATE), delta_base);
    ck_assert_uint_eq(wolfBoot_get_diffbase_version(PART_BOOT), 0);
    ck_assert_uint_eq(wolfBoot_get_image_version(PART_UPDATE), version);
    ck_assert_uint_eq(wolfBoot_get_image_type(PART_UPDATE), img_type);

    cleanup_flash();
}
END_TEST

START_TEST (test_get_total_size_preserves_uint32_range)
{
    struct wolfBoot_image boot;
    struct wolfBoot_image update;
    uint32_t total_size;

    memset(&boot, 0, sizeof(boot));
    memset(&update, 0, sizeof(update));

    boot.fw_size = (uint32_t)INT_MAX - IMAGE_HEADER_SIZE + 1u;
    update.fw_size = boot.fw_size + 7u;

    total_size = wolfBoot_get_total_size(&boot, &update);

    ck_assert_uint_eq(total_size, update.fw_size + IMAGE_HEADER_SIZE);
    ck_assert(total_size > (uint32_t)INT_MAX);
}
END_TEST

START_TEST (test_diffbase_version_reads_from_little_endian_bytes)
{
    uint32_t magic = WOLFBOOT_MAGIC;
    uint16_t img_type = HDR_IMG_TYPE_AUTH | HDR_IMG_TYPE_APP;
    uint32_t version = 0x01020304;
    uint32_t delta_base = 0x55667788;
    uint32_t tag;

    reset_mock_stats();
    prepare_flash();

    ext_flash_unlock();
    update_part_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS,
        (const uint8_t *)&magic, sizeof(magic));
    ext_flash_write_le32(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 4, TEST_SIZE_SMALL);

    tag = (4u << 16) | HDR_VERSION;
    ext_flash_write_le32(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 8, tag);
    ext_flash_write_le32(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 12, version);

    tag = (2u << 16) | HDR_IMG_TYPE;
    ext_flash_write_le32(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 16, tag);
    ext_flash_write_le16(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 20, img_type);

    tag = (4u << 16) | HDR_IMG_DELTA_BASE;
    /* Dense TLV layout, as in the sign tool: no padding gap before the
     * delta-base TLV (see test_diffbase_version_reads). */
    ext_flash_write_le32(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 22, tag);
    ext_flash_write_le32(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 26, delta_base);
    ext_flash_lock();

    ck_assert_uint_eq(wolfBoot_get_image_version(PART_UPDATE), version);
    ck_assert_uint_eq(wolfBoot_get_diffbase_version(PART_UPDATE), delta_base);

    /* The blob accessor expects a plaintext header; in EXT_ENCRYPTED
     * builds the partition itself holds ciphertext, so hand it the
     * decrypted copy. */
    {
        uint8_t hdr[IMAGE_HEADER_SIZE];
        ext_flash_unlock();
        ext_flash_check_read((uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS, hdr,
            IMAGE_HEADER_SIZE);
        ext_flash_lock();
        ck_assert_uint_eq(wolfBoot_get_blob_diffbase_version(hdr), delta_base);
    }

    cleanup_flash();
}
END_TEST

#ifdef DELTA_UPDATES
static void prepare_inverse_delta_update(struct wolfBoot_image *boot,
    struct wolfBoot_image *update, struct wolfBoot_image *swap,
    uint32_t boot_version, uint32_t update_version, uint32_t delta_base,
    uint32_t delta_inverse_offset, uint32_t delta_inverse_size)
{
    uint32_t word;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, boot_version, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, update_version, TEST_SIZE_SMALL);

    ext_flash_unlock();
    word = (4u << 16) | HDR_IMG_DELTA_INVERSE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 64,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_inverse_offset);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 68,
        (const uint8_t *)&word, sizeof(word));
    word = (4u << 16) | HDR_IMG_DELTA_INVERSE_SIZE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 72,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_inverse_size);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 76,
        (const uint8_t *)&word, sizeof(word));
    word = (4u << 16) | HDR_IMG_DELTA_BASE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 80,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_base);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 84,
        (const uint8_t *)&word, sizeof(word));
    ext_flash_lock();

    ck_assert_int_eq(wolfBoot_open_image(boot, PART_BOOT), 0);
    ck_assert_int_eq(wolfBoot_open_image(update, PART_UPDATE), 0);
    memset(swap, 0, sizeof(*swap));
    swap->part = PART_SWAP;
    swap->hdr = (void *)(uintptr_t)WOLFBOOT_PARTITION_SWAP_ADDRESS;
    mock_wb_patch_ret = 64;
}

START_TEST (test_delta_zero_size_valid_header_rejected_without_recovery_heuristic)
{
    struct wolfBoot_image boot, update, swap;
    int ret;

    reset_mock_stats();
    prepare_flash();
    add_payload(PART_BOOT, 1, 0);

    ck_assert_int_eq(wolfBoot_open_image(&boot, PART_BOOT), 0);
    memset(&update, 0, sizeof(update));
    memset(&swap, 0, sizeof(swap));

    ret = wolfBoot_delta_update(&boot, &update, &swap, 0, 0);
    ck_assert_int_eq(ret, -1);
    ck_assert_uint_eq(boot.fw_size, 0);

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_zero_size_erased_header_uses_recovery_heuristic)
{
    struct wolfBoot_image boot, update, swap;
    int ret;

    reset_mock_stats();
    prepare_flash();

    ck_assert_int_eq(wolfBoot_open_image(&boot, PART_BOOT), -1);
    memset(&update, 0, sizeof(update));
    memset(&swap, 0, sizeof(swap));

    ret = wolfBoot_delta_update(&boot, &update, &swap, 0, 0);
    ck_assert_int_eq(ret, -1);
    ck_assert_uint_eq(boot.fw_size,
        WOLFBOOT_PARTITION_SIZE - IMAGE_HEADER_SIZE);

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_base_version_mismatch_rejected)
{
    struct wolfBoot_image boot, update, swap;
    uint32_t word;
    uint32_t delta_sz = 0;
    uint32_t delta_base = 3;
    int ret;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    ext_flash_unlock();
    word = (4u << 16) | HDR_IMG_DELTA_SIZE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 64,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_sz);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 68,
        (const uint8_t *)&word, sizeof(word));
    word = (4u << 16) | HDR_IMG_DELTA_BASE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 72,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_base);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 76,
        (const uint8_t *)&word, sizeof(word));
    ext_flash_lock();

    ck_assert_int_eq(wolfBoot_open_image(&boot, PART_BOOT), 0);
    ck_assert_int_eq(wolfBoot_open_image(&update, PART_UPDATE), 0);
    memset(&swap, 0, sizeof(swap));
    swap.part = PART_SWAP;
    swap.hdr = (void *)(uintptr_t)WOLFBOOT_PARTITION_SWAP_ADDRESS;

    ret = wolfBoot_delta_update(&boot, &update, &swap, 0, 0);
    ck_assert_int_eq(ret, -1);
    ck_assert_int_eq(mock_wb_patch_init_calls, 0);

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_base_version_match_accepts)
{
    struct wolfBoot_image boot, update, swap;
    uint32_t word;
    uint32_t delta_sz = 0x00001020;
    uint32_t delta_base = 1;
    int ret;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    ext_flash_unlock();
    word = (4u << 16) | HDR_IMG_DELTA_SIZE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 64,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_sz);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 68,
        (const uint8_t *)&word, sizeof(word));
    word = (4u << 16) | HDR_IMG_DELTA_BASE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 72,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_base);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 76,
        (const uint8_t *)&word, sizeof(word));
    ext_flash_lock();

    ck_assert_int_eq(wolfBoot_open_image(&boot, PART_BOOT), 0);
    ck_assert_int_eq(wolfBoot_open_image(&update, PART_UPDATE), 0);
    memset(&swap, 0, sizeof(swap));
    swap.part = PART_SWAP;
    swap.hdr = (void *)(uintptr_t)WOLFBOOT_PARTITION_SWAP_ADDRESS;

    mock_wb_patch_ret = 64;

    ret = wolfBoot_delta_update(&boot, &update, &swap, 0, 0);
    ck_assert_int_eq(ret, 0);
    ck_assert_int_eq(mock_wb_patch_init_calls, 1);
    ck_assert_ptr_eq(mock_wb_patch_init_patch, update.hdr + IMAGE_HEADER_SIZE);
    ck_assert_uint_eq(mock_wb_patch_init_psz, delta_sz);

    cleanup_flash();
}
END_TEST

/* A failed SWAP staging erase must abort the delta update before the sector
 * flag advances and before SWAP is copied over the BOOT sector: the patch
 * base is destroyed in place, so copying an unverified SWAP would corrupt
 * the firmware with no recovery path. */
START_TEST (test_delta_swap_erase_failure_aborts_before_boot_copy)
{
    struct wolfBoot_image boot, update, swap;
    uint8_t boot_snapshot[WOLFBOOT_SECTOR_SIZE];
    uint32_t word;
    uint32_t delta_sz = 0x00001020;
    uint32_t delta_base = 1;
    int ret;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    ext_flash_unlock();
    word = (4u << 16) | HDR_IMG_DELTA_SIZE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 64,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_sz);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 68,
        (const uint8_t *)&word, sizeof(word));
    word = (4u << 16) | HDR_IMG_DELTA_BASE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 72,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_base);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 76,
        (const uint8_t *)&word, sizeof(word));
    ext_flash_lock();

    ck_assert_int_eq(wolfBoot_open_image(&boot, PART_BOOT), 0);
    ck_assert_int_eq(wolfBoot_open_image(&update, PART_UPDATE), 0);
    memset(&swap, 0, sizeof(swap));
    swap.part = PART_SWAP;
    swap.hdr = (void *)(uintptr_t)WOLFBOOT_PARTITION_SWAP_ADDRESS;

    memcpy(boot_snapshot,
        (void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        sizeof(boot_snapshot));

    mock_wb_patch_ret = 64;
    ext_flash_erase_fail = 1;

    ret = wolfBoot_delta_update(&boot, &update, &swap, 0, 0);
    ck_assert_int_lt(ret, 0);
    ck_assert_mem_eq(boot_snapshot,
        (void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        sizeof(boot_snapshot));

    cleanup_flash();
}
END_TEST

/* Reject an invalid reconstructed size before committing sector zero. */
START_TEST (test_delta_invalid_size_preserves_boot)
{
    struct wolfBoot_image boot, update, swap;
    uint8_t boot_snapshot[WOLFBOOT_SECTOR_SIZE];
    uint8_t flag = SECT_FLAG_NEW;
    uint8_t trailer_snapshot[WOLFBOOT_SECTOR_SIZE];
    uint32_t word;
    uint32_t delta_sz = 0x00001020;
    uint32_t delta_base = 1;
    int ret;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    /* Oversized, empty, and truncated before the size word ends. */
    mock_wb_patch_fw_size = (_i == 1) ? 0 : MAX_UPDATE_SIZE + 1;
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    ext_flash_unlock();
    word = (4u << 16) | HDR_IMG_DELTA_SIZE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 64,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_sz);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 68,
        (const uint8_t *)&word, sizeof(word));
    word = (4u << 16) | HDR_IMG_DELTA_BASE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 72,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_base);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 76,
        (const uint8_t *)&word, sizeof(word));
    ext_flash_lock();

    ck_assert_int_eq(wolfBoot_open_image(&boot, PART_BOOT), 0);
    ck_assert_int_eq(wolfBoot_open_image(&update, PART_UPDATE), 0);
    memset(&swap, 0, sizeof(swap));
    swap.part = PART_SWAP;
    swap.hdr = (void *)(uintptr_t)WOLFBOOT_PARTITION_SWAP_ADDRESS;

    memcpy(boot_snapshot, boot.hdr, sizeof(boot_snapshot));
    memcpy(trailer_snapshot,
        (void *)(uintptr_t)(WOLFBOOT_PARTITION_BOOT_ADDRESS +
            WOLFBOOT_PARTITION_SIZE - WOLFBOOT_SECTOR_SIZE),
        sizeof(trailer_snapshot));

    mock_wb_patch_ret = (_i == 2) ? IMAGE_HEADER_OFFSET - 1 : 64;

    ret = wolfBoot_delta_update(&boot, &update, &swap, 0, 0);
    ck_assert_int_lt(ret, 0);
    ck_assert_mem_eq(boot_snapshot, boot.hdr, sizeof(boot_snapshot));
    if (wolfBoot_get_update_sector_flag(0, &flag) == 0)
        ck_assert_uint_eq(flag, SECT_FLAG_NEW);
    ck_assert_mem_eq(trailer_snapshot,
        (void *)(uintptr_t)(WOLFBOOT_PARTITION_BOOT_ADDRESS +
            WOLFBOOT_PARTITION_SIZE - WOLFBOOT_SECTOR_SIZE),
        sizeof(trailer_snapshot));

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_resume_rejects_oversized_swap_header)
{
    struct wolfBoot_image boot, update, swap;
    uint8_t snapshot[WOLFBOOT_SECTOR_SIZE];
    uint8_t flag;

    prepare_inverse_delta_update(&boot, &update, &swap, 2, 2, 1,
        0x1020, 0x2040);
    memcpy(snapshot, boot.hdr, sizeof(snapshot));
    ext_flash_unlock();
    ck_assert_int_eq(ext_flash_write(WOLFBOOT_PARTITION_SWAP_ADDRESS, snapshot,
        sizeof(snapshot)), 0);
    ext_flash_write_le32(WOLFBOOT_PARTITION_SWAP_ADDRESS + WOLFBOOT_HDR_U32_SZ,
        MAX_UPDATE_SIZE + 1);
    ext_flash_lock();
    update_flags_unlock();
    wolfBoot_set_update_sector_flag(0, SECT_FLAG_SWAPPING);
    update_flags_lock();

    ck_assert_int_lt(wolfBoot_delta_update(&boot, &update, &swap, 1, 1), 0);
    ck_assert_mem_eq(snapshot, boot.hdr, sizeof(snapshot));
    ck_assert_int_eq(wolfBoot_get_update_sector_flag(0, &flag), 0);
    ck_assert_uint_eq(flag, SECT_FLAG_SWAPPING);
    cleanup_flash();
}
END_TEST

START_TEST (test_delta_resume_with_erased_boot_header)
{
    struct wolfBoot_image boot, update, swap;
    uint8_t *boot_hdr = (uint8_t *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS;
    uint32_t expected_sectors;
    uint32_t expected_calls;

    prepare_inverse_delta_update(&boot, &update, &swap, 2, 2, 1,
        0x1020, 0x2040);

    /* A cut during the BOOT copy leaves SWAP populated and BOOT erased. */
    ext_flash_unlock();
    ck_assert_int_eq(ext_flash_write(WOLFBOOT_PARTITION_SWAP_ADDRESS, boot_hdr,
        WOLFBOOT_SECTOR_SIZE), 0);
    ext_flash_lock();
    hal_flash_unlock();
    ck_assert_int_eq(hal_flash_erase(WOLFBOOT_PARTITION_BOOT_ADDRESS,
        WOLFBOOT_SECTOR_SIZE), 0);
    hal_flash_lock();
    update_flags_unlock();
    wolfBoot_set_update_sector_flag(0, SECT_FLAG_SWAPPING);
    update_flags_lock();

    ck_assert_int_eq(wolfBoot_open_image(&boot, PART_BOOT), -1);
    ck_assert_int_eq(wolfBoot_delta_update(&boot, &update, &swap, 1, 1), 0);
    ck_assert_uint_eq(wolfBoot_image_size(boot_hdr), TEST_SIZE_SMALL);
    expected_sectors = (TEST_SIZE_SMALL + IMAGE_HEADER_SIZE +
        WOLFBOOT_SECTOR_SIZE - 1) / WOLFBOOT_SECTOR_SIZE;
    expected_calls = expected_sectors *
        ((WOLFBOOT_SECTOR_SIZE + mock_wb_patch_ret - 1) /
         mock_wb_patch_ret);
    ck_assert_uint_eq(mock_wb_patch_calls, expected_calls);

    cleanup_flash();
}
END_TEST

/* Same contract for the staging write on the non-encrypted path: a failed
 * program of the SWAP sector must abort before the flag advances and before
 * SWAP is copied over the BOOT sector. */
START_TEST (test_delta_swap_write_failure_aborts_before_boot_copy)
{
    struct wolfBoot_image boot, update, swap;
    uint8_t boot_snapshot[WOLFBOOT_SECTOR_SIZE];
    uint32_t word;
    uint32_t delta_sz = 0x00001020;
    uint32_t delta_base = 1;
    int ret;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    ext_flash_unlock();
    word = (4u << 16) | HDR_IMG_DELTA_SIZE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 64,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_sz);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 68,
        (const uint8_t *)&word, sizeof(word));
    word = (4u << 16) | HDR_IMG_DELTA_BASE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 72,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_base);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 76,
        (const uint8_t *)&word, sizeof(word));
    ext_flash_lock();

    ck_assert_int_eq(wolfBoot_open_image(&boot, PART_BOOT), 0);
    ck_assert_int_eq(wolfBoot_open_image(&update, PART_UPDATE), 0);
    memset(&swap, 0, sizeof(swap));
    swap.part = PART_SWAP;
    swap.hdr = (void *)(uintptr_t)WOLFBOOT_PARTITION_SWAP_ADDRESS;

    memcpy(boot_snapshot,
        (void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        sizeof(boot_snapshot));

    mock_wb_patch_ret = 64;
    ext_flash_write_fail = 1;

    ret = wolfBoot_delta_update(&boot, &update, &swap, 0, 0);
    ck_assert_int_lt(ret, 0);
    ck_assert_mem_eq(boot_snapshot,
        (void *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS,
        sizeof(boot_snapshot));

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_base_hash_missing_in_boot_header_rejected)
{
    struct wolfBoot_image boot, update, swap;
    uint32_t word;
    uint32_t delta_sz = 0x00001020;
    uint32_t delta_base = 1;
    uint8_t base_hash[SHA256_DIGEST_SIZE];
    uint8_t *boot_base = (uint8_t *)(uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS;
    int ret;

    reset_mock_stats();
    prepare_flash();

    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);
    add_payload(PART_UPDATE, 2, TEST_SIZE_SMALL);

    /* Remove the digest TLV from the boot header, keeping the TLV chain
     * well-formed by retagging it to an unused custom type */
    hal_flash_unlock();
    word = SHA256_DIGEST_SIZE << 16 | 0x0031;
    hal_flash_write((uintptr_t)boot_base + DIGEST_TLV_OFF_IN_HDR,
        (void *)&word, 4);
    hal_flash_lock();

    /* The delta patch declares a base digest that cannot match */
    memset(base_hash, 0xA5, sizeof(base_hash));

    ext_flash_unlock();
    word = (4u << 16) | HDR_IMG_DELTA_SIZE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 64,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_sz);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 68,
        (const uint8_t *)&word, sizeof(word));
    word = (4u << 16) | HDR_IMG_DELTA_BASE;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 72,
        (const uint8_t *)&word, sizeof(word));
    word = host_to_img_u32(delta_base);
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 76,
        (const uint8_t *)&word, sizeof(word));
    word = (SHA256_DIGEST_SIZE << 16) | HDR_IMG_DELTA_BASE_HASH;
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 80,
        (const uint8_t *)&word, sizeof(word));
    ext_flash_write(WOLFBOOT_PARTITION_UPDATE_ADDRESS + 84,
        base_hash, sizeof(base_hash));
    ext_flash_lock();

    ck_assert_int_eq(wolfBoot_open_image(&boot, PART_BOOT), 0);
    ck_assert_int_eq(wolfBoot_open_image(&update, PART_UPDATE), 0);
    memset(&swap, 0, sizeof(swap));
    swap.part = PART_SWAP;
    swap.hdr = (void *)(uintptr_t)WOLFBOOT_PARTITION_SWAP_ADDRESS;

    ret = wolfBoot_delta_update(&boot, &update, &swap, 0, 0);
    ck_assert_int_eq(ret, -1);
    ck_assert_int_eq(mock_wb_patch_init_calls, 0);

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_inverse_values_passed_with_native_endian)
{
    struct wolfBoot_image boot, update, swap;
    uint32_t delta_inverse_offset = 0x00001020;
    uint32_t delta_inverse_size = 0x00002040;
    int ret;

    prepare_inverse_delta_update(&boot, &update, &swap, 1, 2, 1,
        delta_inverse_offset, delta_inverse_size);

    ret = wolfBoot_delta_update(&boot, &update, &swap, 1, 1);
    ck_assert_int_eq(ret, 0);
    ck_assert_int_eq(mock_wb_patch_init_calls, 1);
    ck_assert_ptr_eq(mock_wb_patch_init_patch, update.hdr + delta_inverse_offset);
    ck_assert_uint_eq(mock_wb_patch_init_psz, delta_inverse_size);

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_inverse_accepts_when_current_matches_update)
{
    struct wolfBoot_image boot, update, swap;
    uint32_t delta_inverse_offset = 0x00001020;
    uint32_t delta_inverse_size = 0x00002040;
    int ret;

    prepare_inverse_delta_update(&boot, &update, &swap, 2, 2, 1,
        delta_inverse_offset, delta_inverse_size);

    ret = wolfBoot_delta_update(&boot, &update, &swap, 1, 0);
    ck_assert_int_eq(ret, 0);
    ck_assert_int_eq(mock_wb_patch_init_calls, 1);
    ck_assert_ptr_eq(mock_wb_patch_init_patch, update.hdr + delta_inverse_offset);
    ck_assert_uint_eq(mock_wb_patch_init_psz, delta_inverse_size);

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_inverse_accepts_when_current_matches_delta_base)
{
    struct wolfBoot_image boot, update, swap;
    uint32_t delta_inverse_offset = 0x00001020;
    uint32_t delta_inverse_size = 0x00002040;
    int ret;

    prepare_inverse_delta_update(&boot, &update, &swap, 1, 2, 1,
        delta_inverse_offset, delta_inverse_size);

    ret = wolfBoot_delta_update(&boot, &update, &swap, 1, 0);
    ck_assert_int_eq(ret, 0);
    ck_assert_int_eq(mock_wb_patch_init_calls, 1);
    ck_assert_ptr_eq(mock_wb_patch_init_patch, update.hdr + delta_inverse_offset);
    ck_assert_uint_eq(mock_wb_patch_init_psz, delta_inverse_size);

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_inverse_rejects_when_delta_base_is_newer_than_current)
{
    struct wolfBoot_image boot, update, swap;
    int ret;

    prepare_inverse_delta_update(&boot, &update, &swap, 2, 2, 3,
        0x00001020, 0x00002040);

    ret = wolfBoot_delta_update(&boot, &update, &swap, 1, 0);
    ck_assert_int_eq(ret, -1);
    ck_assert_int_eq(mock_wb_patch_init_calls, 0);

    cleanup_flash();
}
END_TEST

START_TEST (test_delta_inverse_rejects_when_versions_do_not_match_any_arm)
{
    struct wolfBoot_image boot, update, swap;
    int ret;

    prepare_inverse_delta_update(&boot, &update, &swap, 2, 1, 3,
        0x00001020, 0x00002040);

    ret = wolfBoot_delta_update(&boot, &update, &swap, 1, 0);
    ck_assert_int_eq(ret, -1);
    ck_assert_int_eq(mock_wb_patch_init_calls, 0);

    cleanup_flash();
}
END_TEST
#endif
#endif


Suite *wolfboot_suite(void)
{
    /* Suite initialization */
    Suite *s = suite_create("wolfboot");

    /* Test cases */
#ifdef UNIT_TEST_SELF_UPDATE_ONLY
#ifdef RAM_CODE
    TCase *self_update_sameversion = tcase_create("Self update same version erased");
    TCase *self_update_oldversion = tcase_create("Self update older version erased");
    TCase *self_update_invalid_integrity = tcase_create("Self update invalid integrity denied");
    TCase *self_update_success = tcase_create("Self update success");
#ifdef NVM_FLASH_ECC
    TCase *self_update_ecc = tcase_create("Self update on ECC flash");
#endif
#if defined(WOLFBOOT_SELF_UPDATE_MONOLITHIC) && defined(WOLFBOOT_SELF_HEADER)
    TCase *self_header_sameversion = tcase_create("Self update self-header same version erased");
    TCase *self_header_oldversion = tcase_create("Self update self-header older version erased");
    TCase *self_header_newversion = tcase_create("Self update self-header newer version installs");
    TCase *self_header_no_version = tcase_create("Self update self-header without version denied");
#endif

    tcase_add_test(self_update_sameversion, test_self_update_sameversion_erased);
    tcase_add_test(self_update_oldversion, test_self_update_oldversion_erased);
    tcase_add_test(self_update_invalid_integrity, test_self_update_newversion_invalid_integrity_denied);
    tcase_add_test(self_update_success, test_self_update_newversion_copies_and_reboots);
#if defined(WOLFBOOT_SELF_UPDATE_MONOLITHIC) && defined(WOLFBOOT_SELF_HEADER)
    tcase_add_test(self_header_sameversion, test_self_update_self_header_sameversion_erased);
    tcase_add_test(self_header_oldversion, test_self_update_self_header_oldversion_erased);
    tcase_add_test(self_header_newversion, test_self_update_self_header_newversion_installs);
    tcase_add_test(self_header_no_version, test_self_update_self_header_no_version_denied);
#endif

    suite_add_tcase(s, self_update_sameversion);
    suite_add_tcase(s, self_update_oldversion);
    suite_add_tcase(s, self_update_invalid_integrity);
    suite_add_tcase(s, self_update_success);
#ifdef NVM_FLASH_ECC
    tcase_add_test(self_update_ecc, test_self_update_ecc_whole_units);
    suite_add_tcase(s, self_update_ecc);
#endif
#if defined(WOLFBOOT_SELF_UPDATE_MONOLITHIC) && defined(WOLFBOOT_SELF_HEADER)
    suite_add_tcase(s, self_header_sameversion);
    suite_add_tcase(s, self_header_oldversion);
    suite_add_tcase(s, self_header_newversion);
    suite_add_tcase(s, self_header_no_version);
#endif
#endif
    return s;
#else
#ifdef UNIT_TEST_FALLBACK_ONLY
    TCase *fallback_verify = tcase_create("Fallback verify");
#else
    TCase *empty_panic = tcase_create("Empty partition panic test");
    TCase *sunnyday_noupdate =
        tcase_create("Sunny day test with no update available");
#ifdef WOLFBOOT_SPLIT_FLAGS
    TCase *split_flags = tcase_create("PARTITION_FLAGS_HOME storage");
#endif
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
    TCase *invalid_update_auth_type =
        tcase_create("Invalid update auth type");
    TCase *update_toolarge = tcase_create("Update too large");
    TCase *zero_size_update = tcase_create("Zero size update");
    TCase *invalid_sha = tcase_create("Invalid SHA digest");
    TCase *emergency_rollback = tcase_create("Emergency rollback");
#if !defined(DISABLE_BACKUP) && !defined(DELTA_UPDATES) && \
    !defined(EXT_ENCRYPTED) && !defined(CUSTOM_PARTITION_TRAILER)
    TCase *power_cut = tcase_create("Power cut during update");
#endif
#if !defined(DISABLE_BACKUP) && defined(CUSTOM_PARTITION_TRAILER)
    TCase *custom_trailer_power_cut =
        tcase_create("Custom trailer rollback power cut");
#endif
    TCase *emergency_rollback_failure_due_to_bad_update = tcase_create("Emergency rollback failure due to bad update");
    TCase *empty_boot_partition_update = tcase_create("Empty boot partition update");
    TCase *empty_boot_but_update_sha_corrupted_denied = tcase_create("Empty boot partition but update SHA corrupted");
    TCase *swap_resume = tcase_create("Swap resume noop");
    TCase *diffbase_version = tcase_create("Diffbase version lookup");
    TCase *get_total_size = tcase_create("Total size range");
    TCase *boot_success = tcase_create("Boot success state");
#ifdef DELTA_UPDATES
    TCase *delta_zero_size = tcase_create("Delta zero size");
    TCase *delta_base_version = tcase_create("Delta base version check");
    TCase *delta_staging_failure = tcase_create("Delta staging failure");
    TCase *delta_size_bound = tcase_create("Delta size bound");
#endif
#ifdef RAM_CODE
    TCase *self_update_sameversion = tcase_create("Self update same version erased");
    TCase *self_update_oldversion = tcase_create("Self update older version erased");
    TCase *self_update_invalid_integrity = tcase_create("Self update invalid integrity denied");
    TCase *self_update_success = tcase_create("Self update success");
#endif
#ifdef EXT_ENCRYPTED
    TCase *fallback_verify = tcase_create("Fallback verify");
#endif
#endif
#ifdef EXT_ENCRYPTED
    TCase *encrypt_write_bounds = tcase_create("Encrypted write bounds");
#endif


#ifdef UNIT_TEST_FALLBACK_ONLY
#ifdef EXT_ENCRYPTED
    tcase_add_test(fallback_verify, test_fallback_image_verification_rejects_corruption);
    tcase_add_test(fallback_verify, test_fallback_iv_image_roundtrips);
#ifndef CUSTOM_PARTITION_TRAILER
#ifdef CUSTOM_ENCRYPT_KEY
    tcase_add_test(fallback_verify, test_final_swap_custom_key_not_staged);
#else
    tcase_add_test(fallback_verify, test_final_swap_key_read_failure);
    tcase_add_test(fallback_verify, test_final_swap_key_persist_failure);
#endif
#endif
    tcase_add_test(fallback_verify, test_enc_handoff_wipes_cipher_context);
#ifdef CUSTOM_ENCRYPT_KEY
    tcase_add_test(fallback_verify, test_boot_success_erases_encrypt_key);
#endif
    suite_add_tcase(s, fallback_verify);
    tcase_add_test(encrypt_write_bounds,
        test_encrypt_write_keeps_trailing_partial_block);
    tcase_add_test(encrypt_write_bounds,
        test_encrypt_write_zero_length_leaves_flash_untouched);
    tcase_add_test(encrypt_write_bounds,
        test_encrypt_write_reports_head_block_write_failure);
    suite_add_tcase(s, encrypt_write_bounds);
#endif
    return s;
#else
    tcase_add_test(empty_panic, test_empty_panic);
    tcase_add_test(empty_panic, test_part_sanity_check_panics_on_sha_mismatch);
    tcase_add_test(empty_panic, test_part_sanity_check_panics_on_signature_mismatch);
#ifdef WOLFBOOT_HOOK_BOOT
    tcase_add_test(empty_panic, test_hook_mutation_triggers_final_sanity_check);
#endif
    tcase_add_test(sunnyday_noupdate, test_sunnyday_noupdate);
    tcase_add_test(sunnyday_noupdate, test_update_trigger_ignores_external_flags);
#if defined(EXT_ENCRYPTED) && defined(CUSTOM_ENCRYPT_KEY) && \
    defined(WOLFBOOT_PARTITION_FLAGS_HOME) && !defined(NVM_FLASH_WRITEONCE)
    tcase_add_loop_test(sunnyday_noupdate,
        test_custom_key_trigger_preserves_boot, 0, 2);
#endif
#ifdef WOLFBOOT_SPLIT_FLAGS
    tcase_add_test(split_flags,
        test_partition_flags_home_sector_flags_in_update_trailer);
    suite_add_tcase(s, split_flags);
#endif
    tcase_add_test(forward_update_samesize, test_forward_update_samesize);
    tcase_add_test(forward_update_samesize, test_update_aborts_on_sector_copy_failure);
#if !defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER) && \
    !defined(EXT_ENCRYPTED)
    tcase_add_test(forward_update_samesize, test_final_swap_aborts_on_backup_copy_failure);
    tcase_add_test(forward_update_samesize, test_final_swap_aborts_on_restore_copy_failure);
#if !defined(DELTA_UPDATES) && !defined(ALLOW_DOWNGRADE)
    tcase_add_test(forward_update_samesize,
        test_swap_was_rollback_without_boot_header);
    tcase_add_test(forward_update_samesize,
        test_swap_was_rollback_needs_authentic_newer_update);
#endif
#endif
#if defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER)
    tcase_add_test(forward_update_samesize,
        test_disable_backup_update_consumes_update_state);
#endif
#if !defined(DISABLE_BACKUP) && defined(CUSTOM_PARTITION_TRAILER)
    tcase_add_test(forward_update_samesize, test_custom_trailer_power_cut);
    /* The rollback sweep boots thousands of times, longer than the 4 second
     * default timeout of check */
    tcase_add_test(custom_trailer_power_cut,
        test_custom_trailer_rollback_power_cut);
    tcase_set_timeout(custom_trailer_power_cut, 600);
#endif
#if defined(PART_SWAP_EXT) && !defined(DISABLE_BACKUP)
    tcase_add_test(forward_update_samesize, test_update_resume_from_backup_flag);
#endif
#if defined(WOLFBOOT_SPLIT_FLAGS) && !defined(DISABLE_BACKUP)
    tcase_add_test(forward_update_samesize,
        test_update_aborts_on_sector_flag_read_error);
    tcase_add_test(forward_update_samesize,
        test_update_resumes_after_sector_flag_read_error);
    tcase_add_test(forward_update_samesize,
        test_final_flags_kept_on_sector_flags_erase_error);
#endif
#if !defined(DISABLE_BACKUP) && !defined(DELTA_UPDATES) && \
    !defined(WOLFBOOT_SKIP_BOOT_VERIFY)
    tcase_add_test(forward_update_samesize,
                   test_update_resume_from_swapping_flag);
    tcase_add_test(forward_update_samesize, test_update_resume_bad_swap_magic);
    tcase_add_test(forward_update_samesize,
                   test_update_resume_swap_size_too_big);
    tcase_add_test(forward_update_samesize,
                   test_update_resume_version_tlv_not_first);
    tcase_add_test(forward_update_sameversion_denied,
                   test_update_resume_same_version_refused);
    tcase_add_test(update_oldversion_denied, test_update_resume_older_refused);
    tcase_add_test(update_oldversion_denied,
                   test_update_resume_forged_version_falls_back);
    tcase_add_test(emergency_rollback, test_rollback_resume_from_swapping_flag);
    tcase_add_test(empty_boot_partition_update,
                   test_emergency_resume_from_swapping_flag);
#endif
    tcase_add_test(forward_update_tolarger, test_forward_update_tolarger);
    tcase_add_test(forward_update_tosmaller, test_forward_update_tosmaller);
    tcase_add_test(forward_update_sameversion_denied, test_forward_update_sameversion_denied);
    tcase_add_test(update_oldversion_denied, test_update_oldversion_denied);
    tcase_add_test(invalid_update_type, test_invalid_update_type);
    tcase_add_test(invalid_update_auth_type, test_invalid_update_auth_type);
    tcase_add_test(update_toolarge, test_update_toolarge);
    tcase_add_test(update_toolarge, test_update_max_size_minus_one_accepted);
    tcase_add_test(update_toolarge, test_update_max_size_accepted);
#ifndef CUSTOM_PARTITION_TRAILER
    tcase_add_test(update_toolarge, test_update_max_size_plus_one_rejected);
#endif
    tcase_add_test(zero_size_update, test_zero_size_update_rejected);
    tcase_add_test(invalid_sha, test_invalid_sha);
    tcase_add_test(emergency_rollback, test_emergency_rollback);
    tcase_add_test(emergency_rollback, test_emergency_rollback_equal_versions);
#if !defined(DISABLE_BACKUP)
    tcase_add_test(emergency_rollback, test_update_then_rollback_samesize);
    tcase_add_test(emergency_rollback, test_update_then_rollback_larger);
    tcase_add_test(emergency_rollback, test_update_then_rollback_smaller);
#endif
#if !defined(DISABLE_BACKUP) && defined(WOLFBOOT_PERSIST_FAILURE_STATUS)
    tcase_add_test(emergency_rollback, test_rollback_records_failure);
#endif
#if !defined(DISABLE_BACKUP) && !defined(DELTA_UPDATES) && \
    !defined(EXT_ENCRYPTED) && !defined(CUSTOM_PARTITION_TRAILER)
    tcase_add_test(power_cut, test_update_power_cut_rolls_back);
    tcase_add_test(power_cut, test_confirm_power_cut_keeps_one_image);
    tcase_add_test(power_cut, test_rollback_power_cut_keeps_original);
    tcase_add_test(power_cut, test_rollback_to_version_zero_stays);
    tcase_add_test(power_cut, test_rollback_erase_failure_keeps_original);
#if defined(WOLFBOOT_PARTITION_FLAGS_HOME) && defined(NVM_FLASH_WRITEONCE)
    tcase_add_test(power_cut, test_flags_home_trigger_power_cut_keeps_boot_state);
#endif
#ifdef WOLFBOOT_SHARED_TRAILER
    tcase_add_test(power_cut, test_flags_home_torn_erase_keeps_final_flags);
    tcase_add_test(power_cut, test_shared_trailer_flash_error_reported);
#endif
    tcase_add_checked_fixture(power_cut, powercut_quiet, powercut_loud);
    tcase_set_timeout(power_cut, 600);
#endif
    tcase_add_test(emergency_rollback_failure_due_to_bad_update, test_emergency_rollback_failure_due_to_bad_update);
    tcase_add_test(empty_boot_partition_update, test_empty_boot_partition_update);
    tcase_add_test(empty_boot_but_update_sha_corrupted_denied, test_empty_boot_but_update_sha_corrupted_denied);
#if !defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER)
    tcase_add_test(swap_resume, test_swap_resume_noop);
#endif
    tcase_add_test(diffbase_version, test_diffbase_version_reads);
    tcase_add_test(diffbase_version, test_diffbase_version_reads_from_little_endian_bytes);
    tcase_add_test(get_total_size, test_get_total_size_preserves_uint32_range);
    tcase_add_test(boot_success, test_boot_success_sets_state);
#ifdef DELTA_UPDATES
    tcase_add_test(delta_zero_size, test_delta_zero_size_valid_header_rejected_without_recovery_heuristic);
    tcase_add_test(delta_zero_size, test_delta_zero_size_erased_header_uses_recovery_heuristic);
    tcase_add_test(delta_base_version, test_delta_base_version_mismatch_rejected);
    tcase_add_test(delta_base_version, test_delta_base_version_match_accepts);
    tcase_add_test(delta_base_version, test_delta_base_hash_missing_in_boot_header_rejected);
    tcase_add_test(delta_base_version, test_delta_inverse_values_passed_with_native_endian);
    tcase_add_test(delta_base_version, test_delta_inverse_accepts_when_current_matches_update);
    tcase_add_test(delta_base_version, test_delta_inverse_accepts_when_current_matches_delta_base);
    tcase_add_test(delta_base_version, test_delta_inverse_rejects_when_delta_base_is_newer_than_current);
    tcase_add_test(delta_base_version, test_delta_inverse_rejects_when_versions_do_not_match_any_arm);
    tcase_add_test(delta_staging_failure, test_delta_swap_erase_failure_aborts_before_boot_copy);
    tcase_add_test(delta_staging_failure, test_delta_swap_write_failure_aborts_before_boot_copy);
    tcase_add_loop_test(delta_size_bound, test_delta_invalid_size_preserves_boot, 0, 3);
    tcase_add_test(delta_size_bound, test_delta_resume_rejects_oversized_swap_header);
    tcase_add_test(delta_size_bound, test_delta_resume_with_erased_boot_header);
#endif
#ifdef RAM_CODE
    tcase_add_test(self_update_sameversion, test_self_update_sameversion_erased);
    tcase_add_test(self_update_oldversion, test_self_update_oldversion_erased);
    tcase_add_test(self_update_invalid_integrity, test_self_update_newversion_invalid_integrity_denied);
    tcase_add_test(self_update_success, test_self_update_newversion_copies_and_reboots);
#endif
#ifdef EXT_ENCRYPTED
    tcase_add_test(fallback_verify, test_fallback_image_verification_rejects_corruption);
    tcase_add_test(fallback_verify, test_fallback_iv_image_roundtrips);
#ifndef CUSTOM_PARTITION_TRAILER
#ifdef CUSTOM_ENCRYPT_KEY
    tcase_add_test(fallback_verify, test_final_swap_custom_key_not_staged);
#else
    tcase_add_test(fallback_verify, test_final_swap_key_read_failure);
    tcase_add_test(fallback_verify, test_final_swap_key_persist_failure);
#endif
#endif
    tcase_add_test(fallback_verify, test_enc_handoff_wipes_cipher_context);
#ifdef CUSTOM_ENCRYPT_KEY
    tcase_add_test(fallback_verify, test_boot_success_erases_encrypt_key);
#endif
#ifdef WOLFBOOT_SPLIT_FLAGS
#ifndef CUSTOM_ENCRYPT_KEY
    tcase_add_test(fallback_verify, test_pfh_enc_resume_after_boot_trailer_clear);
#endif
    tcase_add_test(fallback_verify, test_pfh_enc_ordinary_boot_skips_ext_flash);
#endif
    tcase_add_test(encrypt_write_bounds,
        test_encrypt_write_keeps_trailing_partial_block);
    tcase_add_test(encrypt_write_bounds,
        test_encrypt_write_zero_length_leaves_flash_untouched);
    tcase_add_test(encrypt_write_bounds,
        test_encrypt_write_reports_head_block_write_failure);
    suite_add_tcase(s, encrypt_write_bounds);
#endif

    suite_add_tcase(s, empty_panic);
    suite_add_tcase(s, sunnyday_noupdate);
    suite_add_tcase(s, forward_update_samesize);
    suite_add_tcase(s, forward_update_tolarger);
    suite_add_tcase(s, forward_update_tosmaller);
    suite_add_tcase(s, forward_update_sameversion_denied);
    suite_add_tcase(s, update_oldversion_denied);
    suite_add_tcase(s, invalid_update_type);
    suite_add_tcase(s, invalid_update_auth_type);
    suite_add_tcase(s, update_toolarge);
    suite_add_tcase(s, zero_size_update);
    suite_add_tcase(s, invalid_sha);
    suite_add_tcase(s, emergency_rollback);
#if !defined(DISABLE_BACKUP) && !defined(DELTA_UPDATES) && \
    !defined(EXT_ENCRYPTED) && !defined(CUSTOM_PARTITION_TRAILER)
    suite_add_tcase(s, power_cut);
#endif
#if !defined(DISABLE_BACKUP) && defined(CUSTOM_PARTITION_TRAILER)
    suite_add_tcase(s, custom_trailer_power_cut);
#endif
    suite_add_tcase(s, emergency_rollback_failure_due_to_bad_update);
    suite_add_tcase(s, empty_boot_partition_update);
    suite_add_tcase(s, empty_boot_but_update_sha_corrupted_denied);
    suite_add_tcase(s, swap_resume);
    suite_add_tcase(s, diffbase_version);
    suite_add_tcase(s, get_total_size);
    suite_add_tcase(s, boot_success);
#ifdef DELTA_UPDATES
    suite_add_tcase(s, delta_zero_size);
    suite_add_tcase(s, delta_base_version);
    suite_add_tcase(s, delta_staging_failure);
    suite_add_tcase(s, delta_size_bound);
#endif
#ifdef RAM_CODE
    suite_add_tcase(s, self_update_sameversion);
    suite_add_tcase(s, self_update_oldversion);
    suite_add_tcase(s, self_update_invalid_integrity);
    suite_add_tcase(s, self_update_success);
#endif
#ifdef EXT_ENCRYPTED
    suite_add_tcase(s, fallback_verify);
#endif
#endif



    return s;
#endif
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
    srunner_run_all(sr, CK_ENV);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
