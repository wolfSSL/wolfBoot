/* unit-update-disk-fsp.c
 *
 * Unit tests for the WOLFBOOT_FSP (x86 FSP) boot path of update_disk.c:
 * the low-memory (tolum) size check must reject a slot and try the other
 * one, like every other per-slot rejection in the retry loop. Built a second
 * time with WOLFBOOT_HOOK_PAYLOAD_UNWRAP for the payload unwrap hook, a
 * third time with that and WOLFBOOT_ANTI_ROLLBACK, and a fourth time with
 * that and WOLFBOOT_PERSIST_FAILURE_STATUS.
 */

#define WOLFBOOT_UPDATE_DISK
#define WOLFBOOT_SELF_UPDATE_MONOLITHIC
#define RAM_CODE
#define WOLFBOOT_SELF_HEADER
#define IMAGE_HEADER_SIZE 512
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
#include "stage2_params.h"
#include "x86/common.h"

/* The test build has no image hash configured; take SHA-256 */
#ifndef WOLFBOOT_SHA_HDR
#define WOLFBOOT_SHA_HDR HDR_SHA256
#define WOLFBOOT_SHA_DIGEST_SIZE 32
#endif

#define TEST_PAYLOAD_SIZE 64

static uint8_t load_buffer[TEST_PAYLOAD_SIZE];
#define WOLFBOOT_LOAD_ADDRESS ((uintptr_t)load_buffer)

static uint8_t part_a_image[IMAGE_HEADER_SIZE + TEST_PAYLOAD_SIZE];
static uint8_t part_b_image[IMAGE_HEADER_SIZE + TEST_PAYLOAD_SIZE];
static int mock_do_boot_called;
/* Fail the check for the staged image whose byte 16 holds this value */
static int mock_bad_integrity = -1;
static int mock_bad_signature = -1;
static const uint32_t *mock_boot_address;
static struct stage2_parameter mock_stage2_params;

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
    dst[3] = (uint8_t)((value >> 24) & 0xFF);
}

/* fw_size may legitimately claim more than the bytes actually present in
 * the partition buffer: the low-memory check must reject such a slot
 * before the payload is read. */
static void build_image(uint8_t *image, uint32_t version, uint32_t fw_size,
    uint8_t fill)
{
    memset(image, 0, IMAGE_HEADER_SIZE + TEST_PAYLOAD_SIZE);
    set_u32_le(image, WOLFBOOT_MAGIC);
    set_u32_le(image + sizeof(uint32_t), fw_size);
    set_u16_le(image + IMAGE_HEADER_OFFSET, HDR_VERSION);
    set_u16_le(image + IMAGE_HEADER_OFFSET + sizeof(uint16_t), 4);
    set_u32_le(image + IMAGE_HEADER_OFFSET + 2 * sizeof(uint16_t), version);
    memset(image + IMAGE_HEADER_SIZE, fill, TEST_PAYLOAD_SIZE);
}

static void reset_mocks(void)
{
    memset(load_buffer, 0, sizeof(load_buffer));
    build_image(part_a_image, 7, TEST_PAYLOAD_SIZE, 0xA1);
    build_image(part_b_image, 7, TEST_PAYLOAD_SIZE, 0xB2);
    mock_do_boot_called = 0;
    mock_bad_integrity = -1;
    mock_bad_signature = -1;
    mock_boot_address = NULL;
    mock_stage2_params.cmdline = 0xffffffffU;
    /* The image must fit between load_address and tolum: exactly one
     * TEST_PAYLOAD_SIZE payload. */
    mock_stage2_params.tolum =
        (uint32_t)((uintptr_t)load_buffer + TEST_PAYLOAD_SIZE);
    wolfBoot_panicked = 0;
}

/* --- mocks ---------------------------------------------------------- */

int disk_init(int drv)
{
    (void)drv;
    return 0;
}

int disk_open(int drv)
{
    (void)drv;
    return 0;
}

void disk_close(int drv)
{
    (void)drv;
}

int disk_part_read(int drv, int part, uint64_t off, uint64_t sz, uint8_t *buf)
{
    uint8_t *image;
    uint64_t max = IMAGE_HEADER_SIZE + TEST_PAYLOAD_SIZE;

    (void)drv;
    image = (part == BOOT_PART_B) ? part_b_image : part_a_image;
    if ((off > max) || (sz > (max - off)))
        return -1;
    memcpy(buf, image + off, (size_t)sz);
    return (int)sz;
}

uint32_t wolfBoot_get_blob_version(uint8_t *blob)
{
    uint8_t *p = blob + IMAGE_HEADER_OFFSET;
    uint8_t *end = blob + IMAGE_HEADER_SIZE;
    uint16_t type;
    uint16_t len;
    uint32_t version = 0;

    while (((uintptr_t)p + 4) <= (uintptr_t)end) {
        type = (uint16_t)(p[0] | (p[1] << 8));
        if (type == 0)
            break;
        len = (uint16_t)(p[2] | (p[3] << 8));
        if (type == HDR_VERSION) {
            memcpy(&version, p + 4, sizeof(version));
            break;
        }
        p += 4 + len;
    }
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
    if (img->fw_size > 16 && img->fw_base[16] == mock_bad_integrity)
        return -1;
    img->sha_ok = 1;
    return 0;
}

int wolfBoot_verify_authenticity(struct wolfBoot_image* img)
{
    if (img->fw_size > 16 && img->fw_base[16] == mock_bad_signature)
        return -1;
    img->signature_ok = 1;
    return 0;
}

int wolfBoot_image_part_matches(struct wolfBoot_image* img)
{
    (void)img;
    return 0;
}

/* Walks the TLVs of a test header, as the real one does */
uint16_t wolfBoot_find_header(uint8_t *haystack, uint16_t type, uint8_t **ptr)
{
    uint8_t *p = haystack;
    uint8_t *end = haystack - IMAGE_HEADER_OFFSET + IMAGE_HEADER_SIZE;
    uint16_t t, l;

    *ptr = NULL;
    while (end - p >= 4) {
        t = (uint16_t)(p[0] | (p[1] << 8));
        l = (uint16_t)(p[2] | (p[3] << 8));
        if (t == 0 || l > end - p - 4)
            break;
        if (t == type) {
            *ptr = p + 4;
            return l;
        }
        p += 4 + l;
    }
    return 0;
}

/* Appends a TLV after the last one in a test header */
static void add_tlv(uint8_t *image, uint16_t type, uint16_t len,
    const uint8_t *val)
{
    uint8_t *p = image + IMAGE_HEADER_OFFSET;

    while ((p[0] | (p[1] << 8)) != 0)
        p += 4 + (p[2] | (p[3] << 8));
    set_u16_le(p, type);
    set_u16_le(p + 2, len);
    memcpy(p + 4, val, len);
}

static void add_digest(uint8_t *image)
{
    uint8_t digest[WOLFBOOT_SHA_DIGEST_SIZE];

    memset(digest, 0x5A, sizeof(digest));
    add_tlv(image, WOLFBOOT_SHA_HDR, sizeof(digest), digest);
}

static void add_cmdline(uint8_t *image, const char *cmdline)
{
    add_tlv(image, HDR_CMDLINE, (uint16_t)strlen(cmdline),
        (const uint8_t *)cmdline);
}

int wolfBoot_get_dts_size(void *dts_addr, uint32_t capacity)
{
    (void)capacity;
    (void)dts_addr;
    return -1;
}

struct stage2_parameter *stage2_get_parameters(void)
{
    return &mock_stage2_params;
}

void x86_log_memory_load(uint32_t start, uint32_t end, const char *name)
{
    (void)start;
    (void)end;
    (void)name;
}

void hal_prepare_boot(void)
{
}

int hal_flash_protect(haladdr_t address, int len)
{
    (void)address;
    (void)len;
    return 0;
}

void do_boot(const uint32_t *address)
{
    mock_do_boot_called++;
    mock_boot_address = address;
}

#include "update_disk.c"

#ifdef WOLFBOOT_ANTI_ROLLBACK
static int mock_on_boot_calls;
static uint32_t mock_on_boot_version;

void boot_state_on_boot(uint32_t booted_version)
{
    mock_on_boot_calls++;
    mock_on_boot_version = booted_version;
}

void boot_state_lock(void)
{
}

void boot_state_on_failure(uint32_t fail_code)
{
    (void)fail_code;
}
#endif

#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
#define MOCK_MAX_RECORDS 16
static uint8_t mock_record_part[MOCK_MAX_RECORDS];
static uint8_t mock_record_cause[MOCK_MAX_RECORDS];
static int mock_record_count;

int wolfBoot_record_failure(uint8_t phase, uint8_t cause, uint8_t partition,
    uint32_t fw_version)
{
    (void)phase;
    (void)fw_version;
    if (mock_record_count < MOCK_MAX_RECORDS) {
        mock_record_part[mock_record_count] = partition;
        mock_record_cause[mock_record_count] = cause;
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

#ifdef WOLFBOOT_HOOK_PAYLOAD_UNWRAP
int example_payload_unwrap(const uint8_t *img, uint32_t img_sz,
    uint32_t *off, uint32_t *sz);
#define wolfBoot_hook_payload_unwrap example_payload_unwrap
#include "../x86_fsp/payload_container/payload_unwrap_hook.c"
#undef wolfBoot_hook_payload_unwrap

/* Without a test mode set the hook passes the payload through whole, so
 * the tests above run unchanged in this build. */
enum { HOOK_PASSTHROUGH, HOOK_EXAMPLE, HOOK_FIXED };
static int hook_mode;
static int hook_ret;
static uint32_t hook_off;
static uint32_t hook_sz;
static int hook_calls;
static uint8_t hook_last_fill;

int wolfBoot_hook_payload_unwrap(const uint8_t *img, uint32_t img_sz,
    uint32_t *off, uint32_t *sz)
{
    hook_calls++;
    if (img_sz > 16)
        hook_last_fill = img[16];
    if (hook_mode == HOOK_EXAMPLE)
        return example_payload_unwrap(img, img_sz, off, sz);
    if (hook_mode == HOOK_FIXED) {
        *off = hook_off;
        *sz = hook_sz;
        return hook_ret;
    }
    *off = 0;
    *sz = img_sz;
    return 0;
}

static void reset_hook(int mode)
{
    hook_mode = mode;
    hook_ret = 0;
    hook_off = 0;
    hook_sz = 0;
    hook_calls = 0;
    hook_last_fill = 0;
}

/* Example container (see wrap_payload.py) holding `len` bytes of `fill` */
static void build_container(uint8_t *image, uint32_t version,
    const char *magic, uint16_t hdr_size, uint32_t len, uint8_t fill)
{
    uint8_t *c;

    build_image(image, version, TEST_PAYLOAD_SIZE, 0xEE);
    c = image + IMAGE_HEADER_SIZE;
    memset(c, 0, hdr_size);
    memcpy(c, magic, 4);
    set_u16_le(c + 4, 1);
    set_u16_le(c + 6, hdr_size);
    set_u32_le(c + 8, len);
    set_u32_le(c + 12, 1);
    /* a length past the slot is only declared, never written */
    if (len > TEST_PAYLOAD_SIZE - hdr_size)
        len = TEST_PAYLOAD_SIZE - hdr_size;
    memset(c + hdr_size, fill, len);
}
#endif /* WOLFBOOT_HOOK_PAYLOAD_UNWRAP */

/* --- tests ---------------------------------------------------------- */

START_TEST(test_fsp_oversized_slot_falls_back_to_other_slot)
{
    /* Slot A declares a payload that does not fit in low memory; slot B
     * holds a good image. Boot must continue with B instead of aborting. */
    reset_mocks();
    build_image(part_a_image, 7, TEST_PAYLOAD_SIZE * 2, 0xA1);
    build_image(part_b_image, 7, TEST_PAYLOAD_SIZE, 0xB2);

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_ptr_eq(mock_boot_address, (const uint32_t *)WOLFBOOT_LOAD_ADDRESS);
    ck_assert_int_eq(memcmp(load_buffer, part_b_image + IMAGE_HEADER_SIZE,
        TEST_PAYLOAD_SIZE), 0);
}
END_TEST

START_TEST(test_fsp_both_slots_oversized_panics)
{
    /* Neither slot fits: the retry loop must exhaust and panic. */
    reset_mocks();
    build_image(part_a_image, 7, TEST_PAYLOAD_SIZE * 2, 0xA1);
    build_image(part_b_image, 7, TEST_PAYLOAD_SIZE * 2, 0xB2);

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 0);
}
END_TEST

START_TEST(test_fsp_inverted_tolum_rejects_both_slots)
{
    /* tolum below the load address inverts the low-memory limit. The
     * limit must fail closed (no slot may load), not wrap into a
     * near-2^32 limit that accepts any image. */
    reset_mocks();
    mock_stage2_params.tolum =
        (uint32_t)((uintptr_t)load_buffer - 1);

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 0);
}
END_TEST

START_TEST(test_fsp_fitting_slot_boots)
{
    /* Both slots fit and versions are equal: primary (A) boots. */
    reset_mocks();

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_ptr_eq(mock_boot_address, (const uint32_t *)WOLFBOOT_LOAD_ADDRESS);
    ck_assert_int_eq(memcmp(load_buffer, part_a_image + IMAGE_HEADER_SIZE,
        TEST_PAYLOAD_SIZE), 0);
}
END_TEST

START_TEST(test_fsp_signed_cmdline_is_passed_on)
{
    /* A signed HDR_CMDLINE reaches the payload loader; without one the
     * loader is told there is none. */
    reset_mocks();
    add_cmdline(part_a_image, "console=ttyS4,115200 root=/dev/sda2");
    add_digest(part_a_image);
    wolfBoot_start();
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_ne(mock_stage2_params.cmdline, 0);

    reset_mocks();
    add_digest(part_a_image);
    wolfBoot_start();
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(mock_stage2_params.cmdline, 0);
}
END_TEST

START_TEST(test_fsp_signed_cmdline_too_long_is_ignored)
{
    static char long_cmdline[WOLFBOOT_CMDLINE_MAX + 1];

    reset_mocks();
    memset(long_cmdline, 'a', sizeof(long_cmdline) - 1);
    long_cmdline[sizeof(long_cmdline) - 1] = '\0';
    add_cmdline(part_a_image, long_cmdline);
    add_digest(part_a_image);
    wolfBoot_start();
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(mock_stage2_params.cmdline, 0);
}
END_TEST

START_TEST(test_fsp_cmdline_after_the_digest_is_ignored)
{
    /* Only the header before the digest TLV is signed, so a command line
     * appended after it must not reach the kernel */
    reset_mocks();
    add_digest(part_a_image);
    add_cmdline(part_a_image, "init=/bin/sh");
    wolfBoot_start();
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(mock_stage2_params.cmdline, 0);

    /* nor one in a header with no digest TLV at all */
    reset_mocks();
    add_cmdline(part_a_image, "init=/bin/sh");
    wolfBoot_start();
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(mock_stage2_params.cmdline, 0);
}
END_TEST

#ifdef WOLFBOOT_HOOK_PAYLOAD_UNWRAP
START_TEST(test_unwrap_container_boots_inner_image)
{
    uint8_t expect[40];

    reset_mocks();
    reset_hook(HOOK_EXAMPLE);
    build_container(part_a_image, 7, "WPCT", 22, sizeof(expect), 0x3C);
    build_container(part_b_image, 7, "WPCT", 22, sizeof(expect), 0x4D);
    memset(expect, 0x3C, sizeof(expect));

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_ptr_eq(mock_boot_address, (const uint32_t *)WOLFBOOT_LOAD_ADDRESS);
    ck_assert_int_eq(memcmp(load_buffer, expect, sizeof(expect)), 0);
    ck_assert_uint_eq(mock_stage2_params.payload_size, sizeof(expect));
}
END_TEST

START_TEST(test_unwrap_rejected_slot_falls_back_to_other_slot)
{
    uint8_t expect[32];

    /* The slot tried first holds a signed container the hook refuses:
     * the other one boots instead of the boot stopping. As for a bad
     * signature, the fallback is never to a lower version. */
    reset_mocks();
    reset_hook(HOOK_EXAMPLE);
    build_container(part_a_image, 7, "XPCT", 16, sizeof(expect), 0x3C);
    build_container(part_b_image, 7, "WPCT", 16, sizeof(expect), 0x4D);
    memset(expect, 0x4D, sizeof(expect));

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_int_ge(hook_calls, 2);
    ck_assert_int_eq(memcmp(load_buffer, expect, sizeof(expect)), 0);
    ck_assert_uint_eq(mock_stage2_params.payload_size, sizeof(expect));
}
END_TEST

#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
/* A container the hook refuses is recorded against its slot */
START_TEST(test_unwrap_rejected_slot_is_recorded)
{
    reset_mocks();
    reset_hook(HOOK_EXAMPLE);
    mock_record_count = 0;
    build_container(part_a_image, 7, "XPCT", 16, 32, 0x3C);
    build_container(part_b_image, 7, "WPCT", 16, 32, 0x4D);

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_int_eq(mock_record_count, 1);
    ck_assert_uint_eq(mock_record_part[0], BOOT_PART_A);
    ck_assert_uint_eq(mock_record_cause[0], WOLFBOOT_FAILURE_CAUSE_HEADER);
}
END_TEST
#endif

/* Containers in both slots are valid; slot A, tried first, fails the given
 * check. The hook must only ever see slot B. */
static void unwrap_unverified_slot_never_reaches_hook(int *bad)
{
    reset_mocks();
    reset_hook(HOOK_EXAMPLE);
    build_container(part_a_image, 7, "WPCT", 16, 32, 0x3C);
    build_container(part_b_image, 7, "WPCT", 16, 32, 0x4D);
    *bad = 0x3C;

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_int_eq(hook_calls, 1);
    ck_assert_uint_eq(hook_last_fill, 0x4D);
    ck_assert_uint_eq(load_buffer[0], 0x4D);
}

START_TEST(test_unwrap_hook_skips_slot_failing_integrity)
{
    unwrap_unverified_slot_never_reaches_hook(&mock_bad_integrity);
}
END_TEST

START_TEST(test_unwrap_hook_skips_slot_failing_signature)
{
    unwrap_unverified_slot_never_reaches_hook(&mock_bad_signature);
}
END_TEST

#ifdef WOLFBOOT_ANTI_ROLLBACK
START_TEST(test_unwrap_rejected_container_not_recorded)
{
    /* The newer slot's signed container is refused; the older one boots
     * (ALLOW_DOWNGRADE) and only its version reaches the anti-rollback
     * state. */
    reset_mocks();
    reset_hook(HOOK_EXAMPLE);
    mock_on_boot_calls = 0;
    mock_on_boot_version = 0;
    build_container(part_a_image, 8, "XPCT", 16, 32, 0x3C);
    build_container(part_b_image, 7, "WPCT", 16, 32, 0x4D);

    wolfBoot_start();

    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(load_buffer[0], 0x4D);
    ck_assert_int_eq(mock_on_boot_calls, 1);
    ck_assert_uint_eq(mock_on_boot_version, 7);
}
END_TEST
#endif

START_TEST(test_unwrap_both_slots_rejected_panics)
{
    reset_mocks();
    reset_hook(HOOK_EXAMPLE);
    build_container(part_a_image, 7, "XPCT", 16, 32, 0x3C);
    build_container(part_b_image, 7, "WPCT", 16, TEST_PAYLOAD_SIZE, 0x4D);

    wolfBoot_start();

    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 0);
}
END_TEST

START_TEST(test_unwrap_out_of_range_is_rejected)
{
    static const uint32_t cases[][2] = {
        { 0, 0 },                               /* empty */
        { 16, 0 },                              /* empty at an offset */
        { 0, TEST_PAYLOAD_SIZE + 1 },           /* past the end */
        { TEST_PAYLOAD_SIZE - 15, 16 },         /* past the end, offset */
        { TEST_PAYLOAD_SIZE + 1, 1 },           /* offset past the end */
        { 0xFFFFFFF0U, 0x20 },                  /* off + sz wraps */
        { 16, 0xFFFFFFFFU },                    /* sz wraps */
    };
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        reset_mocks();
        reset_hook(HOOK_FIXED);
        hook_off = cases[i][0];
        hook_sz = cases[i][1];
        wolfBoot_start();
        ck_assert_msg(wolfBoot_panicked > 0, "case %u booted", (unsigned)i);
        ck_assert_int_eq(mock_do_boot_called, 0);
    }

    reset_mocks();
    reset_hook(HOOK_FIXED);
    hook_ret = -1;
    hook_sz = TEST_PAYLOAD_SIZE;
    wolfBoot_start();
    ck_assert_int_gt(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 0);

    /* the whole payload, exactly */
    reset_mocks();
    reset_hook(HOOK_FIXED);
    hook_sz = TEST_PAYLOAD_SIZE;
    wolfBoot_start();
    ck_assert_int_eq(wolfBoot_panicked, 0);
    ck_assert_int_eq(mock_do_boot_called, 1);
    ck_assert_uint_eq(mock_stage2_params.payload_size, TEST_PAYLOAD_SIZE);
}
END_TEST

START_TEST(test_unwrap_example_parser_rejects_bad_headers)
{
    uint8_t img[TEST_PAYLOAD_SIZE];
    uint32_t off;
    uint32_t sz;

    memset(img, 0, sizeof(img));
    memcpy(img, "WPCT", 4);
    set_u16_le(img + 4, 1);
    set_u16_le(img + 6, 16);
    set_u32_le(img + 8, sizeof(img) - 16);
    ck_assert_int_eq(example_payload_unwrap(img, sizeof(img), &off, &sz), 0);
    ck_assert_uint_eq(off, 16);
    ck_assert_uint_eq(sz, sizeof(img) - 16);

    set_u32_le(img + 8, sizeof(img) - 15);
    ck_assert_int_ne(example_payload_unwrap(img, sizeof(img), &off, &sz), 0);
    set_u32_le(img + 8, 0xFFFFFFFFU);
    ck_assert_int_ne(example_payload_unwrap(img, sizeof(img), &off, &sz), 0);
    set_u32_le(img + 8, 8);
    set_u16_le(img + 6, 15);
    ck_assert_int_ne(example_payload_unwrap(img, sizeof(img), &off, &sz), 0);
    set_u16_le(img + 6, sizeof(img) + 1);
    ck_assert_int_ne(example_payload_unwrap(img, sizeof(img), &off, &sz), 0);
    set_u16_le(img + 6, 16);
    set_u16_le(img + 4, 2);
    ck_assert_int_ne(example_payload_unwrap(img, sizeof(img), &off, &sz), 0);
    set_u16_le(img + 4, 1);
    ck_assert_int_ne(example_payload_unwrap(img, 15, &off, &sz), 0);
    ck_assert_int_ne(example_payload_unwrap(NULL, sizeof(img), &off, &sz), 0);
}
END_TEST
#endif /* WOLFBOOT_HOOK_PAYLOAD_UNWRAP */

Suite *wolfboot_suite(void)
{
    Suite *s = suite_create("wolfBoot");
    TCase *tc = tcase_create("update-disk-fsp");

    tcase_add_test(tc, test_fsp_oversized_slot_falls_back_to_other_slot);
    tcase_add_test(tc, test_fsp_both_slots_oversized_panics);
    tcase_add_test(tc, test_fsp_inverted_tolum_rejects_both_slots);
    tcase_add_test(tc, test_fsp_fitting_slot_boots);
    tcase_add_test(tc, test_fsp_signed_cmdline_is_passed_on);
    tcase_add_test(tc, test_fsp_signed_cmdline_too_long_is_ignored);
    tcase_add_test(tc, test_fsp_cmdline_after_the_digest_is_ignored);
#ifdef WOLFBOOT_HOOK_PAYLOAD_UNWRAP
    tcase_add_test(tc, test_unwrap_container_boots_inner_image);
    tcase_add_test(tc, test_unwrap_rejected_slot_falls_back_to_other_slot);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    tcase_add_test(tc, test_unwrap_rejected_slot_is_recorded);
#endif
    tcase_add_test(tc, test_unwrap_hook_skips_slot_failing_integrity);
    tcase_add_test(tc, test_unwrap_hook_skips_slot_failing_signature);
#ifdef WOLFBOOT_ANTI_ROLLBACK
    tcase_add_test(tc, test_unwrap_rejected_container_not_recorded);
#endif
    tcase_add_test(tc, test_unwrap_both_slots_rejected_panics);
    tcase_add_test(tc, test_unwrap_out_of_range_is_rejected);
    tcase_add_test(tc, test_unwrap_example_parser_rejects_bad_headers);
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
