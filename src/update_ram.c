/* update_ram.c
 *
 * Implementation for RAM based updater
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

#include "image.h"
#include "loader.h"
#include "hal.h"
#include "hooks.h"
#include "spi_flash.h"
#include "printf.h"
#include "wolfboot/wolfboot.h"
#include <string.h>
#include "encrypt.h"

#ifdef WOLFBOOT_UBOOT_LEGACY
#include "gpt.h" /* gpt_crc32_* helpers (reflected CRC-32, poly 0xEDB88320) */
#endif

#ifdef WOLFBOOT_TPM
#include "tpm.h"
#endif
#ifdef WOLFBOOT_ELF
#include "elf.h"
#endif
#if defined(WOLFBOOT_ZYNQMP_FSBL) && defined(MMU)
#include "../hal/zynqmp_atf.h"
#endif
#ifdef WOLFBOOT_VERSAL2_EL3
#ifndef MMU
#error "VERSAL2_EL3=1 requires MMU"
#endif
#include "../hal/versal2_el3.h"
#include "aarch64_arch.h"
#endif
/* wolfBoot at EL3 loads BL31 from the FIT ("atf") and hands off to it. */
#if (defined(WOLFBOOT_ZYNQMP_FSBL) && defined(MMU)) || \
    defined(WOLFBOOT_VERSAL2_EL3)
#define WOLFBOOT_EL3_BL31_HANDOFF
#endif

/* Direct BL33 entry passes no DTB. A boot hook may still consume one. */
#if !defined(WOLFBOOT_VERSAL2_EL3) || defined(VERSAL2_EL2_RESUME) || \
    defined(WOLFBOOT_HOOK_PREBOOT) || defined(WOLFBOOT_HOOK_BOOT)
#define WOLFBOOT_RAW_DTB_FALLBACK
#endif

extern void hal_flash_dualbank_swap(void);
/* DTS helpers declared in include/image.h under (MMU || WOLFBOOT_FDT). */

extern uint32_t kernel_load_addr;
extern uint32_t dts_load_addr;

#if (defined(__WOLFBOOT) && defined(WOLFBOOT_LOAD_ADDRESS)) || \
    defined(WOLFBOOT_VERSAL2_EL3)
extern uint8_t _end[];  /* linker symbol: end of wolfBoot */
#endif

#if ((defined(EXT_FLASH) && defined(NO_XIP)) || \
    (defined(EXT_ENCRYPTED) && defined(MMU))) && \
    !defined(WOLFBOOT_NO_RAMBOOT)
    /* Load firmware to RAM on boot (single flash read) */
    #undef  WOLFBOOT_USE_RAMBOOT
    #define WOLFBOOT_USE_RAMBOOT
#endif

#if defined(WOLFBOOT_CONFIRMED_IMAGE_POLICY) && \
    !defined(WOLFBOOT_SKIP_BOOT_VERIFY) && \
    defined(HAVE_PARTITION_TRAILERS) && defined(WOLFBOOT_DUALBOOT) && \
    defined(WOLFBOOT_FIXED_PARTITIONS)
    #define RAM_COMMIT_CONFIRMED
#endif
/* Without a partition state no RAM-booted image is ever confirmed, so the
 * floor and the mask would be checked but never written */
#if defined(WOLFBOOT_CONFIRMED_IMAGE_POLICY) && \
    !defined(WOLFBOOT_SKIP_BOOT_VERIFY) && !defined(HAVE_PARTITION_TRAILERS)
#error "KEY_REVOCATION and SECURITY_VERSION on RAM boot need partition trailers (WOLFBOOT_FIXED_PARTITIONS or CUSTOM_PARTITION_TRAILER)"
#endif
/* The pass that commits the confirmed image's policy before a newer
 * candidate is verified addresses fixed partitions */
#if defined(WOLFBOOT_CONFIRMED_IMAGE_POLICY) && \
    !defined(WOLFBOOT_SKIP_BOOT_VERIFY) && defined(WOLFBOOT_DUALBOOT) && \
    !defined(WOLFBOOT_FIXED_PARTITIONS)
#error "KEY_REVOCATION and SECURITY_VERSION with RAM dual boot need WOLFBOOT_FIXED_PARTITIONS"
#endif

#if defined(WOLFBOOT_DUALBOOT) && defined(WOLFBOOT_FIXED_PARTITIONS)
/* Slot the verified image was taken from, for the booted image to confirm. */
static int ramboot_part = -1;

int wolfBoot_ramboot_part(void)
{
    return ramboot_part;
}
#endif

#ifdef WOLFBOOT_USE_RAMBOOT

/* Function to load image from flash to ram */
int wolfBoot_ramboot(struct wolfBoot_image *img, uint8_t *src, uint8_t *dst)
{
    uint32_t img_size;
    uint32_t version;
    BENCHMARK_DECLARE();
#if defined(EXT_FLASH) && defined(NO_XIP)
    int ret;
#endif

    /* read header into RAM */
    wolfBoot_printf("Loading header %d bytes from %p to %p\n",
        IMAGE_HEADER_SIZE, src, dst);
#if defined(EXT_FLASH) && defined(NO_XIP)
    ret = ext_flash_read((uintptr_t)src, dst, IMAGE_HEADER_SIZE);
    if (ret != IMAGE_HEADER_SIZE){
        wolfBoot_printf("Error reading header at %p\n", src);
        return -1;
    }
#else
    memcpy(dst, src, IMAGE_HEADER_SIZE);
#endif

    /* check for valid header and version */
    version = wolfBoot_get_blob_version((uint8_t*)dst);
    if (version == 0) {
        wolfBoot_printf("No valid image found at %p\n", src);
        return -1;
    }

    /* determine size of partition */
    img_size = wolfBoot_image_size((uint8_t*)dst);
#if !defined(WOLFBOOT_FIXED_PARTITIONS) && !defined(WOLFBOOT_RAMBOOT_MAX_SIZE)
#  error "WOLFBOOT_FIXED_PARTITIONS or WOLFBOOT_RAMBOOT_MAX_SIZE required to bound the RAM load"
#endif
    /* Bound the UNAUTHENTICATED image length before it drives the copy into the
     * RAM load region: the image is loaded to RAM before its signature is
     * verified, so this length (read from the not-yet-authenticated header) is
     * attacker-influenceable and must be range checked first. When both are
     * configured, WOLFBOOT_RAMBOOT_MAX_SIZE takes precedence: it is the explicit
     * cap on the RAM load region and may be tighter than the partition size. */
#if defined(WOLFBOOT_RAMBOOT_MAX_SIZE)
    if (img_size > WOLFBOOT_RAMBOOT_MAX_SIZE) {
        wolfBoot_printf("Invalid image size %u at %p\n", img_size, src);
        return -1;
    }
#elif defined(WOLFBOOT_FIXED_PARTITIONS)
    if (WOLFBOOT_PARTITION_SIZE <= IMAGE_HEADER_SIZE ||
            img_size > (uint32_t)(WOLFBOOT_PARTITION_SIZE - IMAGE_HEADER_SIZE)) {
        wolfBoot_printf("Invalid image size %u at %p\n", img_size, src);
        return -1;
    }
#endif

#if defined(__WOLFBOOT) && defined(WOLFBOOT_LOAD_ADDRESS)
    /* Overlap check: the image destination must not overwrite wolfBoot's own
     * code/data/bss (ends at _end). The image occupies [dst, dst+header+size]. */
    {
        uintptr_t wb_hi  = (uintptr_t)_end;
        uintptr_t img_lo = (uintptr_t)dst;
        uintptr_t img_hi = img_lo + (uintptr_t)IMAGE_HEADER_SIZE +
                           (uintptr_t)img_size;
#if defined(WOLFBOOT_ORIGIN)
        /* wolfBoot spans [WOLFBOOT_ORIGIN, _end]; range-intersect so it holds
         * whether wolfBoot is below or above the image -- e.g. ZynqMP FSBL runs
         * from high OCM while the image loads to low DDR, where the plain
         * "dst < _end" test gave a false positive. */
        uintptr_t wb_lo = (uintptr_t)(WOLFBOOT_ORIGIN);
#else
        /* Without WOLFBOOT_ORIGIN, wb_lo=0 keeps the original low-addr guard. */
        uintptr_t wb_lo = 0;
#endif
        if (ramboot_region_overlap(img_lo, img_hi, wb_lo, wb_hi)) {
            wolfBoot_printf("Error: image %p-%p overlaps wolfBoot %p-%p\n",
                (void*)img_lo, (void*)img_hi, (void*)wb_lo, (void*)wb_hi);
            return -1;
        }
    }
#endif

    /* Read the entire image into RAM */
    wolfBoot_printf("Loading image %d bytes from %p to %p...",
        img_size, src + IMAGE_HEADER_SIZE, dst + IMAGE_HEADER_SIZE);
    BENCHMARK_START();
#if defined(EXT_FLASH) && defined(NO_XIP)
    ret = ext_flash_read((uintptr_t)src + IMAGE_HEADER_SIZE,
                                    dst + IMAGE_HEADER_SIZE, img_size);
    /* Backends return the number of bytes read: a positive short read
     * leaves a truncated image in the RAM load region, so require the
     * full size. Check the signed error range before the unsigned
     * comparison. */
    if (ret < 0 || (uint32_t)ret != img_size) {
        wolfBoot_printf("Error reading image at %p (ret %d)\n", src, ret);
        return -1;
    }
#else
    memcpy(dst + IMAGE_HEADER_SIZE, src + IMAGE_HEADER_SIZE, img_size);
#endif
    BENCHMARK_END("done");

    /* mark image as no longer external */
    img->not_ext = 1;

    return 0; /* success */
}
#endif /* WOLFBOOT_USE_RAMBOOT */

#ifdef WOLFBOOT_UBOOT_LEGACY
/* Validate a 64-byte U-Boot legacy image header (image_header_t).
 *
 * Layout (all multi-byte fields stored big-endian on flash):
 *   0x00  4   ih_magic   0x27051956
 *   0x04  4   ih_hcrc    CRC32 of header with hcrc treated as 0
 *   0x08  4   ih_time    timestamp
 *   0x0C  4   ih_size    payload size (excl. header)
 *   0x10  4   ih_load    load address
 *   0x14  4   ih_ep      entry point
 *   0x18  4   ih_dcrc    data CRC32 (validated by wolfBoot signature)
 *   0x1C  1   ih_os
 *   0x1D  1   ih_arch
 *   0x1E  1   ih_type
 *   0x1F  1   ih_comp
 *   0x20 32   ih_name
 *
 * Magic alone is a ~1-in-2^32 collision for random data, so we also
 * validate the header CRC32 (~2^-32) and the payload size, dropping the
 * joint false-positive probability to roughly 2^-64. This matches
 * U-Boot's own mkimage/bootm validation. */

/* Read a 32-bit big-endian uImage header field from a (possibly
 * unaligned) location and return it in host byte order. Done locally
 * rather than via fdt32_to_cpu() so WOLFBOOT_UBOOT_LEGACY does not
 * require src/fdt.c to be linked -- some targets enable uImage support
 * without the FDT/MMU code (e.g. zynq7000 when MMU != 1). The memcpy
 * also avoids an unaligned 32-bit load on architectures that fault. */
static uint32_t uboot_read_be32(const uint8_t *p)
{
    uint32_t x;
    memcpy(&x, p, sizeof(x));
#ifdef BIG_ENDIAN_ORDER
    return x;
#else
    return ((x & 0xFF000000U) >> 24) |
           ((x & 0x00FF0000U) >>  8) |
           ((x & 0x0000FF00U) <<  8) |
           ((x & 0x000000FFU) << 24);
#endif
}

static int uboot_legacy_header_valid(const uint8_t *hdr, uint32_t total)
{
    struct gpt_crc32_ctx ctx;
    uint8_t scratch[UBOOT_IMG_HDR_SZ];
    uint32_t magic;
    uint32_t hcrc;
    uint32_t size;
    uint32_t crc;

    if (hdr == NULL)
        return 0;
    if (total < UBOOT_IMG_HDR_SZ)
        return 0;

    /* ih_magic is stored big-endian on flash; UBOOT_IMG_HDR_MAGIC is
     * defined as the host-order word matching that BE encoding (see
     * include/image.h -- different on LE vs BE hosts). */
    memcpy(&magic, hdr + 0x00, sizeof(magic));
    if (magic != UBOOT_IMG_HDR_MAGIC)
        return 0;

    /* ih_size: big-endian payload length. uboot_read_be32 converts to
     * host order (no-op on a BE host, byte-swap on LE). Reject zero
     * and anything that would overrun the signed image. */
    size = uboot_read_be32(hdr + 0x0C);
    if (size == 0)
        return 0;
    if (size > (total - UBOOT_IMG_HDR_SZ))
        return 0;

    /* ih_hcrc: CRC32 of the header with the hcrc field treated as zero.
     * Read (and convert from big-endian) before zeroing the field. */
    memcpy(scratch, hdr, UBOOT_IMG_HDR_SZ);
    hcrc = uboot_read_be32(scratch + 0x04);
    memset(scratch + 0x04, 0, sizeof(hcrc));
    gpt_crc32_init(&ctx);
    gpt_crc32_update(&ctx, scratch, UBOOT_IMG_HDR_SZ);
    crc = gpt_crc32_final(&ctx);
    if (hcrc != crc)
        return 0;

    return 1;
}
#endif /* WOLFBOOT_UBOOT_LEGACY */

#if defined(MMU) || defined(WOLFBOOT_FDT)
/* File scope so wolfBoot_get_dts_address() can hand it to a hook; exactly
 * one update strategy object is linked per build. */
static void* wolfboot_dts_addr = NULL;

void* wolfBoot_get_dts_address(void)
{
    return wolfboot_dts_addr;
}
#endif

static void ram_boot_clear_crypto(void)
{
#ifdef ENCRYPT_PKCS11
    pkcs11_crypto_deinit();
#endif
#ifdef EXT_ENCRYPTED
    wolfBoot_encrypt_deinit();
#endif
}

static void ram_boot_panic(void)
{
    ram_boot_clear_crypto();
    wolfBoot_panic();
}

void RAMFUNCTION wolfBoot_start(void)
{
    int active = -1, ret = 0;
    /* Candidates already tried this boot; a failed RAM image cannot be
     * erased to invalidate it like the flash path does. */
    int tried_boot = 0, tried_update = 0;
#ifdef RAM_COMMIT_CONFIRMED
    /* Confirmed partition whose policy is applied before a fresh update in
     * the other partition is verified, and that update partition. */
    int commit_part = -1, trial_part = -1;
    uint8_t trial_state = 0, other_state = 0;
#endif
    struct wolfBoot_image os_image;
    BENCHMARK_DECLARE();
#ifdef WOLFBOOT_UBOOT_LEGACY
    uint8_t *image_ptr;
    /* uImage ih_ep, kept only when the entry point differs from the load
     * address (see the do_boot() entry override below). */
    uint32_t *uboot_entry = NULL;
    /* Set when a later stage (ELF/FIT) re-derives the load address and so
     * supplies its own entry point, which then wins over ih_ep. */
    int stage_entry_override = 0;
#endif
    uint32_t *load_address = NULL;
    uint32_t *source_address = NULL;
#ifdef HAVE_PARTITION_TRAILERS
    uint8_t p_state;
#endif
#if defined(MMU) || defined(WOLFBOOT_FDT)
    /* Passed to the 2-arg do_boot() below; NULL when there is no DTS (e.g.
     * WOLFBOOT_FDT without MMU, booting a non-FIT image -> no fixup). */
    uint8_t *dts_addr = NULL;
#endif
#if defined(MMU) || defined(WOLFBOOT_FDT)
#if !defined(WOLFBOOT_VERSAL2_EL3) || defined(WOLFBOOT_RAW_DTB_FALLBACK)
    uint32_t dts_size = 0;
#endif
    /* Validated view of the FIT staged at load_address. */
    fdt_ctx  fit_ctx;
#if defined(WOLFBOOT_FIT_RAMDISK) && !defined(WOLFBOOT_VERSAL2_EL3)
    /* FIT ramdisk node, set once the FIT parses. The initrd fixup is
     * deferred until dts_addr is final. */
    const char *fit_ramdisk = NULL;
#endif
#ifdef WOLFBOOT_RAW_DTB_FALLBACK
    /* HDR_DEVICE_TREE_DIGEST snapshot, taken before the raw DTB is loaded. */
    uint8_t  dts_digest[WOLFBOOT_SHA_DIGEST_SIZE];
    uint8_t *dts_tlv = NULL;
    uint16_t dts_tlv_len = 0;
    int      dts_digest_present = 0; /* 0 absent, 1 valid, -1 malformed */
#if defined(EXT_FLASH) && defined(WOLFBOOT_DTS_BOOT_ADDRESS)
    /* FDT header peek (fdt_peek_size needs >= 40 bytes, 4-byte aligned) */
    uint8_t  dts_hdr[64] __attribute__((aligned(4)));
#endif
#endif /* WOLFBOOT_RAW_DTB_FALLBACK */
#endif
#ifdef WOLFBOOT_EL3_BL31_HANDOFF
    /* When wolfBoot is the FSBL, the boot FIT carries an "atf" (BL31)
     * sub-image. If present, hand off to BL31 instead of jumping to the
     * kernel directly. */
    uintptr_t bl31_entry = 0;
#ifdef WOLFBOOT_VERSAL2_EL3
    struct versal2_fit selected;
#endif
#endif
#ifdef RAM_COMMIT_CONFIRMED
    trial_part = wolfBoot_dualboot_candidate();
    active = trial_part;
    /* Any candidate not yet booted, staged or not: an unreadable trailer
     * counts as such. A TESTING one had its commit pass when it was staged. */
    if ((trial_part >= 0) &&
            ((wolfBoot_get_partition_state(trial_part, &trial_state) != 0) ||
             ((trial_state != IMG_STATE_SUCCESS) &&
              (trial_state != IMG_STATE_TESTING))) &&
            (wolfBoot_get_partition_state(trial_part ^ 1, &other_state) == 0) &&
            (other_state == IMG_STATE_SUCCESS)) {
        commit_part = trial_part ^ 1;
        active = commit_part;
    }
#endif
    for (;;) {
        /* Each open needs fresh image state: wolfBoot_open_image_address()
         * adopts load_address only when hdr is NULL, and the external
         * header cache keeps the first image opened, so without this the
         * fallback re-verifies the previous partition's header. */
        memset(&os_image, 0, sizeof(struct wolfBoot_image));
#ifdef EXT_FLASH
        wolfBoot_invalidate_hdr_cache();
#endif
    #if defined(WOLFBOOT_DUALBOOT) && defined(WOLFBOOT_FIXED_PARTITIONS)
        if (active < 0)
            active = wolfBoot_dualboot_candidate();
        if (active == PART_BOOT)
            source_address = (uint32_t*)WOLFBOOT_PARTITION_BOOT_ADDRESS;
        else
            source_address = (uint32_t*)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    #else
        if (active < 0)
            active = wolfBoot_dualboot_candidate_addr((void**)&source_address);
        else if (active == PART_BOOT)
            source_address = (uint32_t*)hal_get_primary_address();
        else
            source_address = (uint32_t*)hal_get_update_address();
    #endif
        if (active < 0) { /* panic if no images available */
            wolfBoot_printf("No valid image found!\n");
            ram_boot_panic();
            return;
        }
    #if defined(WOLFBOOT_DUALBOOT) && defined(WOLFBOOT_FIXED_PARTITIONS)
        wolfBoot_printf("Trying %s partition at %p\n",
                active == PART_BOOT ? "Boot" : "Update", source_address);
    #else
        wolfBoot_printf("Trying partition %d at %p\n",
                active, source_address);
    #endif

    #ifdef WOLFBOOT_USE_RAMBOOT
        load_address = (uint32_t *)(uintptr_t)(WOLFBOOT_LOAD_ADDRESS -
            IMAGE_HEADER_SIZE);
      #if defined(EXT_ENCRYPTED) && defined(MMU)
        ret = wolfBoot_ram_decrypt((uint8_t*)source_address,
            (uint8_t*)load_address);
        #ifdef WOLFBOOT_RAM_DECRYPT_EXT
        os_image.not_ext = 1;
        #endif
      #else
        ret = wolfBoot_ramboot(&os_image, (uint8_t*)source_address,
            (uint8_t*)load_address);
      #endif
        if (ret != 0) {
            goto backup_on_failure;
        }
    #else
        load_address = source_address;
    #endif
    #if !defined(WOLFBOOT_FIXED_PARTITIONS) || \
            defined(WOLFBOOT_USE_RAMBOOT)
        ret = wolfBoot_open_image_address(&os_image, (uint8_t*)load_address);
    #else
        ret = wolfBoot_open_image(&os_image, active);
    #endif
        if (ret < 0) {
            goto backup_on_failure;
        }

        /* The image must target the partition this wolfBoot instance is
         * responsible for booting: the key mask only restricts which
         * partition ids the signing key may claim, not which core boots
         * the image. Runs even with WOLFBOOT_SKIP_BOOT_VERIFY, as it is a
         * header binding check, not a crypto verification. */
        ret = wolfBoot_image_part_matches(&os_image);
        if (ret < 0) {
            wolfBoot_printf("Image partition mismatch\n");
            goto backup_on_failure;
        }

#ifndef WOLFBOOT_SKIP_BOOT_VERIFY
        /* Verify image integrity (hash check) */
        wolfBoot_printf("Checking integrity...");
        BENCHMARK_START();
        ret = wolfBoot_verify_integrity(&os_image);
        if (ret < 0) {
            wolfBoot_printf("FAILED\n");
            goto backup_on_failure;
        }
        BENCHMARK_END("done");

        /* Verify image authenticity (signature check) */
        wolfBoot_printf("Verifying signature...");
        BENCHMARK_START();
        ret = wolfBoot_verify_authenticity(&os_image);
        if (ret < 0) {
            wolfBoot_printf("FAILED\n");
            goto backup_on_failure;
        }
        BENCHMARK_END("done");
#endif

#ifdef RAM_COMMIT_CONFIRMED
        if ((commit_part >= 0) && (active == commit_part)) {
            if ((os_image.sha_ok == 1U) && (os_image.signature_ok == 1U) &&
                    (wolfBoot_apply_confirmed_image(&os_image, 1) != 0)) {
                ram_boot_panic();
            }
            commit_part = -1;
            active = trial_part;
            continue;
        }
#endif
#ifdef WOLFBOOT_VERSAL2_EL3
#ifndef WOLFBOOT_SKIP_BOOT_VERIFY
        wolfBoot_printf("Firmware Valid (verification passed), loading FIT\n");
#endif
        /* Keep fallback available until the entire FIT has loaded. */
        ret = fdt_open(&fit_ctx, os_image.fw_base, os_image.fw_size);
        if (ret != 0) {
            wolfBoot_printf("EL3: expected a FIT with BL31 and application\n");
            goto backup_on_failure;
        }
        ret = versal2_el3_load(&fit_ctx, (uintptr_t)_end, &selected);
        if (ret != 0) {
            goto backup_on_failure;
        }
#endif
        {
            /* Success - integrity and signature valid */
        #if !defined(WOLFBOOT_NO_LOAD_ADDRESS) && defined(WOLFBOOT_LOAD_ADDRESS)
            load_address = (uint32_t*)WOLFBOOT_LOAD_ADDRESS;
        #elif !defined(NO_XIP)
            load_address = (uint32_t*)os_image.fw_base;
        #else
            #error missing WOLFBOOT_LOAD_ADDRESS or XIP
        #endif
            wolfBoot_printf("Successfully selected image in part: %d\n", active);
            break;
        }

backup_on_failure:
        wolfBoot_printf("Failure %d: Part %d, Hdr %d, Hash %d, Sig %d\n", ret,
            active, os_image.hdr_ok, os_image.sha_ok, os_image.signature_ok);
#ifdef RAM_COMMIT_CONFIRMED
        if ((commit_part >= 0) && (active == commit_part)) {
            commit_part = -1;
            active = trial_part;
            continue;
        }
#endif
        /* panic if authentication fails and no backup */
        if (!wolfBoot_fallback_is_possible()) {
            wolfBoot_printf("Impossible recovery with fallback.\n");
            ram_boot_panic();
            return;
        }
        if (active == PART_BOOT)
            tried_boot = 1;
        else
            tried_update = 1;
        if (tried_boot && tried_update) {
            /* Never retry a slot that already failed this boot. */
            wolfBoot_printf("Both boot slots failed; no image to boot.\n");
            ram_boot_panic();
            return;
        }
        /* Switch to the other partition */
        active ^= 1;
        wolfBoot_printf("Active is now: %d\n", active);
        continue;
    }

#ifndef WOLFBOOT_VERSAL2_EL3
    wolfBoot_printf("Firmware Valid\n");
#endif
#if defined(WOLFBOOT_DUALBOOT) && defined(WOLFBOOT_FIXED_PARTITIONS)
    ramboot_part = active;
#endif

#if defined(WOLFBOOT_CONFIRMED_IMAGE_POLICY) && \
    !defined(WOLFBOOT_SKIP_BOOT_VERIFY)
    {
        int confirmed = 0;
    #ifdef HAVE_PARTITION_TRAILERS
        uint8_t rst = 0;
        confirmed = (wolfBoot_get_partition_state(active, &rst) == 0) &&
            (rst == IMG_STATE_SUCCESS);
    #endif
        if (wolfBoot_apply_confirmed_image(&os_image, confirmed) != 0)
            ram_boot_panic();
    }
#endif

    /* First time we boot this update, set to TESTING to await
     * confirmation from the system
     */
#ifdef HAVE_PARTITION_TRAILERS
    if ((wolfBoot_get_partition_state(active, &p_state) == 0) &&
        (p_state == IMG_STATE_UPDATING))
    {
        #ifdef EXT_FLASH
        ext_flash_unlock();
        #else
        hal_flash_unlock();
        #endif
        wolfBoot_set_partition_state(active, IMG_STATE_TESTING);
        #ifdef EXT_FLASH
        ext_flash_lock();
        #else
        hal_flash_lock();
        #endif
    }
#endif

#ifdef WOLFBOOT_UBOOT_LEGACY
    /* Check for U-Boot legacy format image header. Validate magic +
     * header CRC32 + payload size (uboot_legacy_header_valid) before
     * stripping the 64-byte header -- a non-uImage payload whose first
     * 4 bytes happen to collide with UBOOT_IMG_HDR_MAGIC (~1 in 2^32)
     * cannot be misinterpreted because the CRC + size checks fail.
     *
     * uImage header (64 bytes, big-endian fields):
     *   off 0  : magic         0x27051956
     *   off 4  : header CRC
     *   off 8  : creation time
     *   off 12 : data size
     *   off 16 : ih_load       data load address
     *   off 20 : ih_ep         entry point address
     *   off 24 : data CRC
     *   off 28 : os/arch/type/comp
     *   off 32 : name (32 bytes)
     *
     * After validation, honor the uImage's ih_load: U-Boot bootm copies
     * the payload to ih_load and jumps to ih_ep, because PowerPC /
     * VxWorks kernels are typically built non-relocatable with absolute
     * references baked in. Falling back to the wolfBoot default
     * WOLFBOOT_LOAD_ADDRESS would place the kernel at the wrong address
     * and the first internal jump would fault.
     *
     * (The ih_load override applies only when ih_load is non-zero --
     * typical for VxWorks: 0x00100000; for Linux PPC: 0x00000000 ->
     * leave load_address alone.) */
    image_ptr = wolfBoot_peek_image(&os_image, 0, NULL);
    if (image_ptr != NULL &&
        uboot_legacy_header_valid(image_ptr, os_image.fw_size)) {
        uint32_t ih_load;
        uint32_t ih_ep;

        ih_load = uboot_read_be32((const uint8_t*)image_ptr + 16);
        ih_ep   = uboot_read_be32((const uint8_t*)image_ptr + 20);

        wolfBoot_printf("U-Boot Legacy header detected: load=0x%x ep=0x%x "
            "(skipping %d bytes)\n",
            ih_load, ih_ep, UBOOT_IMG_HDR_SZ);

        /* Skip 64 bytes (size of legacy format image header). */
        os_image.fw_base += UBOOT_IMG_HDR_SZ;
        os_image.fw_size -= UBOOT_IMG_HDR_SZ;

        if (ih_load != 0) {
            load_address = (uint32_t*)(uintptr_t)ih_load;
#ifdef WOLFBOOT_USE_RAMBOOT
            /* RAMBOOT already staged the payload at os_image.fw_base, and the
             * generic copy-to-RAM memcpy below is compiled out under RAMBOOT.
             * Relocate the payload to ih_load ourselves when the two differ,
             * mirroring the non-RAMBOOT memcpy. memmove: both ranges are in
             * RAM and may overlap. */
            if ((uintptr_t)ih_load != (uintptr_t)os_image.fw_base) {
                memmove((void*)(uintptr_t)ih_load, os_image.fw_base,
                    os_image.fw_size);
            }
#endif
            /* bootm relocates to ih_load but enters at ih_ep: kernels built
             * with a preamble ahead of the entry point set the two to
             * different addresses. Remember the entry point; ih_load remains
             * the relocation destination. */
            if ((ih_ep != 0) && (ih_ep != ih_load)) {
                uboot_entry = (uint32_t*)(uintptr_t)ih_ep;
            }
        } else {
            /* Linux PPC path: leave load_address alone, just advance it
             * past the header to match upstream behaviour. load_address is
             * a uint32_t*, so advance by BYTES, not words.
             * ih_ep is deliberately ignored here: with ih_load == 0 there is
             * no relocation destination to enter past, and upstream enters at
             * the payload start. A uImage built with "mkimage -a 0 -e <ep>"
             * is therefore entered at the header offset, not at ih_ep. */
            load_address = (uint32_t*)((uint8_t*)load_address +
                UBOOT_IMG_HDR_SZ);
        }
    }
#endif

#ifdef __GNUC__
    /* WOLFBOOT_LOAD_ADDRESS can be 0 address.
     * Do not warn on use of NULL for memcpy */
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wnonnull"
#endif

#ifndef WOLFBOOT_USE_RAMBOOT
    /* copy image to RAM */
    #if defined(EXT_FLASH) && defined(NO_XIP)
    wolfBoot_printf("Loading flash image from %p to RAM at %p (%d bytes)\n",
        os_image.fw_base, load_address, os_image.fw_size);
    ret = ext_flash_read((uintptr_t)os_image.fw_base, (uint8_t*)load_address,
        os_image.fw_size);
    /* Backends return the number of bytes read: a positive short read
     * leaves a truncated image in RAM, so require the full size.
     * ret is int, fw_size uint32_t: check the error range first and
     * cast for the size comparison to keep -Wsign-compare quiet. */
    if (ret < 0 || (uint32_t)ret != os_image.fw_size) {
        wolfBoot_printf("Error loading image at %p (ret %d)\n",
            os_image.fw_base, ret);
        return;
    }
    #else
    wolfBoot_printf("Copying image from %p to RAM at %p (%d bytes)\n",
        os_image.fw_base, load_address, os_image.fw_size);
    memcpy((void*)load_address, os_image.fw_base, os_image.fw_size);
    #endif
#endif /* !WOLFBOOT_USE_RAMBOOT */

#ifdef WOLFBOOT_ELF
    /* Load elf */
    if (elf_load_image_mmu((uint8_t*)load_address, os_image.fw_size,
            (uintptr_t*)&load_address, NULL) != 0){
        wolfBoot_printf("Invalid elf, falling back to raw binary\n");
    }
#ifdef WOLFBOOT_UBOOT_LEGACY
    else {
        stage_entry_override = 1;
    }
#endif
#endif

#if defined(MMU) || defined(WOLFBOOT_FDT)
#ifdef WOLFBOOT_RAW_DTB_FALLBACK
    /* Snapshot the digest from the verified header before os_image can be
     * reused for the DTS partition below. (FIT DTBs are covered by the FIT.) */
    dts_tlv_len = wolfBoot_get_signed_header(&os_image, HDR_DEVICE_TREE_DIGEST,
        &dts_tlv);
    if (dts_tlv_len != 0 && dts_tlv != NULL) {
        if (dts_tlv_len == WOLFBOOT_SHA_DIGEST_SIZE) {
            memcpy(dts_digest, dts_tlv, WOLFBOOT_SHA_DIGEST_SIZE);
            dts_digest_present = 1; /* present and well-formed */
        }
        else {
            /* A present-but-malformed digest TLV must not silently downgrade
             * to an unauthenticated DTB boot; treat it as a hard failure. */
            dts_digest_present = -1;
        }
    }
#endif

#ifdef WOLFBOOT_VERSAL2_EL3
    /* The slot loop has already staged the application, BL31 and any
     * inline DTB and initrd. Publish only the selected slot's tree. */
    load_address = (uint32_t*)selected.app.load;
    bl31_entry = selected.atf.load;
    dts_addr = selected.dtb;
    if (dts_addr != NULL) {
        fdt_set_dtb_authenticated(1);
    }
#ifdef WOLFBOOT_UBOOT_LEGACY
    stage_entry_override = 1;
#endif
#else
    /* Limit the parser to the verified bytes staged at load_address. */
    if (fdt_open(&fit_ctx, (void*)load_address, os_image.fw_size) == 0) {
        fdt_ctx* fit = &fit_ctx;
        const char *kernel = NULL, *flat_dt = NULL, *ramdisk = NULL;
        const char *fpga = NULL;
#ifdef WOLFBOOT_EL3_BL31_HANDOFF
        void *atf_load;
#endif

        wolfBoot_printf("Flattened uImage Tree: Size %d\n",
            (int)fdt_size(fit));

        (void)fit_find_images(fit, &kernel, &flat_dt, &ramdisk, &fpga);
#ifdef WOLFBOOT_FPGA_BITSTREAM
        /* Program the PL before booting so PL-dependent clocks and
         * peripherals are up first. */
        if (fpga != NULL) {
            if (fit_load_fpga(fit, fpga) != 0) {
                wolfBoot_printf("FIT: FPGA load failed\n");
                ram_boot_panic();
            }
        }
#else
        (void)fpga;
#endif
        if (kernel != NULL) {
            void *new_load = fit_load_kernel(fit, kernel, NULL);
            if (new_load == NULL) {
                wolfBoot_printf("FIT: failed to load kernel '%s'\n", kernel);
                ram_boot_panic();
            }
            load_address = new_load;
#ifdef WOLFBOOT_UBOOT_LEGACY
            stage_entry_override = 1;
#endif
        }
#ifdef WOLFBOOT_EL3_BL31_HANDOFF
        atf_load = fit_load_image(fit, "atf", NULL);
        if (atf_load != NULL) {
            bl31_entry = (uintptr_t)atf_load;
            wolfBoot_printf("FIT: BL31 (atf) loaded at %p\n", atf_load);
        }
#endif
        if (flat_dt != NULL) {
            int dt_len = 0;
            uint8_t *dts_ptr = fit_load_image(fit, flat_dt, &dt_len);
            /* Bound the parse by the sub-image's own declared length,
             * not by the generic staging maximum: that is the tightest
             * bound available here. */
            int parsed = (dts_ptr != NULL && dt_len > 0)
                ? wolfBoot_get_dts_size(dts_ptr, (uint32_t)dt_len) : -1;
            if (dts_ptr != NULL &&
                    parsed >= (int)WOLFBOOT_DTS_MIN_SIZE &&
                    (uint32_t)parsed <= WOLFBOOT_DTS_MAX_SIZE) {
                /* Relocate to the load DTS address. The copy length is
                 * the parsed DTB size, clamped to WOLFBOOT_DTS_MAX_SIZE,
                 * not the FIT-declared property length. The staging window
                 * at WOLFBOOT_LOAD_DTS_ADDRESS must be at least that large
                 * (or the bound must be overridden for the target). */
                dts_addr = (uint8_t*)WOLFBOOT_LOAD_DTS_ADDRESS;
                dts_size = (uint32_t)parsed;
                wolfBoot_printf("Loading DTS: %p -> %p (%d bytes)\n",
                    dts_ptr, dts_addr, dts_size);
                /* The FIT is signature-verified as a whole, so its DTB (and
                 * the bootargs inside it) are authenticated. */
                fdt_set_dtb_authenticated(1);
                memcpy(dts_addr, dts_ptr, dts_size);
            }
            else {
                /* Do not fall through to the firmware DTB silently: it is
                 * a different device tree than the FIT names. */
                wolfBoot_printf("FIT: '%s' is not a usable DTB (%d); "
                    "trying the boot firmware's instead\n", flat_dt,
                    parsed);
            }
        }
#ifdef WOLFBOOT_FIT_RAMDISK
        fit_ramdisk = ramdisk;
#else
        (void)ramdisk;
#endif
    }
#endif /* WOLFBOOT_VERSAL2_EL3 */
#ifdef WOLFBOOT_RAW_DTB_FALLBACK
    /* Also reached when a FIT parsed but carried no usable `fdt`: the
     * device tree then comes from the boot firmware. */
    if (dts_addr == NULL) {
        /* Prefer the HAL's memory-mapped DTB (unchanged for XIP targets); fall
         * back to external flash at WOLFBOOT_DTS_BOOT_ADDRESS when the HAL has
         * no usable address (NULL, or a flash offset on NO_XIP targets). */
        dts_addr = hal_get_dts_address();
        if (dts_addr != NULL) {
            ret = wolfBoot_get_dts_size(dts_addr, WOLFBOOT_DTS_MAX_SIZE);
            if (ret < (int)WOLFBOOT_DTS_MIN_SIZE ||
                    (uint32_t)ret > WOLFBOOT_DTS_MAX_SIZE) {
                wolfBoot_printf("DTB parse/size check failed - ignoring\n");
                dts_addr = NULL; /* never forward an unvalidated address */
            }
            else if ((uintptr_t)dts_addr ==
                    (uintptr_t)WOLFBOOT_LOAD_DTS_ADDRESS) {
                /* Usual case: the HAL returns the staging address. */
                dts_size = (uint32_t)ret;
            }
            else {
                dts_size = (uint32_t)ret;
                memcpy((void*)WOLFBOOT_LOAD_DTS_ADDRESS, dts_addr, dts_size);
                dts_addr = (uint8_t*)WOLFBOOT_LOAD_DTS_ADDRESS;
            }
        }
    #if defined(EXT_FLASH) && defined(WOLFBOOT_DTS_BOOT_ADDRESS)
        if (dts_addr == NULL) {
            /* Peek the FDT header for the size, clamp it, then read the body.
             * Each ext_flash_read length is checked so a short/failed read
             * never yields a partial or oversized tree. */
            ret = ext_flash_read((uintptr_t)WOLFBOOT_DTS_BOOT_ADDRESS,
                    dts_hdr, (int)sizeof(dts_hdr));
            if (ret == (int)sizeof(dts_hdr)) {
                uint32_t peeked = 0;
                /* Only the header has been read so far; fdt_peek_size
                 * validates just that much and reports the size to
                 * fetch. The complete blob is validated below. */
                ret = fdt_peek_size(dts_hdr, (uint32_t)sizeof(dts_hdr),
                    &peeked);
                if (ret == 0) {
                    dts_size = peeked;
                    if (ext_flash_read((uintptr_t)WOLFBOOT_DTS_BOOT_ADDRESS,
                            (uint8_t*)WOLFBOOT_LOAD_DTS_ADDRESS, (int)dts_size)
                            == (int)dts_size &&
                            wolfBoot_get_dts_size(
                                (void*)WOLFBOOT_LOAD_DTS_ADDRESS, dts_size)
                                == (int)dts_size)
                        dts_addr = (uint8_t*)WOLFBOOT_LOAD_DTS_ADDRESS;
                    else
                        dts_size = 0;
                }
            }
        }
    #endif /* EXT_FLASH && WOLFBOOT_DTS_BOOT_ADDRESS */

        /* Authenticate the raw DTB before boot. dts_size == 0 with a non-NULL
         * address (e.g. a zeroed fdt totalsize) is rejected. A bound digest is
         * always enforced; a missing one only panics under
         * WOLFBOOT_REQUIRE_SIGNED_DTB, so unsigned raw-DTB targets keep booting
         * until they adopt 'sign --dts'. */
        if (dts_addr != NULL) {
            if (dts_size == 0) {
                wolfBoot_printf("DTB has zero size - rejecting\n");
                ram_boot_panic();
            }
            if (dts_digest_present == 1) {
                if (wolfBoot_verify_dts_digest(dts_digest, dts_addr, dts_size)
                        != 0) {
                    wolfBoot_printf("DTB digest mismatch - rejecting\n");
                    ram_boot_panic();
                }
                wolfBoot_printf("DTB digest verified\n");
                fdt_set_dtb_authenticated(1);
            }
            else if (dts_digest_present < 0) {
                wolfBoot_printf("Malformed DTB digest TLV - rejecting\n");
                ram_boot_panic();
            }
            else {
            #ifdef WOLFBOOT_REQUIRE_SIGNED_DTB
                wolfBoot_printf("No DTB digest - rejecting\n");
                ram_boot_panic();
            #else
                wolfBoot_printf("Warning: DTB not authenticated (sign --dts)\n");
            #endif
            }
        }
    }
#endif /* WOLFBOOT_RAW_DTB_FALLBACK */
#if defined(WOLFBOOT_FIT_RAMDISK) && !defined(WOLFBOOT_VERSAL2_EL3)
    /* Deferred until dts_addr is final so the fixup lands on the tree the
     * kernel is handed. */
    if (fit_ramdisk != NULL) {
        fdt_ctx dts_ctx;
        fdt_ctx* dts_for_initrd = NULL;

        /* The DTB is in the staging window; that is the growth capacity. */
        if (dts_addr != NULL &&
                fdt_open(&dts_ctx, dts_addr, WOLFBOOT_DTS_MAX_SIZE) == 0) {
            dts_for_initrd = &dts_ctx;
        }
        else if (dts_addr != NULL) {
            wolfBoot_printf("FIT: DTB at %p is not usable for the initrd "
                "fixup\n", dts_addr);
        }
        if (fit_load_ramdisk(&fit_ctx, fit_ramdisk, dts_for_initrd) != 0) {
#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
            /* The initramfs is the only root filesystem this image has. */
            wolfBoot_printf("FIT: the required initrd did not load\n");
            ram_boot_panic();
#else
            wolfBoot_printf("FIT: booting without an initrd\n");
#endif
        }
    }
#endif
#endif /* MMU || WOLFBOOT_FDT */

#ifdef WOLFBOOT_UBOOT_LEGACY
    /* Enter the uImage at ih_ep. Skipped if a later stage (ELF/FIT) succeeded
     * and re-derived the load address, since that stage provides its own
     * entry point. Tracked with an explicit flag set on each stage's success
     * path rather than by comparing load_address. */
    if ((uboot_entry != NULL) && !stage_entry_override) {
        load_address = uboot_entry;
    }
#endif

    wolfBoot_printf("Booting at %p\n", load_address);

#ifdef WOLFBOOT_ENABLE_WOLFHSM_CLIENT
    (void)hal_hsm_disconnect();
#elif defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
    (void)hal_hsm_server_cleanup();
#endif

    ram_boot_clear_crypto();

#ifndef TZEN
    if (hal_flash_protect(WOLFBOOT_ORIGIN, BOOTLOADER_PARTITION_SIZE) < 0) {
        wolfBoot_printf("Error protecting bootloader flash region\n");
        wolfBoot_panic();
    }
#endif
#if defined(MMU) || defined(WOLFBOOT_FDT)
    /* After every relocation/fallback/digest check, so a hook never sees
     * an unvalidated blob. */
    wolfboot_dts_addr = (void*)dts_addr;
#endif
#if defined(WOLFBOOT_DUALBOOT) && defined(WOLFBOOT_FIXED_PARTITIONS) && \
    defined(WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED)
    /* The fallback is verified and loaded. */
    wolfBoot_dualboot_erase_rejected(active);
#endif

#ifdef WOLFBOOT_HOOK_PREBOOT
    /* Before hal_prepare_boot(), so a hook still has the MMU and caches as
     * wolfBoot set them up. */
    wolfBoot_hook_preboot(&os_image);
#endif
#ifdef WOLFBOOT_TPM_POLICY_NV
    wolfBoot_tpm2_deinit();
#endif
    hal_prepare_boot();

#ifdef WOLFBOOT_HOOK_BOOT
    wolfBoot_hook_boot(&os_image);
#endif
#ifndef WOLFBOOT_SKIP_BOOT_VERIFY
    PART_SANITY_CHECK(&os_image);
#endif
#ifdef WOLFBOOT_EL3_BL31_HANDOFF
    if (bl31_entry != 0) {
        /* Hand off to BL31 (resident EL3 monitor). BL31 starts the kernel
         * (BL33) at EL2. Does not return. */
        wolfBoot_printf("Handing off to BL31 at %p (kernel %p)\n",
            (void*)bl31_entry, (void*)load_address);
#ifdef WOLFBOOT_ZYNQMP_FSBL
        /* The DTB is forwarded via PMU_GLOBAL scratch (hal/zynqmp_atf.c). */
        zynqmp_atf_handoff(bl31_entry, (uintptr_t)load_address,
            (uintptr_t)dts_addr, ZYNQMP_ATF_EL2);
#else
        /* On VEK385 the set/way sweep alone can leave stale data at EL2.
         * Clean the loaded ranges by address before changing worlds. */
        flush_dcache_range(bl31_entry, bl31_entry + selected.atf.limit);
        flush_dcache_range(selected.app.load,
            selected.app.load + selected.app.limit);
        if (selected.ramdisk_size > 0) {
            uintptr_t rd = fit_ramdisk_address();
            flush_dcache_range(rd, rd + selected.ramdisk_size);
        }
        if (dts_addr != NULL) {
            /* The initrd fixup may have grown the tree. */
            int size = wolfBoot_get_dts_size(dts_addr, WOLFBOOT_DTS_MAX_SIZE);
            if (size > 0) {
                flush_dcache_range((uintptr_t)dts_addr,
                    (uintptr_t)dts_addr + (uint32_t)size);
            }
        }
        versal2_bl31_handoff(bl31_entry, (uintptr_t)load_address);
        return;
#endif
    }
#endif
#ifdef WOLFBOOT_VERSAL2_EL3
    /* The slot loader already checked that the FIT contains BL31. */
    wolfBoot_printf("EL3: no BL31 handoff address\n");
    wolfBoot_panic();
#elif defined(MMU) || defined(WOLFBOOT_FDT)
    /* Match the do_boot() signature condition in src/boot_riscv.c. */
    do_boot((uint32_t*)load_address,
            (uint32_t*)dts_addr);
#else
    /* Use load_address instead of os_image.fw_base, which may have
     * wrong base address */
    do_boot((uint32_t*)load_address);
#endif

#ifdef __GNUC__
    #pragma GCC diagnostic pop
#endif
}
