/* unit-update-disk-oob.c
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

#define WOLFBOOT_UPDATE_DISK
#define WOLFBOOT_SELF_UPDATE_MONOLITHIC
#define RAM_CODE
#define WOLFBOOT_SELF_HEADER
#define IMAGE_HEADER_SIZE 256
#define BOOT_PART_A 0
#define BOOT_PART_B 1
#define MOCK_ADDRESS_BOOT 0xCD000000

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <check.h>

#include "hal.h"
#include "target.h"
#include "wolfboot/wolfboot.h"
#include "image.h"
#include "loader.h"
#ifdef UNIT_DISK_AMP
#include "elf.h"
#endif

/* The secure cap on the RAM load region. Kept in sync with the
 * -DWOLFBOOT_RAMBOOT_MAX_SIZE passed by the Makefile so the same value both
 * sizes the load buffer here and bounds the loader (src/update_disk.c). */
#ifdef WOLFBOOT_RAMBOOT_MAX_SIZE
#define DISK_LOAD_MAX WOLFBOOT_RAMBOOT_MAX_SIZE
#else
#define DISK_LOAD_MAX 0x1000
#endif

/* How far past the load region the malicious header drives the write, and the
 * size of the guard band used to detect it. The overshoot is intentionally
 * kept smaller than the canary so the OOB write is contained and observable
 * (rather than wandering into unrelated memory). */
#define OOB_OVERSHOOT     1024
#define CANARY_SIZE       2048
#define ATTACKER_FW_SIZE  (DISK_LOAD_MAX + OOB_OVERSHOOT)
#define CANARY_FILL       0xCC

/* Load region followed immediately by a guard band. Members of a single
 * struct are laid out in declaration order, so any write past load[] lands
 * in canary[] where we can detect it without relying on ASan. */
static struct {
    uint8_t load[DISK_LOAD_MAX];
    uint8_t canary[CANARY_SIZE];
} region;
#ifdef WOLFBOOT_LOAD_ADDRESS
#undef WOLFBOOT_LOAD_ADDRESS
#endif
#define WOLFBOOT_LOAD_ADDRESS ((uintptr_t)region.load)

#ifdef UNIT_DISK_AMP
/* The AMP image's memory sits in the tail of the load region: a staging copy
 * that reaches it must be refused before any byte is written. */
#define AMP_TEST_SIZE     0x100
#define AMP_TEST_OFF      (DISK_LOAD_MAX - AMP_TEST_SIZE)
#define AMP_TEST_FILL     0xA5
#define MPFS_AMP_MEM_BASE ((uintptr_t)region.load + AMP_TEST_OFF)
#define MPFS_AMP_MEM_SIZE AMP_TEST_SIZE
#endif

/* Backing store for the partitions. Partition A is sized to the attacker's
 * declared image so the mock disk serves every requested byte (modelling a
 * large attacker-written partition); partition B is left blank. */
static uint8_t part_a_image[IMAGE_HEADER_SIZE + ATTACKER_FW_SIZE];
static uint8_t part_b_image[IMAGE_HEADER_SIZE];

static int mock_disk_init_ret;
static int mock_disk_close_called;
static int mock_do_boot_called;
static const uint32_t *mock_boot_address;
static int mock_verify_integrity_ret;
static int mock_verify_authenticity_ret;
static int mock_image_part_matches_ret;
static int mock_flash_protect_called;
static haladdr_t mock_flash_protect_addr;
static int mock_flash_protect_len;

static void build_part_a(uint32_t version, uint32_t fw_size, uint8_t fill)
{
    uint32_t magic = WOLFBOOT_MAGIC;
    uint16_t hdr_version = HDR_VERSION;
    uint16_t ver_len = 4;

    memset(part_a_image, 0, sizeof(part_a_image));
    memcpy(part_a_image, &magic, sizeof(magic));
    memcpy(part_a_image + sizeof(uint32_t), &fw_size, sizeof(fw_size));
    memcpy(part_a_image + IMAGE_HEADER_OFFSET, &hdr_version,
        sizeof(hdr_version));
    memcpy(part_a_image + IMAGE_HEADER_OFFSET + sizeof(uint16_t), &ver_len,
        sizeof(ver_len));
    memcpy(part_a_image + IMAGE_HEADER_OFFSET + 2 * sizeof(uint16_t), &version,
        sizeof(version));
    memset(part_a_image + IMAGE_HEADER_SIZE, fill,
        sizeof(part_a_image) - IMAGE_HEADER_SIZE);
}

static void reset_mocks(void)
{
    memset(region.load, 0, sizeof(region.load));
    memset(region.canary, CANARY_FILL, sizeof(region.canary));
#ifdef UNIT_DISK_AMP
    memset(region.load + AMP_TEST_OFF, AMP_TEST_FILL, AMP_TEST_SIZE);
#endif
    memset(part_b_image, 0, sizeof(part_b_image));
    mock_disk_init_ret = 0;
    mock_disk_close_called = 0;
    mock_do_boot_called = 0;
    mock_boot_address = NULL;
    mock_verify_integrity_ret = 0;
    mock_verify_authenticity_ret = 0;
    mock_flash_protect_called = 0;
    mock_flash_protect_addr = 0;
    mock_flash_protect_len = 0;
    wolfBoot_panicked = 0;
}

static int canary_intact(void)
{
    size_t i;
    for (i = 0; i < sizeof(region.canary); i++) {
        if (region.canary[i] != CANARY_FILL)
            return 0;
    }
    return 1;
}

int disk_init(int drv)
{
    (void)drv;
    return mock_disk_init_ret;
}

int disk_open(int drv)
{
    (void)drv;
    return 0;
}

void disk_close(int drv)
{
    (void)drv;
    mock_disk_close_called++;
}

/* Serve bytes from the backing partition, clamped only to the partition's own
 * size - exactly like a real disk driver, and crucially NOT to the size of the
 * RAM destination. */
int disk_part_read(int drv, int part, uint64_t off, uint64_t sz, uint8_t *buf)
{
    const uint8_t *image;
    uint64_t max;

    (void)drv;
    if (part == BOOT_PART_A) {
        image = part_a_image;
        max = sizeof(part_a_image);
    } else {
        image = part_b_image;
        max = sizeof(part_b_image);
    }
    if (off >= max)
        return -1;
    if (sz > (max - off))
        sz = max - off;
    memcpy(buf, image + off, (size_t)sz);
    return (int)sz;
}

uint32_t wolfBoot_get_blob_version(uint8_t *blob)
{
    uint32_t magic;
    uint32_t version;

    memcpy(&magic, blob, sizeof(magic));
    if (magic != WOLFBOOT_MAGIC)
        return 0;
    memcpy(&version, blob + IMAGE_HEADER_OFFSET + 2 * sizeof(uint16_t),
        sizeof(version));
    return version;
}

int wolfBoot_open_image_address(struct wolfBoot_image* img, uint8_t* image)
{
    uint32_t magic;
    uint32_t fw_size;

    memcpy(&magic, image, sizeof(magic));
    if (magic != WOLFBOOT_MAGIC)
        return -1;
    memset(img, 0, sizeof(*img));
    img->hdr = image;
    memcpy(&fw_size, image + sizeof(uint32_t), sizeof(fw_size));
    img->fw_size = fw_size;
    img->fw_base = image + IMAGE_HEADER_SIZE;
    img->hdr_ok = 1;
    return 0;
}

int wolfBoot_verify_integrity(struct wolfBoot_image* img)
{
    img->sha_ok = (mock_verify_integrity_ret == 0) ? 1 : 0;
    return mock_verify_integrity_ret;
}

int wolfBoot_verify_authenticity(struct wolfBoot_image* img)
{
    img->signature_ok = (mock_verify_authenticity_ret == 0) ? 1 : 0;
    return mock_verify_authenticity_ret;
}

int wolfBoot_image_part_matches(struct wolfBoot_image* img)
{
    (void)img;
    return mock_image_part_matches_ret;
}

int wolfBoot_get_dts_size(void *dts_addr, uint32_t capacity)
{
    (void)capacity;
    (void)dts_addr;
    return -1;
}

void hal_prepare_boot(void)
{
}

#ifdef UNIT_DISK_AMP
int elf_load_image_mmu(uint8_t *image, uint32_t image_sz, uintptr_t *pentry,
    elf_mmu_map_cb mmu_cb)
{
    (void)image;
    (void)image_sz;
    (void)pentry;
    (void)mmu_cb;
    return -1;
}
#endif

void do_boot(const uint32_t *address)
{
    mock_do_boot_called++;
    mock_boot_address = address;
}

int hal_flash_protect(haladdr_t address, int len)
{
    mock_flash_protect_called++;
    mock_flash_protect_addr = address;
    mock_flash_protect_len = len;
    return 0;
}

#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
#define MOCK_MAX_RECORDS 16
static struct wolfBoot_failure_record mock_records[MOCK_MAX_RECORDS];
static int mock_record_count;

int wolfBoot_record_failure(uint8_t phase, uint8_t cause, uint8_t partition,
    uint32_t fw_version)
{
    if (mock_record_count < MOCK_MAX_RECORDS) {
        mock_records[mock_record_count].phase = phase;
        mock_records[mock_record_count].cause = cause;
        mock_records[mock_record_count].partition = partition;
        mock_records[mock_record_count].fw_version = fw_version;
    }
    mock_record_count++;
    return 0;
}

int wolfBoot_get_failure(int index, struct wolfBoot_failure_record *out)
{
    (void)index;
    (void)out;
    return -1;
}
#endif

#include "update_disk.c"

/* A header that declares fw_size larger than the RAM load region must not be
 * copied into RAM: the write would overrun the load buffer before the image
 * is ever authenticated. The loader must refuse it (panic, no boot) and leave
 * the guard band untouched. */
START_TEST(test_update_disk_oob_rejects_oversize_fw_size)
{
    reset_mocks();
    build_part_a(7, ATTACKER_FW_SIZE, 0xEE);
    /* partition B left blank so A is the only candidate */

    wolfBoot_start();

    ck_assert_msg(canary_intact(),
        "fw_size=%u overran the %u-byte load region into the guard band",
        (unsigned)ATTACKER_FW_SIZE, (unsigned)DISK_LOAD_MAX);
    ck_assert_int_eq(mock_do_boot_called, 0);
    ck_assert_int_gt(wolfBoot_panicked, 0);
}
END_TEST

/* Boundary companion: an image exactly the size of the load region is valid
 * and must still boot. Guards the fix against an off-by-one (it must reject
 * strictly-greater-than, not greater-or-equal). */
START_TEST(test_update_disk_accepts_exact_max_fw_size)
{
    reset_mocks();
    build_part_a(7, DISK_LOAD_MAX, 0xEE);

    wolfBoot_start();

    ck_assert_msg(canary_intact(),
        "exact-max fw_size=%u overran the load region",
        (unsigned)DISK_LOAD_MAX);
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_ptr_eq(mock_boot_address, (const uint32_t *)WOLFBOOT_LOAD_ADDRESS);
}
END_TEST

#ifdef UNIT_DISK_AMP
static int amp_intact(void)
{
    int i;
    for (i = 0; i < AMP_TEST_SIZE; i++) {
        if (region.load[AMP_TEST_OFF + i] != AMP_TEST_FILL)
            return 0;
    }
    return 1;
}

/* An image whose staging range ends one byte inside the AMP memory must be
 * refused before the payload read. */
START_TEST(test_update_disk_amp_rejects_overlap)
{
    reset_mocks();
    build_part_a(7, AMP_TEST_OFF + 1, 0xEE);

    wolfBoot_start();

    ck_assert_msg(amp_intact(), "staging copy wrote into the AMP memory");
    ck_assert_int_eq(mock_do_boot_called, 0);
    ck_assert_int_gt(wolfBoot_panicked, 0);
}
END_TEST

#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
START_TEST(test_update_disk_amp_overlap_is_recorded)
{
    reset_mocks();
    memset(mock_records, 0, sizeof(mock_records));
    mock_record_count = 0;
    build_part_a(7, AMP_TEST_OFF + 1, 0xEE);

    wolfBoot_start();

    ck_assert_int_eq(mock_do_boot_called, 0);
    ck_assert_int_ge(mock_record_count, 1);
    ck_assert_uint_eq(mock_records[0].phase, WOLFBOOT_FAILURE_PHASE_BOOT);
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_HEADER);
    ck_assert_uint_eq(mock_records[0].partition, 0);
    ck_assert_uint_eq(mock_records[0].fw_version, 7);
}
END_TEST
#endif

/* An image that ends right below the AMP memory still boots. */
START_TEST(test_update_disk_amp_accepts_adjacent)
{
    reset_mocks();
    build_part_a(7, AMP_TEST_OFF, 0xEE);

    wolfBoot_start();

    ck_assert_msg(amp_intact(), "staging copy wrote into the AMP memory");
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
}
END_TEST

/* A signed ELF is refused: its segment writes are not checked against the
 * AMP memory. The mock panic returns, so the panic is the signal; the same
 * image with a non-ELF payload boots (accepts_adjacent). */
START_TEST(test_update_disk_amp_rejects_elf)
{
    reset_mocks();
    build_part_a(7, 0x100, 0xEE);
    memcpy(part_a_image + IMAGE_HEADER_SIZE, ELF_IDENT_STR, 4);

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
}
END_TEST

/* The MSS reaches DDR through six windows: 0x80000000 (1 GB cached),
 * 0xC0000000 (256 MB non-cached), 0xD0000000 (256 MB write-combining), and
 * 0x10_00000000, 0x14_00000000 and 0x18_00000000. */
START_TEST(test_update_disk_amp_ddr_windows)
{
    ck_assert(mpfs_ddr_offset(0x91C00000ULL) == 0x11C00000ULL);
    ck_assert(mpfs_ddr_offset(0xCE000000ULL) == 0x0E000000ULL);
    ck_assert(mpfs_ddr_offset(0x1413000000ULL) == 0x13000000ULL);
    ck_assert(mpfs_ddr_offset(0xD0000000ULL) == 0);
    ck_assert(mpfs_ddr_offset(0x180E000000ULL) == 0x0E000000ULL);
    ck_assert(mpfs_ddr_offset(0xE0000000ULL) == MPFS_DDR_NO_OFFSET);
    ck_assert(mpfs_ddr_window_addr(1, 0x11C00000ULL) == 0);

    /* Staging through the non-cached window onto a cached AMP region. */
    ck_assert_int_eq(mpfs_ddr_overlaps(0xCE000000ULL, 0x100000ULL,
        0x8E000000ULL, 0x400000ULL), 1);
    /* A high-window alias of a region above the 256 MB non-cached window. */
    ck_assert_int_eq(mpfs_ddr_overlaps(0x1413000000ULL, 0x1000ULL,
        0x93000000ULL, 0x400000ULL), 1);
    ck_assert_int_eq(mpfs_ddr_overlaps(0x1011C00000ULL, 0x1000ULL,
        0x91C00000ULL, 0x400000ULL), 1);
    /* Through the write-combining windows. */
    ck_assert_int_eq(mpfs_ddr_overlaps(0xDE000000ULL, 0x1000ULL,
        0x8E000000ULL, 0x400000ULL), 1);
    ck_assert_int_eq(mpfs_ddr_overlaps(0x180E000000ULL, 0x1000ULL,
        0x8E000000ULL, 0x400000ULL), 1);
    /* Runs off the end of the cached window into the non-cached one, which
     * starts again at DDR offset 0. */
    ck_assert_int_eq(mpfs_ddr_overlaps(0xBFFFFFF0ULL, 0x110ULL,
        0x80000000ULL, 0x1000ULL), 1);
    ck_assert_int_eq(mpfs_ddr_overlaps(0xBFFFFFF0ULL, 0x110ULL,
        0x80001000ULL, 0x1000ULL), 0);
    ck_assert_int_eq(mpfs_ddr_overlaps(0xCFFFFFF0ULL, 0x110ULL,
        0x80000000ULL, 0x1000ULL), 1);
    /* Crosses the unmapped gap above the write-combining window into the
     * 64-bit cached one. */
    ck_assert_int_eq(mpfs_ddr_overlaps(0xDFFFF000ULL, 0xF20002000ULL,
        0x80000000ULL, 0x1000ULL), 1);
    /* Ends right below the region in DDR. */
    ck_assert_int_eq(mpfs_ddr_overlaps(0xCD000000ULL, 0x1000000ULL,
        0x8E000000ULL, 0x400000ULL), 0);
    ck_assert_int_eq(mpfs_ddr_overlaps(0x1412000000ULL, 0x1000ULL,
        0x91C00000ULL, 0x400000ULL), 0);

    /* The inflate limit is the nearest appearance of the region above. */
    ck_assert(mpfs_ddr_next_start(0x80000000ULL, 0x8E000000ULL) ==
        0x8E000000ULL);
    ck_assert(mpfs_ddr_next_start(0xC0000000ULL, 0x8E000000ULL) ==
        0xCE000000ULL);
    ck_assert(mpfs_ddr_next_start(0xD0000000ULL, 0x8E000000ULL) ==
        0xDE000000ULL);
    ck_assert(mpfs_ddr_next_start(0xE0000000ULL, 0x8E000000ULL) ==
        0x100E000000ULL);
    ck_assert(mpfs_ddr_next_start(0x1300000000ULL, 0x8E000000ULL) ==
        0x140E000000ULL);
    ck_assert(mpfs_ddr_next_start(0x1500000000ULL, 0x8E000000ULL) ==
        0x180E000000ULL);
    ck_assert(mpfs_ddr_next_start(0x1900000000ULL, 0x8E000000ULL) == 0);
}
END_TEST
#endif

Suite *wolfboot_suite(void)
{
    Suite *s = suite_create("wolfBoot");
    TCase *tc = tcase_create("update-disk-oob");

    tcase_add_test(tc, test_update_disk_oob_rejects_oversize_fw_size);
#ifdef UNIT_DISK_AMP
    tcase_add_test(tc, test_update_disk_amp_rejects_overlap);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    tcase_add_test(tc, test_update_disk_amp_overlap_is_recorded);
#endif
    tcase_add_test(tc, test_update_disk_amp_accepts_adjacent);
    tcase_add_test(tc, test_update_disk_amp_rejects_elf);
    tcase_add_test(tc, test_update_disk_amp_ddr_windows);
#else
    tcase_add_test(tc, test_update_disk_accepts_exact_max_fw_size);
#endif
    suite_add_tcase(s, tc);

    return s;
}

int main(void)
{
    int fails;
    Suite *s = wolfboot_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
