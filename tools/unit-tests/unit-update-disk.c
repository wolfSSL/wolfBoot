#define WOLFBOOT_UPDATE_DISK
#define WOLFBOOT_SELF_UPDATE_MONOLITHIC
#define RAM_CODE
#define WOLFBOOT_SELF_HEADER
#ifndef UNIT_DISK_PLAIN
#define EXT_ENCRYPTED
#define ENCRYPT_WITH_CHACHA
#define HAVE_CHACHA
#endif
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
#ifndef UNIT_DISK_PLAIN
#include <wolfssl/wolfcrypt/chacha.h>
#endif

#define TEST_PAYLOAD_SIZE 64

static uint8_t load_buffer[TEST_PAYLOAD_SIZE];
#define WOLFBOOT_LOAD_ADDRESS ((uintptr_t)load_buffer)

static uint8_t part_a_image[IMAGE_HEADER_SIZE + TEST_PAYLOAD_SIZE];
static uint8_t part_b_image[IMAGE_HEADER_SIZE + TEST_PAYLOAD_SIZE];
static int mock_disk_init_ret;
static int mock_disk_close_called;
static int mock_do_boot_called;
static const uint32_t *mock_boot_address;
static int mock_fail_payload_part;
static int mock_fail_all_reads;
static int mock_fail_header_part;
static int mock_verify_integrity_ret;
/* not_ext as the verify calls saw it: the staged image lives in RAM, so an
 * EXT_FLASH build must not route these reads back through external flash. */
static int mock_integrity_saw_not_ext;
static int mock_authenticity_saw_not_ext;
static int mock_part_matches_saw_not_ext;
#ifdef WOLFBOOT_TPM_POLICY_NV
/* The loader's image, so the panic hook can look at its header */
static struct wolfBoot_image *mock_os_image;
static int mock_policy_lock_ret;
static int mock_policy_lock_called;
static int mock_tpm_deinit_called;
static uint32_t mock_hook_boot_magic;
static int mock_hook_boot_called;
static int mock_panic_hdr_wiped;
#endif
static int mock_verify_authenticity_ret;
static int mock_part_mismatch_part;
static int mock_last_read_part;
/* Cipher failures to inject: the header IV (counter 0), the payload IV and
 * the payload decryption, each for this many calls */
static int mock_fail_header_iv;
static int mock_fail_payload_iv;
static int mock_fail_payload_decrypt;
static int mock_fail_header_decrypt;
static int mock_ctx_wiped_at_boot;

#ifndef UNIT_DISK_PLAIN
ChaCha chacha;
#endif

static void set_u16_le(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)(value & 0xFF);
    dst[1] = (uint8_t)(value >> 8);
}

static void set_u32_le(uint8_t *dst, uint32_t value)
{
    dst[0] = (uint8_t)(value & 0xFF);
    dst[1] = (uint8_t)((value >> 8) & 0xFF);
    dst[2] = (uint8_t)((value >> 16) & 0xFF);
    dst[3] = (uint8_t)(value >> 24);
}

static void build_image(uint8_t *image, uint32_t version, uint8_t fill)
{
    memset(image, 0, IMAGE_HEADER_SIZE + TEST_PAYLOAD_SIZE);
    set_u32_le(image, WOLFBOOT_MAGIC);
    set_u32_le(image + sizeof(uint32_t), TEST_PAYLOAD_SIZE);
    set_u16_le(image + IMAGE_HEADER_OFFSET, HDR_VERSION);
    set_u16_le(image + IMAGE_HEADER_OFFSET + sizeof(uint16_t), 4);
    set_u32_le(image + IMAGE_HEADER_OFFSET + 2 * sizeof(uint16_t), version);
    memset(image + IMAGE_HEADER_SIZE, fill, TEST_PAYLOAD_SIZE);
}

static int mock_flash_protect_called;
static haladdr_t mock_flash_protect_addr;
static int mock_flash_protect_len;

static void reset_mocks(void)
{
    memset(load_buffer, 0, sizeof(load_buffer));
    memset(part_a_image, 0, sizeof(part_a_image));
    memset(part_b_image, 0, sizeof(part_b_image));
    build_image(part_a_image, 1, 0xA1);
    build_image(part_b_image, 2, 0xB2);
    mock_disk_init_ret = 0;
    mock_disk_close_called = 0;
    mock_do_boot_called = 0;
    mock_boot_address = NULL;
    mock_fail_payload_part = -1;
    mock_fail_all_reads = 0;
    mock_fail_header_part = -1;
    mock_verify_integrity_ret = 0;
    mock_verify_authenticity_ret = 0;
    mock_part_mismatch_part = -2;
    mock_last_read_part = -1;
    mock_integrity_saw_not_ext = -1;
    mock_authenticity_saw_not_ext = -1;
    mock_part_matches_saw_not_ext = -1;
    mock_flash_protect_called = 0;
    mock_flash_protect_addr = 0;
    mock_flash_protect_len = 0;
    mock_fail_header_iv = 0;
    mock_fail_payload_iv = 0;
    mock_fail_payload_decrypt = 0;
    mock_fail_header_decrypt = 0;
    mock_ctx_wiped_at_boot = 0;
    wolfBoot_panicked = 0;
#ifdef WOLFBOOT_TPM_POLICY_NV
    mock_os_image = NULL;
    mock_policy_lock_ret = 0;
    mock_policy_lock_called = 0;
    mock_tpm_deinit_called = 0;
    mock_hook_boot_magic = 0;
    mock_hook_boot_called = 0;
    mock_panic_hdr_wiped = -1;
#endif
}

#ifndef UNIT_DISK_PLAIN
int chacha_init(void)
{
    /* Stands in for the expanded key held in the context */
    memset(&chacha, 0x5A, sizeof(chacha));
    return 0;
}

int wc_Chacha_SetIV(ChaCha* ctx, const byte* inIv, word32 counter)
{
    (void)ctx;
    (void)inIv;
    if ((counter == 0) && (mock_fail_header_iv > 0)) {
        mock_fail_header_iv--;
        return -1;
    }
    if ((counter != 0) && (mock_fail_payload_iv > 0)) {
        mock_fail_payload_iv--;
        return -1;
    }
    return 0;
}

int wc_Chacha_Process(ChaCha* ctx, byte* output, const byte* input, word32 msglen)
{
    (void)ctx;
    if ((msglen == TEST_PAYLOAD_SIZE) && (mock_fail_payload_decrypt > 0)) {
        mock_fail_payload_decrypt--;
        return -1;
    }
    memmove(output, input, msglen);
    /* The header still decrypts to a valid one: only the return code fails */
    if ((msglen == IMAGE_HEADER_SIZE) && (mock_fail_header_decrypt > 0)) {
        mock_fail_header_decrypt--;
        return -1;
    }
    return 0;
}
#endif

void wc_ForceZero(void* mem, size_t len)
{
    volatile uint8_t *p = (volatile uint8_t *)mem;
    while (len-- > 0) {
        *p++ = 0;
    }
}

#ifndef UNIT_DISK_PLAIN
int wolfBoot_initialize_encryption(void)
{
    return chacha_init();
}

int wolfBoot_get_encrypt_key(uint8_t *key, uint8_t *nonce)
{
    memset(key, 0x5A, ENCRYPT_KEY_SIZE);
    memset(nonce, 0xC3, ENCRYPT_NONCE_SIZE);
    return 0;
}
#endif

#ifdef UNIT_DISK_PLAIN
/* The layout build_image() writes: magic, then the version TLV first */
uint32_t wolfBoot_get_blob_version(uint8_t *blob)
{
    uint32_t magic, ver;

    memcpy(&magic, blob, sizeof(magic));
    if (magic != WOLFBOOT_MAGIC)
        return 0;
    memcpy(&ver, blob + IMAGE_HEADER_OFFSET + 2 * sizeof(uint16_t),
        sizeof(ver));
    return ver;
}
#endif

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

int disk_part_read(int drv, int part, uint64_t off, uint64_t sz, uint8_t *buf)
{
    uint8_t *image;
    uint64_t max = IMAGE_HEADER_SIZE + TEST_PAYLOAD_SIZE;

    (void)drv;
    mock_last_read_part = part;
    if (mock_fail_all_reads || ((mock_fail_header_part == part) && (off == 0)))
        return -1;
    image = (part == BOOT_PART_B) ? part_b_image : part_a_image;
    if ((mock_fail_payload_part == part) && (off >= IMAGE_HEADER_SIZE))
        return -1;
    if ((off > max) || (sz > (max - off)))
        return -1;
    memcpy(buf, image + off, (size_t)sz);
    return (int)sz;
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
    mock_integrity_saw_not_ext = img->not_ext;
    if (mock_verify_integrity_ret == 0)
        img->sha_ok = 1;
    return mock_verify_integrity_ret;
}

int wolfBoot_verify_authenticity(struct wolfBoot_image* img)
{
    mock_authenticity_saw_not_ext = img->not_ext;
    if (mock_verify_authenticity_ret == 0)
        img->signature_ok = 1;
    return mock_verify_authenticity_ret;
}

#ifdef WOLFBOOT_TPM_POLICY_NV
int wolfBoot_tpm_policy_nv_lock(void);
void wolfBoot_tpm2_deinit(void);

int wolfBoot_tpm_policy_nv_lock(void)
{
    mock_policy_lock_called++;
    return mock_policy_lock_ret;
}

/* As the real one: locks the hierarchy and halts if that fails */
void wolfBoot_tpm2_deinit(void)
{
    mock_tpm_deinit_called++;
    if (wolfBoot_tpm_policy_nv_lock() != 0)
        wolfBoot_panic();
}

void wolfBoot_hook_boot(struct wolfBoot_image *boot_img)
{
    mock_hook_boot_called++;
    memcpy(&mock_hook_boot_magic, boot_img->hdr, sizeof(uint32_t));
}

void wolfBoot_hook_panic(void)
{
    int i;

    if (mock_os_image == NULL)
        return;
    mock_panic_hdr_wiped = 1;
    for (i = 0; i < IMAGE_HEADER_SIZE; i++) {
        if (mock_os_image->hdr[i] != 0)
            mock_panic_hdr_wiped = 0;
    }
}
#endif

int wolfBoot_image_part_matches(struct wolfBoot_image* img)
{
#ifdef WOLFBOOT_TPM_POLICY_NV
    mock_os_image = img;
#endif
    mock_part_matches_saw_not_ext = img->not_ext;
    /* The header of the slot under test is the last one read. */
    if ((mock_part_mismatch_part == -1) ||
            (mock_last_read_part == mock_part_mismatch_part))
        return -1;
    return 0;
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

void do_boot(const uint32_t *address)
{
    size_t i;

    mock_do_boot_called++;
    mock_boot_address = address;
    mock_ctx_wiped_at_boot = 1;
#ifndef UNIT_DISK_PLAIN
    for (i = 0; i < sizeof(chacha); i++) {
        if (((const uint8_t *)&chacha)[i] != 0)
            mock_ctx_wiped_at_boot = 0;
    }
#else
    (void)i;
#endif
}

int hal_flash_protect(haladdr_t address, int len)
{
    mock_flash_protect_called++;
    mock_flash_protect_addr = address;
    mock_flash_protect_len = len;
    return 0;
}

#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
/* Failure records as update_disk.c reported them, oldest first */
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

static void reset_records(void)
{
    memset(mock_records, 0, sizeof(mock_records));
    mock_record_count = 0;
}
#endif

#include "update_disk.c"

#ifndef UNIT_DISK_PLAIN
START_TEST(test_update_disk_zeroizes_key_material_on_panic)
{
    size_t i;

    reset_mocks();
    mock_disk_init_ret = -1;

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 1);
    for (i = 0; i < ENCRYPT_KEY_SIZE; i++) {
        ck_assert_uint_eq(disk_encrypt_key[i], 0);
    }
    for (i = 0; i < ENCRYPT_NONCE_SIZE; i++) {
        ck_assert_uint_eq(disk_encrypt_nonce[i], 0);
    }
}
END_TEST

START_TEST(test_update_disk_zeroizes_key_material_before_boot)
{
    size_t i;

    reset_mocks();

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_disk_close_called, 1);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_ptr_eq(mock_boot_address, (const uint32_t *)WOLFBOOT_LOAD_ADDRESS);
#ifndef TZEN
    ck_assert_int_eq(mock_flash_protect_called, 1);
    ck_assert_uint_eq((uintptr_t)mock_flash_protect_addr,
        (uintptr_t)WOLFBOOT_ORIGIN);
    ck_assert_int_eq(mock_flash_protect_len, BOOTLOADER_PARTITION_SIZE);
#endif
    for (i = 0; i < ENCRYPT_KEY_SIZE; i++) {
        ck_assert_uint_eq(disk_encrypt_key[i], 0);
    }
    for (i = 0; i < ENCRYPT_NONCE_SIZE; i++) {
        ck_assert_uint_eq(disk_encrypt_nonce[i], 0);
    }
    ck_assert_int_eq(mock_ctx_wiped_at_boot, 1);
}
END_TEST

/* Both slots at the same version, so the failover is not a downgrade */
START_TEST(test_update_disk_payload_iv_failure_skips_the_slot)
{
    reset_mocks();
    build_image(part_b_image, 1, 0xB2);
    mock_fail_payload_iv = 1;

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(load_buffer[0], 0xB2);
}
END_TEST

START_TEST(test_update_disk_payload_decrypt_failure_skips_the_slot)
{
    reset_mocks();
    build_image(part_b_image, 1, 0xB2);
    mock_fail_payload_decrypt = 1;

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(load_buffer[0], 0xB2);
}
END_TEST

START_TEST(test_update_disk_header_decrypt_failure_skips_the_slot)
{
    reset_mocks();
    build_image(part_b_image, 1, 0xB2);
    mock_fail_header_decrypt = 1;

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(load_buffer[0], 0xB2);
}
END_TEST

START_TEST(test_update_disk_decrypt_failures_fail_closed)
{
    reset_mocks();
    mock_fail_payload_decrypt = 1000;
    wolfBoot_start();
    ck_assert_int_eq(mock_do_boot_called, 0);
    ck_assert_int_ne(wolfBoot_panicked, 0);

    reset_mocks();
    mock_fail_header_iv = 1000;
    wolfBoot_start();
    ck_assert_int_eq(mock_do_boot_called, 0);
    ck_assert_int_ne(wolfBoot_panicked, 0);

    reset_mocks();
    mock_fail_header_decrypt = 1000;
    wolfBoot_start();
    ck_assert_int_eq(mock_do_boot_called, 0);
    ck_assert_int_ne(wolfBoot_panicked, 0);
}
END_TEST

/* The terminal "no valid partition" exit is a fatal path that never reaches
 * the pre-handoff scrub.  Force every header IV to fail so no slot can be
 * decrypted; the loader then exits there and the expanded cipher context
 * (whose round keys are the key) must already be wiped (F-20346 / F-18426). */
START_TEST(test_update_disk_wipes_cipher_context_when_no_partition_is_bootable)
{
    size_t i;

    reset_mocks();
    mock_fail_header_iv = 1000;

    wolfBoot_start();

    ck_assert_int_eq(mock_do_boot_called, 0);
    ck_assert_int_ne(wolfBoot_panicked, 0);
    for (i = 0; i < sizeof(chacha); i++) {
        ck_assert_uint_eq(((const uint8_t *)&chacha)[i], 0);
    }
}
END_TEST
#endif

START_TEST(test_update_disk_prefers_primary_partition_when_versions_equal)
{
    reset_mocks();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 7, 0xB2);

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_ptr_eq(mock_boot_address, (const uint32_t *)WOLFBOOT_LOAD_ADDRESS);
    ck_assert_int_eq(memcmp(load_buffer, part_a_image + IMAGE_HEADER_SIZE,
        TEST_PAYLOAD_SIZE), 0);
    ck_assert_int_ne(memcmp(load_buffer, part_b_image + IMAGE_HEADER_SIZE,
        TEST_PAYLOAD_SIZE), 0);
}
END_TEST

START_TEST(test_update_disk_boots_from_A_when_B_is_blank)
{
    reset_mocks();
    build_image(part_a_image, 7, 0xA1);
    memset(part_b_image, 0, sizeof(part_b_image));

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_ptr_eq(mock_boot_address, (const uint32_t *)WOLFBOOT_LOAD_ADDRESS);
    ck_assert_int_eq(memcmp(load_buffer, part_a_image + IMAGE_HEADER_SIZE,
        TEST_PAYLOAD_SIZE), 0);
}
END_TEST

START_TEST(test_update_disk_boots_from_B_when_A_is_blank)
{
    reset_mocks();
    memset(part_a_image, 0, sizeof(part_a_image));
    build_image(part_b_image, 7, 0xB2);

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_ptr_eq(mock_boot_address, (const uint32_t *)WOLFBOOT_LOAD_ADDRESS);
    ck_assert_int_eq(memcmp(load_buffer, part_b_image + IMAGE_HEADER_SIZE,
        TEST_PAYLOAD_SIZE), 0);
}
END_TEST

START_TEST(test_update_disk_marks_staged_image_not_external)
{
    reset_mocks();
    build_image(part_a_image, 7, 0xA1);
    memset(part_b_image, 0, sizeof(part_b_image));

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    /* Both verification passes must run against the RAM copy. Leaving not_ext
     * clear makes an EXT_FLASH build hash external flash instead of the image
     * just staged, so a good image fails integrity. */
    ck_assert_int_eq(mock_integrity_saw_not_ext, 1);
    ck_assert_int_eq(mock_authenticity_saw_not_ext, 1);
    /* So must the partition check, which reads the header from disk in RAM */
    ck_assert_int_eq(mock_part_matches_saw_not_ext, 1);
}
END_TEST

#ifndef UNIT_DISK_PLAIN
START_TEST(test_get_decrypted_blob_version_rejects_truncated_version_tlv)
{
    uint8_t hdr[IMAGE_HEADER_SIZE + 2];
    uint8_t *p;

    memset(hdr, 0, sizeof(hdr));
    set_u32_le(hdr, WOLFBOOT_MAGIC);

    p = hdr + IMAGE_HEADER_SIZE - 6;
    {
        uint8_t *q;

        for (q = hdr + IMAGE_HEADER_OFFSET; q < p; q += 2) {
            q[0] = 0xFF;
            if (q + 1 < p)
                q[1] = 0x00;
        }
    }
    set_u16_le(p, HDR_VERSION);
    set_u16_le(p + sizeof(uint16_t), 4);
    p[4] = 0x11;
    p[5] = 0x22;
    p[6] = 0x33;
    p[7] = 0x44;

    ck_assert_uint_eq(get_decrypted_blob_version(hdr), 0);
}
END_TEST
#endif

START_TEST(test_update_disk_highbit_version_selects_higher_partition)
{
    reset_mocks();
    build_image(part_a_image, 0x80000001U, 0xA1);
    build_image(part_b_image, 0x80000002U, 0xB2);

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_int_eq(memcmp(load_buffer, part_b_image + IMAGE_HEADER_SIZE,
        TEST_PAYLOAD_SIZE), 0);
}
END_TEST

START_TEST(test_update_disk_rejects_rollback_after_higher_image_failure)
{
#ifndef UNIT_DISK_PLAIN
    size_t i;
#endif

    reset_mocks();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 5, 0xB2);
    mock_fail_payload_part = BOOT_PART_A;

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 0);
#ifndef UNIT_DISK_PLAIN
    for (i = 0; i < ENCRYPT_KEY_SIZE; i++) {
        ck_assert_uint_eq(disk_encrypt_key[i], 0);
    }
    for (i = 0; i < ENCRYPT_NONCE_SIZE; i++) {
        ck_assert_uint_eq(disk_encrypt_nonce[i], 0);
    }
#endif
}
END_TEST

START_TEST(test_update_disk_rejects_invalid_integrity)
{
    reset_mocks();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 7, 0xB2);
    mock_verify_integrity_ret = -1;

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 0);
}
END_TEST

START_TEST(test_update_disk_rejects_invalid_signature)
{
    reset_mocks();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 7, 0xB2);
    mock_verify_authenticity_ret = -1;

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 0);
}
END_TEST

START_TEST(test_update_disk_skips_partition_mismatch)
{
    reset_mocks();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 7, 0xB2);
    mock_part_mismatch_part = BOOT_PART_A;

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_int_eq(memcmp(load_buffer, part_b_image + IMAGE_HEADER_SIZE,
        TEST_PAYLOAD_SIZE), 0);
}
END_TEST

START_TEST(test_update_disk_rejects_partition_mismatch)
{
    reset_mocks();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 7, 0xB2);
    mock_part_mismatch_part = -1; /* both slots */

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 0);
}
END_TEST

#ifdef WOLFBOOT_TPM_POLICY_NV
/* The hierarchy is locked before handoff, and the boot hook still gets the
 * decrypted header */
START_TEST(test_update_disk_policy_lock_keeps_header_for_hook)
{
    reset_mocks();

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_ge(mock_policy_lock_called, 1);
    ck_assert_int_eq(mock_tpm_deinit_called, 1);
    ck_assert_int_eq(mock_hook_boot_called, 1);
    ck_assert_uint_eq(mock_hook_boot_magic, WOLFBOOT_MAGIC);
    ck_assert_int_eq(mock_do_boot_called, 1);
}
END_TEST

/* A failed lock halts with the decrypted header already wiped */
START_TEST(test_update_disk_policy_lock_failure_halts)
{
    reset_mocks();
    mock_policy_lock_ret = -1;

    wolfBoot_start();

    ck_assert_int_ge(wolfBoot_panicked, 1);
    ck_assert_int_eq(mock_panic_hdr_wiped, 1);
}
END_TEST
#endif

#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
START_TEST(test_update_disk_records_unreadable_headers)
{
    reset_mocks();
    reset_records();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 7, 0xB2);
    mock_fail_all_reads = 1;

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    /* The mock panic returns, so the retry loop adds records after these */
    ck_assert_int_ge(mock_record_count, 3);
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_READ);
    ck_assert_uint_eq(mock_records[0].partition, 0);
    ck_assert_uint_eq(mock_records[1].cause, WOLFBOOT_FAILURE_CAUSE_READ);
    ck_assert_uint_eq(mock_records[1].partition, 1);
    ck_assert_uint_eq(mock_records[2].phase, WOLFBOOT_FAILURE_PHASE_RECOVERY);
    ck_assert_uint_eq(mock_records[2].cause, WOLFBOOT_FAILURE_CAUSE_READ);
}
END_TEST

START_TEST(test_update_disk_records_blank_headers)
{
    reset_mocks();
    reset_records();
    memset(part_a_image, 0, sizeof(part_a_image));
    memset(part_b_image, 0, sizeof(part_b_image));

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    /* Empty slots are not failures; only the final record is written */
    ck_assert_int_ge(mock_record_count, 1);
    ck_assert_uint_eq(mock_records[0].phase, WOLFBOOT_FAILURE_PHASE_RECOVERY);
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_HEADER);
}
END_TEST

START_TEST(test_update_disk_records_unreadable_slot_when_other_boots)
{
    reset_mocks();
    reset_records();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 5, 0xB2);
    mock_fail_header_part = BOOT_PART_A;

    wolfBoot_start();

    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_int_eq(mock_record_count, 1);
    ck_assert_uint_eq(mock_records[0].phase, WOLFBOOT_FAILURE_PHASE_BOOT);
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_READ);
    ck_assert_uint_eq(mock_records[0].partition, 0);
}
END_TEST

START_TEST(test_update_disk_records_corrupt_header_when_other_boots)
{
    reset_mocks();
    reset_records();
    memset(part_a_image, 0x5A, IMAGE_HEADER_SIZE);
    build_image(part_b_image, 5, 0xB2);

    wolfBoot_start();

    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_int_eq(mock_record_count, 1);
    ck_assert_uint_eq(mock_records[0].partition, 0);
#ifdef DISK_ENCRYPT
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_DECRYPT);
#else
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_HEADER);
#endif
}
END_TEST

#ifndef UNIT_DISK_PLAIN
START_TEST(test_update_disk_records_payload_decrypt_failure)
{
    reset_mocks();
    reset_records();
    build_image(part_b_image, 1, 0xB2);
    mock_fail_payload_decrypt = 1;

    wolfBoot_start();

    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(load_buffer[0], 0xB2);
    ck_assert_int_eq(mock_record_count, 1);
    ck_assert_uint_eq(mock_records[0].phase, WOLFBOOT_FAILURE_PHASE_BOOT);
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_DECRYPT);
    ck_assert_uint_eq(mock_records[0].partition, 0);
    ck_assert_uint_eq(mock_records[0].fw_version, 1);
}
END_TEST
#endif

START_TEST(test_update_disk_records_blank_slot_nothing)
{
    reset_mocks();
    reset_records();
    memset(part_a_image, 0xFF, IMAGE_HEADER_SIZE);
    build_image(part_b_image, 5, 0xB2);

    wolfBoot_start();

    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_int_eq(mock_record_count, 0);
}
END_TEST

/* A slot already recorded by the first header read is not recorded again
 * when the retry loop falls back to it */
START_TEST(test_update_disk_records_probe_failure_once)
{
    int i, a_boot = 0;

    reset_mocks();
    reset_records();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 5, 0xB2);
    mock_fail_header_part = BOOT_PART_A;
    mock_verify_authenticity_ret = -1;

    wolfBoot_start();

    for (i = 0; (i < mock_record_count) && (i < MOCK_MAX_RECORDS); i++) {
        if ((mock_records[i].phase == WOLFBOOT_FAILURE_PHASE_BOOT) &&
                (mock_records[i].partition == 0))
            a_boot++;
    }
    ck_assert_int_eq(a_boot, 1);
}
END_TEST

START_TEST(test_update_disk_records_refused_slot)
{
    reset_mocks();
    reset_records();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 7, 0xB2);
    mock_part_mismatch_part = BOOT_PART_A;

    wolfBoot_start();

    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_int_eq(mock_record_count, 1);
    ck_assert_uint_eq(mock_records[0].phase, WOLFBOOT_FAILURE_PHASE_BOOT);
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_HEADER);
    ck_assert_uint_eq(mock_records[0].partition, 0);
    ck_assert_uint_eq(mock_records[0].fw_version, 7);
}
END_TEST

START_TEST(test_update_disk_records_signature_and_recovery)
{
    int last;

    reset_mocks();
    reset_records();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 7, 0xB2);
    mock_verify_authenticity_ret = -1;

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_ge(mock_record_count, 3);
    ck_assert_int_le(mock_record_count, MOCK_MAX_RECORDS);
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_SIGNATURE);
    ck_assert_uint_eq(mock_records[0].partition, 0);
    ck_assert_uint_eq(mock_records[1].cause, WOLFBOOT_FAILURE_CAUSE_SIGNATURE);
    ck_assert_uint_eq(mock_records[1].partition, 1);
    last = mock_record_count - 1;
    ck_assert_uint_eq(mock_records[last].phase,
        WOLFBOOT_FAILURE_PHASE_RECOVERY);
    ck_assert_uint_eq(mock_records[last].cause,
        WOLFBOOT_FAILURE_CAUSE_SIGNATURE);
    /* The slot whose refusal is repeated, not the one tried next */
    ck_assert_uint_eq(mock_records[last].partition,
        mock_records[last - 1].partition);
}
END_TEST

START_TEST(test_update_disk_records_hash_failure)
{
    reset_mocks();
    reset_records();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 7, 0xB2);
    mock_verify_integrity_ret = -1;

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_ge(mock_record_count, 1);
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_HASH);
}
END_TEST

START_TEST(test_update_disk_records_refused_rollback)
{
    reset_mocks();
    reset_records();
    build_image(part_a_image, 7, 0xA1);
    build_image(part_b_image, 5, 0xB2);
    mock_fail_payload_part = BOOT_PART_A;

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_record_count, 3);
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_READ);
    ck_assert_uint_eq(mock_records[0].partition, 0);
    ck_assert_uint_eq(mock_records[0].fw_version, 7);
    ck_assert_uint_eq(mock_records[1].cause, WOLFBOOT_FAILURE_CAUSE_VERSION);
    ck_assert_uint_eq(mock_records[1].partition, 1);
    ck_assert_uint_eq(mock_records[1].fw_version, 5);
    ck_assert_uint_eq(mock_records[2].phase, WOLFBOOT_FAILURE_PHASE_RECOVERY);
    ck_assert_uint_eq(mock_records[2].cause, WOLFBOOT_FAILURE_CAUSE_VERSION);
    ck_assert_uint_eq(mock_records[2].partition, 1);
}
END_TEST

/* An empty slot tried after the other fails is still not a failure */
START_TEST(test_update_disk_records_blank_fallback_nothing)
{
    int i;

    reset_mocks();
    reset_records();
    build_image(part_a_image, 7, 0xA1);
    memset(part_b_image, 0xFF, sizeof(part_b_image));
    mock_fail_payload_part = BOOT_PART_A;

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_ge(mock_record_count, 2);
    for (i = 0; (i < mock_record_count) && (i < MOCK_MAX_RECORDS); i++) {
        ck_assert_uint_ne(mock_records[i].partition, 1);
    }
    ck_assert_uint_eq(mock_records[0].cause, WOLFBOOT_FAILURE_CAUSE_READ);
    i = mock_record_count - 1;
    ck_assert_uint_eq(mock_records[i].phase, WOLFBOOT_FAILURE_PHASE_RECOVERY);
    ck_assert_uint_eq(mock_records[i].cause, WOLFBOOT_FAILURE_CAUSE_READ);
}
END_TEST
#endif

Suite *wolfboot_suite(void)
{
    Suite *s = suite_create("wolfBoot");
    TCase *tc = tcase_create("update-disk");

#ifndef UNIT_DISK_PLAIN
    tcase_add_test(tc, test_update_disk_zeroizes_key_material_on_panic);
#endif
#ifndef UNIT_DISK_PLAIN
    tcase_add_test(tc, test_update_disk_zeroizes_key_material_before_boot);
    tcase_add_test(tc, test_update_disk_payload_iv_failure_skips_the_slot);
    tcase_add_test(tc, test_update_disk_payload_decrypt_failure_skips_the_slot);
    tcase_add_test(tc, test_update_disk_header_decrypt_failure_skips_the_slot);
    tcase_add_test(tc, test_update_disk_decrypt_failures_fail_closed);
    tcase_add_test(tc, test_update_disk_wipes_cipher_context_when_no_partition_is_bootable);
#endif
    tcase_add_test(tc, test_update_disk_prefers_primary_partition_when_versions_equal);
    tcase_add_test(tc, test_update_disk_boots_from_A_when_B_is_blank);
    tcase_add_test(tc, test_update_disk_boots_from_B_when_A_is_blank);
    tcase_add_test(tc, test_update_disk_marks_staged_image_not_external);
#ifndef UNIT_DISK_PLAIN
    tcase_add_test(tc, test_get_decrypted_blob_version_rejects_truncated_version_tlv);
#endif
    tcase_add_test(tc, test_update_disk_highbit_version_selects_higher_partition);
    tcase_add_test(tc, test_update_disk_rejects_rollback_after_higher_image_failure);
    tcase_add_test(tc, test_update_disk_rejects_invalid_integrity);
    tcase_add_test(tc, test_update_disk_rejects_invalid_signature);
    tcase_add_test(tc, test_update_disk_skips_partition_mismatch);
    tcase_add_test(tc, test_update_disk_rejects_partition_mismatch);
#ifdef WOLFBOOT_TPM_POLICY_NV
    tcase_add_test(tc, test_update_disk_policy_lock_keeps_header_for_hook);
    tcase_add_test(tc, test_update_disk_policy_lock_failure_halts);
#endif
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    tcase_add_test(tc, test_update_disk_records_refused_slot);
    tcase_add_test(tc, test_update_disk_records_signature_and_recovery);
    tcase_add_test(tc, test_update_disk_records_hash_failure);
    tcase_add_test(tc, test_update_disk_records_refused_rollback);
    tcase_add_test(tc, test_update_disk_records_blank_fallback_nothing);
    tcase_add_test(tc, test_update_disk_records_unreadable_headers);
    tcase_add_test(tc, test_update_disk_records_blank_headers);
    tcase_add_test(tc, test_update_disk_records_unreadable_slot_when_other_boots);
    tcase_add_test(tc, test_update_disk_records_corrupt_header_when_other_boots);
#ifndef UNIT_DISK_PLAIN
    tcase_add_test(tc, test_update_disk_records_payload_decrypt_failure);
#endif
    tcase_add_test(tc, test_update_disk_records_blank_slot_nothing);
    tcase_add_test(tc, test_update_disk_records_probe_failure_once);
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
