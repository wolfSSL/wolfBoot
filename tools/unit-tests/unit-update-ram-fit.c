/* unit-update-ram-fit.c
 *
 * loader-level tests for the FIT device-tree fallback and the deferred
 * initrd fixup in update_ram.c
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
#ifndef IMAGE_HEADER_SIZE
    #define IMAGE_HEADER_SIZE 256
#endif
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
/* FDT/FIT stubs, declared before update_ram.c is pulled in. fdt_open()
 * accepts anything, so wolfBoot_start() always takes the FIT branch. */
static const char *mock_kernel = "kernel-1";
static const char *mock_flat_dt;        /* NULL = kernel-only FIT */
static const char *mock_ramdisk = "ramdisk-1";
static int mock_fit_selections;
static int mock_get_dts_calls;
static int mock_ramdisk_calls;
static int mock_ramdisk_ret;
#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
enum linux_case {
    VALID_UPDATE, MISSING_UPDATE_RD, MISSING_BOTH_RD, FAILED_RD_LOAD,
    FAILED_BOTH_LOADS,
    MISSING_UPDATE_NODE, KERNEL_AS_RD, WRONG_RD_TYPE, NO_RD_TYPE, LINUX_CASES
};

static enum linux_case update_case;
#endif
static int mock_ramdisk_saw_get_dts;
static void *mock_ramdisk_dts;
/* The device tree the boot firmware hands us, as a bootgen raw partition
 * would. Big enough for the staging copy update_ram.c makes. */
#include "fdt.h"
static uint8_t firmware_dtb[WOLFBOOT_DTS_MAX_SIZE];
#ifdef WOLFBOOT_VERSAL2_EL3
__attribute__((section(".mock_dtb")))
#endif
static uint8_t dts_stage[WOLFBOOT_DTS_MAX_SIZE];
#ifndef WOLFBOOT_LOAD_DTS_ADDRESS
#define WOLFBOOT_LOAD_DTS_ADDRESS ((uintptr_t)dts_stage)
#endif
/* What the HAL hands back, and a blob fdt_open() refuses, so the "present
 * but unusable" branch can be reached without failing the size check too. */
static void *mock_hal_dts;
static const void *mock_fdt_open_fail_blob;
static int mock_dtb_authenticated;
/* HDR_DEVICE_TREE_DIGEST values add_payload() places before and after the
 * image digest TLV; NULL = none. Only the first is covered by the digest. */
static const uint8_t *mock_signed_dts_digest;
static const uint8_t *mock_unsigned_dts_digest;

void* hal_get_dts_address(void)
{
    mock_get_dts_calls++;
    return mock_hal_dts;
}

int hal_dts_fixup(void *dts_addr, uint32_t capacity)
{
    (void)dts_addr;
    (void)capacity;
    return 0;
}

int fdt_open(fdt_ctx* ctx, void* blob, uint32_t capacity)
{
    if (mock_fdt_open_fail_blob != NULL && blob == mock_fdt_open_fail_blob) {
        return -1;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->blob = blob;
    ctx->capacity = capacity;
    ctx->totalsize = 64;
    return 0;
}

uint32_t fdt_size(const fdt_ctx* ctx)
{
    return (ctx != NULL) ? ctx->totalsize : 0;
}

int fdt_peek_size(const void* hdr, uint32_t hdr_len, uint32_t* totalsize)
{
    (void)hdr;
    (void)hdr_len;
    if (totalsize != NULL)
        *totalsize = 64;
    return 0;
}

void fdt_set_dtb_authenticated(int authenticated)
{
    mock_dtb_authenticated = authenticated;
}

const char* fit_find_images(fdt_ctx* ctx, const char** pkernel,
    const char** pflat_dt, const char** pramdisk, const char** pfpga)
{
    (void)ctx;
    mock_fit_selections++;
    if (pkernel != NULL)
        *pkernel = mock_kernel;
    if (pflat_dt != NULL)
        *pflat_dt = mock_flat_dt;
    if (pramdisk != NULL) {
        *pramdisk = mock_ramdisk;
#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
        if (ctx->capacity == TEST_SIZE_LARGE) {
            if (update_case == MISSING_UPDATE_RD) {
                *pramdisk = NULL;
            }
            else if (update_case == KERNEL_AS_RD) {
                *pramdisk = mock_kernel;
            }
        }
#endif
    }
    if (pfpga != NULL)
        *pfpga = NULL;
    return "conf-1";
}

void* fit_load_image(fdt_ctx* ctx, const char* image, int* lenp)
{
    (void)ctx;
    (void)image;
    if (lenp != NULL)
        *lenp = 64;
    return firmware_dtb;
}

void* fit_load_kernel(fdt_ctx* ctx, const char* kernel_node, int* lenp)
{
    (void)ctx;
    (void)kernel_node;
    if (lenp != NULL)
        *lenp = 64;
    /* Any in-range address; the test only cares about the DTB path. */
    return (void*)WOLFBOOT_LOAD_ADDRESS;
}

#ifdef WOLFBOOT_VERSAL2_EL3
int fit_load_ramdisk_ex(fdt_ctx* ctx, const char* ramdisk_node, fdt_ctx* dts,
    int* lenp)
#else
int fit_load_ramdisk(fdt_ctx* ctx, const char* ramdisk_node, fdt_ctx* dts)
#endif
{
    (void)ctx;
    (void)ramdisk_node;
    mock_ramdisk_calls++;
    mock_ramdisk_saw_get_dts = mock_get_dts_calls;
    mock_ramdisk_dts = dts;
#ifdef WOLFBOOT_VERSAL2_EL3
    *lenp = ctx->capacity == TEST_SIZE_SMALL ? 37 : 83;
#endif
#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
    if (ctx->capacity == TEST_SIZE_SMALL && update_case != FAILED_BOTH_LOADS) {
        return 0;
    }
#endif
    return mock_ramdisk_ret;
}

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

void do_boot(const uint32_t *address, const uint32_t *dts)
{
    struct wolfBoot_image boot_image;
    (void)dts;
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
static void add_dts_digest(uint8_t *dst, const uint8_t *dts_digest)
{
    uint32_t word = SHA256_DIGEST_SIZE << 16 | HDR_DEVICE_TREE_DIGEST;

    ext_flash_write((uintptr_t)dst, (void *)&word, 4);
    ext_flash_write((uintptr_t)dst + 4, dts_digest, SHA256_DIGEST_SIZE);
}

static int add_payload(uint8_t part, uint32_t version, uint32_t size)
{
    uint32_t word;
    uint16_t word16;
    int i;
    uint8_t *base = (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS;
    int ret;
    uint32_t digest_off = DIGEST_TLV_OFF_IN_HDR;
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

    if (mock_signed_dts_digest != NULL) {
        add_dts_digest(base + digest_off, mock_signed_dts_digest);
        digest_off += 4 + SHA256_DIGEST_SIZE;
    }

    /* Add the header up to the digest TLV to sha calculation */
    ret = wc_Sha256Update(&sha, base, digest_off);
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
    ext_flash_write((uintptr_t)base + digest_off, (void *)&word, 4);
    ext_flash_write((uintptr_t)base + digest_off + 4, digest,
            SHA256_DIGEST_SIZE);
    if (mock_unsigned_dts_digest != NULL) {
        add_dts_digest(base + digest_off + 4 + SHA256_DIGEST_SIZE,
            mock_unsigned_dts_digest);
    }
    printf("SHA digest written\n");
    for (i = 0; i < 32; i++) {
        printf("%02x ", digest[i]);
    }
    printf("\n");
    ext_flash_lock();

    return 0;
}

static void reset_fit_mocks(void)
{
    reset_mock_stats();
    mock_kernel = "kernel-1";
    mock_flat_dt = NULL;
    mock_ramdisk = "ramdisk-1";
    mock_fit_selections = 0;
    mock_get_dts_calls = 0;
    mock_ramdisk_calls = 0;
    mock_ramdisk_ret = 0;
#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
    update_case = VALID_UPDATE;
#endif
    mock_ramdisk_saw_get_dts = 0;
    mock_ramdisk_dts = NULL;
    mock_hal_dts = firmware_dtb;
    mock_fdt_open_fail_blob = NULL;
    mock_dtb_authenticated = 0;
    mock_signed_dts_digest = NULL;
    mock_unsigned_dts_digest = NULL;
    memset(firmware_dtb, 0, sizeof(firmware_dtb));
    memset(dts_stage, 0, sizeof(dts_stage));
}

#ifdef WOLFBOOT_VERSAL2_EL3
static uintptr_t mock_atf;
static uintptr_t mock_app;
static int mock_loads;
static int mock_jumps;
static int mock_missing;
static int mock_update_missing_atf;
static int mock_update_seen;
static const char *mock_fail_member;
static int mock_fail_both;
static int mock_short_load;
static int mock_boot_loads;

int fdt_path_offset(const fdt_ctx *ctx, const char *path)
{
    if (strcmp(path, "/images") == 0) {
        return 4;
    }
    if (strcmp(path, "/images/atf") == 0) {
        /* The larger fixture is UPDATE. */
        if (ctx->capacity == TEST_SIZE_LARGE) {
            mock_update_seen++;
            if (mock_update_missing_atf) {
                return -1;
            }
        }
        if (mock_missing) {
            return -1;
        }
        return 1;
    }
    if (strcmp(path, "/images/fdt-1") == 0) {
        return 3;
    }
    ck_assert_str_eq(path, "/images/kernel-1");
    return 2;
}

#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
int fdt_subnode_offset(const fdt_ctx *ctx, int parent, const char *name)
{
    ck_assert_int_eq(parent, 4);
    if (strcmp(name, mock_kernel) == 0) {
        return 2;
    }
    ck_assert_str_eq(name, mock_ramdisk);
    if (update_case == MISSING_UPDATE_NODE &&
            ctx->capacity == TEST_SIZE_LARGE) {
        return -1;
    }
    return 5;
}
#endif

void *fdt_getprop_address(const fdt_ctx *ctx, int node, const char *name)
{
    (void)ctx;
    (void)name;
    if (node == 1) {
        return (void*)mock_atf;
    }
    return (void*)mock_app;
}

const void *fdt_getprop(const fdt_ctx *ctx, int node, const char *name,
    int *len)
{
#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
    if (node == 5 && strcmp(name, "type") == 0) {
        if (ctx->capacity == TEST_SIZE_LARGE) {
            if (update_case == WRONG_RD_TYPE) {
                *len = sizeof("kernel");
                return "kernel";
            }
            if (update_case == NO_RD_TYPE) {
                *len = -1;
                return NULL;
            }
        }
        *len = sizeof("ramdisk");
        return "ramdisk";
    }
#endif
    if (node == 3 && strcmp(name, "entry") == 0) {
        *len = -1;
        return NULL;
    }
    if (strcmp(name, "data") == 0 || strcmp(name, "entry") == 0) {
        *len = 64;
        return ctx->blob;
    }
    *len = -1;
    return NULL;
}

void *fit_load_image_to(fdt_ctx *ctx, const char *name, void *dst,
    uint32_t limit, int *len)
{
    if (ctx->capacity == TEST_SIZE_SMALL) {
        mock_boot_loads++;
    }
    else {
        ck_assert_uint_eq(ctx->capacity, TEST_SIZE_LARGE);
    }
    ck_assert_uint_ge(limit, 64);
    if (strcmp(name, "atf") == 0) {
        ck_assert_uint_eq((uintptr_t)dst, mock_atf);
    }
    else {
        ck_assert_str_eq(name, "kernel-1");
        ck_assert_uint_eq((uintptr_t)dst, mock_app);
    }
    mock_loads++;
    if (len != NULL) {
        *len = 64;
    }
    if (mock_fail_member != NULL && strcmp(name, mock_fail_member) == 0 &&
            (ctx->capacity == TEST_SIZE_LARGE || mock_fail_both)) {
        if (!mock_short_load) {
            return NULL;
        }
        if (len != NULL) {
            *len = 60;
        }
    }
    return dst;
}

static unsigned flushed;

void flush_dcache_range(uintptr_t start, uintptr_t end)
{
    if (start == mock_atf || start == mock_app) {
        ck_assert_uint_eq(end - start, 64);
        if (start == mock_atf) {
            flushed |= 1;
        }
        else {
            flushed |= 2;
        }
    }
    else if (start == fit_ramdisk_address()) {
        ck_assert_uint_eq(end - start,
            wolfBoot_ramboot_part() == PART_BOOT ? 37 : 83);
        flushed |= 8;
    }
    else {
        ck_assert_uint_eq(start, (uintptr_t)wolfBoot_get_dts_address());
        ck_assert_uint_gt(end, start);
        ck_assert_uint_le(end - start, WOLFBOOT_DTS_MAX_SIZE);
        flushed |= 4;
    }
}

void versal2_bl31_handoff(uintptr_t atf, uintptr_t app)
{
    if (wolfBoot_get_dts_address() != NULL) {
        ck_assert_uint_eq(flushed, mock_ramdisk_dts != NULL ? 15 : 7);
    }
    else {
        ck_assert_uint_eq(flushed, 3);
    }
    ck_assert_uint_eq(atf, mock_atf);
    ck_assert_uint_eq(app, mock_app);
    mock_jumps++;
}

static void prepare_el3(void)
{
    reset_fit_mocks();
    mock_ramdisk = NULL;
    mock_atf = 0x1600000;
    mock_app = 0x30000000;
    mock_loads = 0;
    mock_jumps = 0;
    flushed = 0;
    mock_missing = 0;
    mock_update_missing_atf = 0;
    mock_update_seen = 0;
    mock_fail_member = NULL;
    mock_fail_both = 0;
    mock_short_load = 0;
    mock_boot_loads = 0;
    prepare_flash();
    ck_assert_int_eq(add_payload(PART_BOOT, 1, TEST_SIZE_SMALL), 0);
}

#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
START_TEST(test_el3_required_ramdisk)
{
    int fallback = _i != VALID_UPDATE;
    int failed_load = _i == FAILED_RD_LOAD || _i == FAILED_BOTH_LOADS;

    prepare_el3();
    mock_app = 0x24000000;
    mock_flat_dt = "fdt-1";
    update_case = _i;
    if (_i != MISSING_BOTH_RD) {
        mock_ramdisk = "ramdisk-1";
    }
    if (failed_load) {
        mock_ramdisk_ret = -1;
    }
    ck_assert_int_eq(add_payload(PART_UPDATE, 2, TEST_SIZE_LARGE), 0);
    wolfBoot_start();
    ck_assert_int_eq(mock_update_seen, 1);
    if (fallback) {
        ck_assert_int_eq(mock_fit_selections, 2);
    }
    else {
        ck_assert_int_eq(mock_fit_selections, 1);
    }
    if (_i == MISSING_BOTH_RD || _i == FAILED_BOTH_LOADS) {
        ck_assert_int_ne(wolfBoot_panicked, 0);
        ck_assert_int_eq(mock_loads, failed_load ? 4 : 0);
        ck_assert_int_eq(mock_ramdisk_calls, failed_load ? 2 : 0);
        ck_assert_int_eq(mock_jumps, 0);
        ck_assert_int_eq(flushed, 0);
    }
    else {
        ck_assert_int_eq(mock_loads, failed_load ? 4 : 2);
        ck_assert_int_eq(mock_ramdisk_calls, failed_load ? 2 : 1);
        ck_assert_ptr_nonnull(mock_ramdisk_dts);
        if (fallback) {
            ck_assert_int_eq(mock_boot_loads, 2);
            ck_assert_int_eq(wolfBoot_ramboot_part(), PART_BOOT);
        }
        else {
            ck_assert_int_eq(mock_boot_loads, 0);
            ck_assert_int_eq(wolfBoot_ramboot_part(), PART_UPDATE);
        }
        ck_assert_int_eq(wolfBoot_panicked, 0);
        ck_assert_int_eq(mock_jumps, 1);
    }
    cleanup_flash();
}
END_TEST
#else
START_TEST(test_el3_boot)
{
    prepare_el3();
    if (_i == 1) {
        mock_update_missing_atf = 1;
        ck_assert_int_eq(add_payload(PART_UPDATE, 2, TEST_SIZE_LARGE), 0);
    }
    if (_i == 2) {
        mock_atf = WOLFBOOT_ORIGIN - VERSAL2_BL31_SIZE;
    }
    if (_i == 3) {
        mock_atf = WOLFBOOT_LOAD_DTS_ADDRESS - VERSAL2_BL31_SIZE;
    }
    if (_i == 4) {
        mock_atf = WOLFBOOT_LOAD_DTS_ADDRESS + WOLFBOOT_DTS_MAX_SIZE;
    }
    /* The last byte of the BL31 reservation may be the last DDR byte. */
    if (_i == 5) {
        mock_atf = VERSAL2_DDR_0_HIGH + 1 - VERSAL2_BL31_SIZE;
    }
    wolfBoot_start();
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_loads, 2);
    ck_assert_int_eq(mock_jumps, 1);
    ck_assert_int_eq(wolfBoot_staged_ok, 0);
    ck_assert_int_eq(wolfBoot_ramboot_part(), PART_BOOT);
    ck_assert_int_eq(mock_update_seen, _i == 1);
#ifdef VERSAL2_EL2_RESUME
    ck_assert_int_eq(mock_get_dts_calls, 1);
    ck_assert_ptr_eq(wolfBoot_get_dts_address(), dts_stage);
#else
    ck_assert_int_eq(mock_get_dts_calls, 0);
    ck_assert_ptr_null(wolfBoot_get_dts_address());
#endif
    cleanup_flash();
}
END_TEST

START_TEST(test_el3_load_failure)
{
    int attempts = 2;

    prepare_el3();
    ck_assert_int_eq(add_payload(PART_UPDATE, 2, TEST_SIZE_LARGE), 0);
    mock_fail_member = "atf";
    if (_i & 1) {
        mock_fail_member = "kernel-1";
        attempts = 1;
    }
    /* Repeat the same slot cases with a short but successful copy. */
    mock_fail_both = (_i & 2) != 0;
    mock_short_load = (_i & 4) != 0;
    wolfBoot_start();
    ck_assert_int_eq(mock_update_seen, 1);
    /* Select UPDATE once, then select BOOT afresh on fallback. */
    ck_assert_int_eq(mock_fit_selections, 2);
    ck_assert_int_eq(mock_loads - mock_boot_loads, attempts);
    if (mock_fail_both) {
        ck_assert_int_eq(mock_boot_loads, attempts);
        ck_assert_int_ne(wolfBoot_panicked, 0);
        ck_assert_int_eq(mock_jumps, 0);
    }
    else {
        ck_assert_int_eq(mock_boot_loads, 2);
        ck_assert_int_eq(wolfBoot_panicked, 0);
        ck_assert_int_eq(mock_jumps, 1);
        ck_assert_int_eq(wolfBoot_ramboot_part(), PART_BOOT);
    }
    cleanup_flash();
}
END_TEST

START_TEST(test_el3_refuse_before_load)
{
    prepare_el3();
    switch (_i) {
        case 0: mock_missing = 1; break;
        case 1: mock_app = WOLFBOOT_ORIGIN; break;
        case 2: mock_atf = WOLFBOOT_ORIGIN - 4; break;
        case 3: mock_atf = mock_app - 4; break;
        case 4: mock_atf = mock_app + 4; break;
        case 5: mock_kernel = NULL; break;
        case 6: mock_atf = WOLFBOOT_LOAD_DTS_ADDRESS; break;
        case 7: mock_atf = WOLFBOOT_LOAD_DTS_ADDRESS - 60; break;
        case 8: mock_app = WOLFBOOT_LOAD_DTS_ADDRESS + 4; break;
        case 9: mock_flat_dt = "unknown"; break;
        case 10: mock_ramdisk = "ramdisk-1"; break;
        case 11:
            mock_flat_dt = "fdt-1";
            mock_ramdisk = "ramdisk-1";
            break;
        case 12:
#ifdef VERSAL2_EL2_RESUME
            mock_flat_dt = "fdt-1";
            mock_ramdisk = "ramdisk-1";
            if (fit_ramdisk_address() != 0) {
                mock_app = fit_ramdisk_address() - 60;
            }
#else
            mock_app += 4096;
#endif
            break;
        case 13: mock_atf += 2; break;
        case 14: mock_app += 2; break;
        /* The BL31 image fits but its runtime storage would overlap. */
        case 15: mock_atf = mock_app - VERSAL2_BL31_SIZE / 2; break;
        case 16:
            mock_atf = WOLFBOOT_LOAD_DTS_ADDRESS - VERSAL2_BL31_SIZE + 4;
            break;
        case 17: mock_atf = WOLFBOOT_ORIGIN - VERSAL2_BL31_SIZE + 4; break;
        case 18: mock_fdt_open_fail_blob = (void*)WOLFBOOT_LOAD_ADDRESS; break;
        case 19:
            mock_atf = VERSAL2_DDR_0_HIGH + 1 - VERSAL2_BL31_SIZE + 4;
            break;
#ifdef VERSAL2_EL2_RESUME
        case 20: mock_app = VERSAL2_DDR_0_HIGH + 1; break;
        /* The mock application is 64 bytes long. */
        case 21: mock_app = VERSAL2_DDR_0_HIGH + 1 - 60; break;
#endif
    }
    wolfBoot_start();
    ck_assert_int_ne(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_loads, 0);
    ck_assert_int_eq(mock_jumps, 0);
    ck_assert_int_eq(wolfBoot_staged_ok, 0);
    cleanup_flash();
}
END_TEST
#endif /* WOLFBOOT_FIT_RAMDISK_REQUIRED */
#ifdef VERSAL2_EL2_RESUME
START_TEST(test_el3_linux_fit)
{
    prepare_el3();
    mock_app = 0x24000000;
    mock_flat_dt = "fdt-1";
    mock_ramdisk = "ramdisk-1";
    wolfBoot_start();
    ck_assert_int_eq(mock_fit_selections, 1);
#if defined(WOLFBOOT_FIT_RAMDISK) && defined(WOLFBOOT_LOAD_RAMDISK_ADDRESS)
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_jumps, 1);
    ck_assert_int_eq(mock_get_dts_calls, 0);
    ck_assert_int_eq(mock_ramdisk_calls, 1);
    ck_assert_ptr_nonnull(mock_ramdisk_dts);
    ck_assert_ptr_eq(wolfBoot_get_dts_address(), dts_stage);
#else
    ck_assert_int_ne(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_loads, 0);
    ck_assert_int_eq(mock_ramdisk_calls, 0);
    ck_assert_int_eq(mock_jumps, 0);
#endif
    cleanup_flash();
}
END_TEST
#endif
#else
/* A kernel-only FIT falls back to the device tree the boot firmware left,
 * and the initrd fixup has to be applied to THAT tree. */
START_TEST (test_ram_fit_kernel_only_uses_firmware_dtb_for_initrd)
{
    reset_fit_mocks();
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);

    wolfBoot_start();

    /* The firmware DTB was consulted ... */
    ck_assert_int_gt(mock_get_dts_calls, 0);
    /* ... the fixup ran ... */
    ck_assert_int_eq(mock_ramdisk_calls, 1);
    /* ... and it ran after that fallback, not before it. */
    ck_assert_int_gt(mock_ramdisk_saw_get_dts, 0);
    /* ... against a real tree rather than NULL. */
    ck_assert_ptr_nonnull(mock_ramdisk_dts);
    cleanup_flash();
}
END_TEST

/* When the FIT does carry its own fdt, that one wins and the firmware
 * fallback is not consulted - but the fixup still runs exactly once. */
START_TEST (test_ram_fit_own_dtb_skips_firmware_fallback)
{
    reset_fit_mocks();
    mock_flat_dt = "fdt-1";
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);

    wolfBoot_start();

    ck_assert_int_eq(mock_get_dts_calls, 0);
    ck_assert_int_eq(mock_ramdisk_calls, 1);
    ck_assert_ptr_nonnull(mock_ramdisk_dts);
    cleanup_flash();
}
END_TEST

/* A ramdisk that cannot be staged, or that has no tree to be announced in,
 * is logged and the kernel boots anyway rather than the boot aborting. */
START_TEST (test_ram_fit_ramdisk_failure_still_boots)
{
    reset_fit_mocks();
    mock_ramdisk_ret = -1;
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_ramdisk_calls, 1);
    cleanup_flash();
}
END_TEST

/* A firmware DTB that passes the size check but will not open for the fixup
 * must not be handed to fit_load_ramdisk() as if it were a tree. */
START_TEST (test_ram_fit_firmware_dtb_that_does_not_open)
{
    reset_fit_mocks();
    /* The size check runs on the HAL address; only the staged copy the
     * fixup opens is refused. */
    mock_fdt_open_fail_blob = dts_stage;
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);

    wolfBoot_start();

    ck_assert_int_eq(mock_ramdisk_calls, 1);
    ck_assert_ptr_null(mock_ramdisk_dts);
    ck_assert_int_eq(wolfBoot_panicked, 0);
    cleanup_flash();
}
END_TEST

/* A HAL that already returns the staging address is used in place: nothing
 * is copied over it, and the fixup still gets that same tree. */
START_TEST (test_ram_fit_hal_returns_the_staging_address)
{
    reset_fit_mocks();
    mock_hal_dts = dts_stage;
    memset(firmware_dtb, 0x5A, sizeof(firmware_dtb));
    memset(dts_stage, 0xA5, sizeof(dts_stage));
    prepare_flash();
    add_payload(PART_BOOT, 1, TEST_SIZE_SMALL);

    wolfBoot_start();

    /* Not overwritten from the HAL buffer. */
    ck_assert_uint_eq(dts_stage[0], 0xA5);
    ck_assert_int_eq(mock_ramdisk_calls, 1);
    ck_assert_ptr_nonnull(mock_ramdisk_dts);
    ck_assert_int_eq(wolfBoot_panicked, 0);
    cleanup_flash();
}
END_TEST

/* Fills the firmware DTB and returns the digest "sign --dts" would bind */
static void make_firmware_dtb(uint8_t *dts_digest)
{
    wc_Sha256 sha;

    memset(firmware_dtb, 0x5A, sizeof(firmware_dtb));
    ck_assert_int_eq(wc_InitSha256_ex(&sha, NULL, INVALID_DEVID), 0);
    /* 64 is the size the fdt_open() stub reports */
    ck_assert_int_eq(wc_Sha256Update(&sha, firmware_dtb, 64), 0);
    ck_assert_int_eq(wc_Sha256Final(&sha, dts_digest), 0);
    wc_Sha256Free(&sha);
}

START_TEST (test_ram_fit_signed_dts_digest_authenticates)
{
    uint8_t dts_digest[SHA256_DIGEST_SIZE];

    reset_fit_mocks();
    make_firmware_dtb(dts_digest);
    mock_signed_dts_digest = dts_digest;
    prepare_flash();
    ck_assert_int_eq(add_payload(PART_BOOT, 1, TEST_SIZE_SMALL), 0);

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(wolfBoot_staged_ok, 1);
    ck_assert_int_eq(mock_dtb_authenticated, 1);
    cleanup_flash();
}
END_TEST

/* The image digest covers the header only up to its own TLV, so a device tree
 * digest after it counts as missing even though the image verifies. */
START_TEST (test_ram_fit_unsigned_dts_digest_is_ignored)
{
    uint8_t dts_digest[SHA256_DIGEST_SIZE];

    reset_fit_mocks();
    make_firmware_dtb(dts_digest);
    mock_unsigned_dts_digest = dts_digest;
    prepare_flash();
    ck_assert_int_eq(add_payload(PART_BOOT, 1, TEST_SIZE_SMALL), 0);

    wolfBoot_start();

    ck_assert_int_eq(mock_dtb_authenticated, 0);
#ifdef WOLFBOOT_REQUIRE_SIGNED_DTB
    ck_assert_int_eq(wolfBoot_panicked, 1);
    ck_assert_int_eq(wolfBoot_staged_ok, 0);
#else
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(wolfBoot_staged_ok, 1);
#endif
    cleanup_flash();
}
END_TEST

/* An unsigned digest that matches does not override a signed one that does
 * not. */
START_TEST (test_ram_fit_signed_dts_digest_mismatch_panics)
{
    uint8_t dts_digest[SHA256_DIGEST_SIZE];
    uint8_t other_digest[SHA256_DIGEST_SIZE];

    reset_fit_mocks();
    make_firmware_dtb(dts_digest);
    memset(other_digest, 0xA5, sizeof(other_digest));
    mock_signed_dts_digest = other_digest;
    mock_unsigned_dts_digest = dts_digest;
    prepare_flash();
    ck_assert_int_eq(add_payload(PART_BOOT, 1, TEST_SIZE_SMALL), 0);

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 1);
    ck_assert_int_eq(wolfBoot_staged_ok, 0);
    cleanup_flash();
}
END_TEST
#endif /* WOLFBOOT_VERSAL2_EL3 */

Suite *wolfboot_suite(void)
{
    Suite *s = suite_create("wolfBoot");
    TCase *tc = tcase_create("update-ram-fit");
    tcase_set_timeout(tc, 20);
#ifdef WOLFBOOT_VERSAL2_EL3
#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
    tcase_add_loop_test(tc, test_el3_required_ramdisk, 0, LINUX_CASES);
#else
    tcase_add_loop_test(tc, test_el3_boot, 0, 6);
    tcase_add_loop_test(tc, test_el3_load_failure, 0, 8);
#ifdef VERSAL2_EL2_RESUME
    tcase_add_loop_test(tc, test_el3_refuse_before_load, 0, 22);
#else
    tcase_add_loop_test(tc, test_el3_refuse_before_load, 0, 20);
#endif
#endif
#ifdef VERSAL2_EL2_RESUME
    tcase_add_test(tc, test_el3_linux_fit);
#endif
#else
#ifndef WOLFBOOT_REQUIRE_SIGNED_DTB
    /* These boot a firmware DTB that has no digest */
    tcase_add_test(tc, test_ram_fit_kernel_only_uses_firmware_dtb_for_initrd);
    tcase_add_test(tc, test_ram_fit_own_dtb_skips_firmware_fallback);
    tcase_add_test(tc, test_ram_fit_ramdisk_failure_still_boots);
    tcase_add_test(tc, test_ram_fit_firmware_dtb_that_does_not_open);
    tcase_add_test(tc, test_ram_fit_hal_returns_the_staging_address);
#endif
    tcase_add_test(tc, test_ram_fit_signed_dts_digest_authenticates);
    tcase_add_test(tc, test_ram_fit_unsigned_dts_digest_is_ignored);
    tcase_add_test(tc, test_ram_fit_signed_dts_digest_mismatch_panics);
#endif /* WOLFBOOT_VERSAL2_EL3 */
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    SRunner *sr = srunner_create(wolfboot_suite());
    srunner_set_fork_status(sr, CK_NOFORK);
    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails ? 1 : 0;
}
