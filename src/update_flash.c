/* update_flash.c
 *
 * Implementation for Flash based updater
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

#include <string.h>
#include "loader.h"
#include "image.h"
#include "hal.h"
#include "hooks.h"
#include "spi_flash.h"
#include "target.h"
#include "wolfboot/wolfboot.h"
#if defined(WOLFBOOT_SECURE_APP)
#include "wolfboot/secure_handoff.h"
#endif

#include "delta.h"
#ifdef WOLFBOOT_COMPRESSED_UPDATE
#include "gzip.h"
#endif
#include "printf.h"

/* A monolithic self-update replaces the application without committing its
 * pending policy, and keeps BOOT's SUCCESS state for the new one */
#if defined(WOLFBOOT_SELF_UPDATE_MONOLITHIC) && \
    defined(WOLFBOOT_CONFIRMED_IMAGE_POLICY)
#error "KEY_REVOCATION and SECURITY_VERSION are not supported with SELF_UPDATE_MONOLITHIC"
#endif

/* Bytes at the end of each partition that hold the trailer */
#define TRAILER_LEN (WOLFBOOT_TRAILER_SECTORS * WOLFBOOT_SECTOR_SIZE)

/* Max firmware size: partition must hold header + fw + trailer sector(s) */
#define MAX_UPDATE_SIZE (size_t)((WOLFBOOT_PARTITION_SIZE - \
    IMAGE_HEADER_SIZE - TRAILER_LEN))

#ifdef NVM_FLASH_JOURNAL
/* The journal clears its own sectors, so a cut cannot damage the log */
#define wb_trailer_clear(img, part) wolfBoot_clear_trailer(part)
#elif defined(CUSTOM_PARTITION_TRAILER)
/* A custom trailer is outside the partitions: reset the state instead */
#define wb_trailer_clear(img, part) \
    wolfBoot_set_partition_state(part, IMG_STATE_NEW)
#else
/* The trailer sits at the end of the partition being cleared, which is not
 * the end of BOOT when the two are sized independently. */
#define wb_trailer_clear(img, part) \
    wb_flash_erase(img, (((part) == PART_UPDATE) ? \
        WOLFBOOT_PARTITION_UPDATE_SIZE : WOLFBOOT_PARTITION_SIZE) - \
        TRAILER_LEN, TRAILER_LEN)
#endif

/* The trailer sector(s) are erased independently from the image: they must
 * not hold any of it, and the final swap needs one more staging sector. */
#if !defined(CUSTOM_PARTITION_TRAILER) && \
    (WOLFBOOT_PARTITION_SIZE < ((WOLFBOOT_TRAILER_SECTORS + 1) * WOLFBOOT_SECTOR_SIZE))
    #error "WOLFBOOT_PARTITION_SIZE too small: need at least 2 sectors (3 with NVM_FLASH_WRITEONCE or NVM_FLASH_JOURNAL_DUAL), or CUSTOM_PARTITION_TRAILER"
#endif

/* The swap progress flag of the sector holding the trailer would be erased
 * with it, so that sector is not tracked. A custom trailer tracks them all. */
#ifdef CUSTOM_PARTITION_TRAILER
    #define SECTOR_HAS_FLAG(s) (1)
#else
    #define SECTOR_HAS_FLAG(s) \
        ((((s) + 1) * WOLFBOOT_SECTOR_SIZE) < WOLFBOOT_PARTITION_SIZE)
#endif

/* Only split storage reports sector flag I/O errors. Keep the calls in
 * other layouts without adding error branches to the update paths. */
static inline int sector_flag_read_failed(int ret)
{
#ifdef WOLFBOOT_SPLIT_FLAGS
    return ret == WOLFBOOT_SECTOR_FLAG_EIO;
#else
    (void)ret;
    return 0;
#endif
}

#if !defined(DISABLE_BACKUP) || defined(WOLFBOOT_COMPRESSED_UPDATE)
static inline int sector_flag_write_failed(uint16_t sector, uint8_t flag)
{
#ifdef WOLFBOOT_SPLIT_FLAGS
    return wolfBoot_set_update_sector_flag(sector, flag) < 0;
#else
    wolfBoot_set_update_sector_flag(sector, flag);
    return 0;
#endif
}
#endif

static void wolfBoot_zeroize(void *ptr, size_t len)
{
    volatile uint8_t *p = (volatile uint8_t *)ptr;

    while (len-- > 0) {
        *p++ = 0;
    }
}

static int wolfBoot_local_constant_compare(const uint8_t* a, const uint8_t* b,
    uint32_t len)
{
    uint32_t i;
    volatile uint8_t diff = 0;

    for (i = 0; i < len; i++) {
        diff |= a[i] ^ b[i];
    }

    return diff;
}

#ifdef EXT_ENCRYPTED
int wolfBoot_force_fallback_iv(int enable);
#include "encrypt.h"
#endif
#ifdef WOLFBOOT_TPM
#include "tpm.h"
#endif
#ifdef SECURE_PKCS11
int WP11_Library_Init(void);
#endif

#ifdef MMU
#error "MMU is not yet supported for update_flash.c, please consider update_ram.c instead"
#endif

#if defined(NVM_FLASH_ECC) && \
    ((FLASHBUFFER_SIZE % WOLFBOOT_FLASH_WRITE_UNIT) != 0)
#error "NVM_FLASH_ECC: FLASHBUFFER_SIZE must be a multiple of the write unit"
#endif

/* Round up to whole write units */
#define WB_UNIT_ROUNDUP(x) \
    ((((x) + WOLFBOOT_FLASH_WRITE_UNIT - 1) / WOLFBOOT_FLASH_WRITE_UNIT) * \
     WOLFBOOT_FLASH_WRITE_UNIT)

#ifdef __CCRX__
#pragma section FRAM
#endif

#if defined(WOLFBOOT_CONFIRMED_IMAGE_POLICY) && \
    !defined(WOLFBOOT_SELF_UPDATE_MONOLITHIC)
/* Commit the policy of a confirmed boot image before a staged update, of the
 * application or of wolfBoot itself, is verified against it */
static void RAMFUNCTION wolfBoot_commit_pending_policy(void)
{
    struct wolfBoot_image boot;
    uint8_t bootState = 0, updateState = 0;
    int bootRet, updateRet;

#ifdef NVM_FLASH_WRITEONCE
    hal_flash_unlock();
#ifdef EXT_FLASH
    ext_flash_unlock();
#endif
#endif
    bootRet = wolfBoot_get_partition_state(PART_BOOT, &bootState);
    updateRet = wolfBoot_get_partition_state(PART_UPDATE, &updateState);
#ifdef NVM_FLASH_WRITEONCE
    hal_flash_lock();
#ifdef EXT_FLASH
    ext_flash_lock();
#endif
#endif
    if ((bootRet == 0) && (bootState == IMG_STATE_SUCCESS) &&
            (updateRet == 0) && (updateState == IMG_STATE_UPDATING)) {
        memset(&boot, 0, sizeof(boot));
        if (wolfBoot_open_image(&boot, PART_BOOT) == 0)
            (void)wolfBoot_commit_confirmed_image(&boot);
    #ifdef EXT_FLASH
        wolfBoot_invalidate_hdr_cache();
    #endif
    }
}
#endif

#ifdef RAM_CODE
#ifndef TARGET_rp2350
extern unsigned int _start_text;
#else
extern unsigned int __logical_binary_start;
unsigned int _start_text = (unsigned int)&__logical_binary_start;
#endif

static volatile const uint32_t __attribute__((used)) WOLFBOOT_VERSION_SECTION wolfboot_version = WOLFBOOT_VERSION;

#ifdef EXT_FLASH
#  ifndef BUFFER_DECLARED
#  define BUFFER_DECLARED
static uint8_t buffer[FLASHBUFFER_SIZE] XALIGNED(4);
#  endif
#endif

static void RAMFUNCTION wolfBoot_erase_bootloader(uint32_t len)
{
#ifdef WOLFBOOT_SELF_UPDATE_MONOLITHIC
    /* Erase the full write range (rounded up to sector boundary) so that
     * a monolithic payload that spills past the bootloader region into the
     * contiguous boot partition lands on erased flash. */
    len = ((len + WOLFBOOT_SECTOR_SIZE - 1) /
            WOLFBOOT_SECTOR_SIZE) * WOLFBOOT_SECTOR_SIZE;
#else
    (void)len;
    len = WOLFBOOT_PARTITION_BOOT_ADDRESS - ARCH_FLASH_OFFSET;
#endif
    hal_flash_erase(ARCH_FLASH_OFFSET, len);
}

#include <string.h>


#ifdef WOLFBOOT_SELF_HEADER
#ifdef NVM_FLASH_ECC
/* ECC flash only erases whole sectors */
#define SELF_HEADER_ERASE_SIZE \
    (((WOLFBOOT_SELF_HEADER_SIZE + WOLFBOOT_SECTOR_SIZE - 1) / \
      WOLFBOOT_SECTOR_SIZE) * WOLFBOOT_SECTOR_SIZE)
#if (IMAGE_HEADER_SIZE % WOLFBOOT_FLASH_WRITE_UNIT) != 0
#error "NVM_FLASH_ECC: IMAGE_HEADER_SIZE must be a multiple of the write unit"
#endif
#else
#define SELF_HEADER_ERASE_SIZE WOLFBOOT_SELF_HEADER_SIZE
#endif

static void RAMFUNCTION wolfBoot_update_self_header(struct wolfBoot_image* src)
{
    uint32_t  offset = 0;
    uint8_t   buffer[FLASHBUFFER_SIZE];
    int       dst_ext = 0;
    uintptr_t dst_int_addr;
    uintptr_t dst_ext_addr = WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS;
    dst_int_addr           = WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS;

    /* Determine destination flash type */
#if defined(EXT_FLASH) && defined(WOLFBOOT_SELF_HEADER_EXT)
    dst_ext = 1;
#endif

#ifdef EXT_FLASH
    /* Erase the self-header sector - sets all bytes to 0xFF */
    if (dst_ext) {
        ext_flash_unlock();
        ext_flash_erase(dst_ext_addr, SELF_HEADER_ERASE_SIZE);
    }
    else
#endif
    {
        hal_flash_erase(dst_int_addr, SELF_HEADER_ERASE_SIZE);
    }

    /* Write only the actual header data (IMAGE_HEADER_SIZE bytes).
     * Any reserved space beyond IMAGE_HEADER_SIZE remains 0xFF from erase. */
    while (offset < IMAGE_HEADER_SIZE) {
        uint32_t chunk = IMAGE_HEADER_SIZE - offset;
        if (chunk > FLASHBUFFER_SIZE) {
            chunk = FLASHBUFFER_SIZE;
        }

#ifdef EXT_FLASH
        if (PART_IS_EXT(src)) {
            ext_flash_check_read((uintptr_t)(src->hdr) + offset, (void*)buffer,
                                 chunk);
        }
        else
#endif
        {
            memcpy(buffer, (uint8_t*)(src->hdr + offset), chunk);
        }

#ifdef EXT_FLASH
        if (dst_ext) {
            ext_flash_write(dst_ext_addr + offset, buffer, chunk);
        }
        else
#endif
        {
            hal_flash_write(dst_int_addr + offset, buffer, chunk);
        }

        offset += chunk;
    }

#ifdef EXT_FLASH
    if (dst_ext) {
        ext_flash_lock();
    }
#endif
}
#endif

/* Bytes of the image to write at offset pos. With NVM_FLASH_ECC, stop at the
 * image's last write unit. */
static uint32_t RAMFUNCTION self_update_chunk_len(struct wolfBoot_image *src,
    uintptr_t pos)
{
#ifdef NVM_FLASH_ECC
    uint32_t end = WB_UNIT_ROUNDUP(src->fw_size);
    if (end - pos < FLASHBUFFER_SIZE)
        return (uint32_t)(end - pos);
#else
    (void)src;
    (void)pos;
#endif
    return FLASHBUFFER_SIZE;
}

static void RAMFUNCTION wolfBoot_self_update(struct wolfBoot_image *src)
{
    uintptr_t pos = 0;
    uintptr_t src_offset = IMAGE_HEADER_SIZE;
#ifdef ARCH_SIM
    uintptr_t start_text = ARCH_FLASH_OFFSET;
#else
    uintptr_t start_text = (uintptr_t)&_start_text; /* save off before erase */
#endif

    hal_flash_unlock();
    wolfBoot_erase_bootloader(src->fw_size);
#ifdef EXT_FLASH
    if (PART_IS_EXT(src)) {
        while (pos < src->fw_size) {
            uint8_t buffer[FLASHBUFFER_SIZE];
            if (src_offset + pos < (src->fw_size + IMAGE_HEADER_SIZE + FLASHBUFFER_SIZE))  {
                uint32_t len = self_update_chunk_len(src, pos);
                ext_flash_check_read((uintptr_t)(src->hdr) + src_offset + pos, (void*)buffer, len);
                hal_flash_write(start_text + pos, buffer, len);
            }
            pos += FLASHBUFFER_SIZE;
        }
    }
    else
#endif
    {
        while (pos < src->fw_size) {
            if (src_offset + pos < (src->fw_size + IMAGE_HEADER_SIZE + FLASHBUFFER_SIZE))  {
                uint8_t *orig = (uint8_t*)(src->hdr + src_offset + pos);
                hal_flash_write(pos + start_text, orig,
                    self_update_chunk_len(src, pos));
            }
            pos += FLASHBUFFER_SIZE;
        }
    }

#ifdef WOLFBOOT_SELF_HEADER
    wolfBoot_update_self_header(src);
#endif

    hal_flash_lock();
    arch_reboot();
}

#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
static void RAMFUNCTION wolfBoot_record_verify_failure(uint8_t phase,
        uint8_t part, struct wolfBoot_image *img);
#endif

void RAMFUNCTION wolfBoot_check_self_update(void)
{
    uint8_t st;
    struct wolfBoot_image update;

    /* Check for self update in the UPDATE partition */
    if ((wolfBoot_get_partition_state(PART_UPDATE, &st) == 0) && (st == IMG_STATE_UPDATING) &&
            (wolfBoot_open_image(&update, PART_UPDATE) == 0) &&
            wolfBoot_get_image_type(PART_UPDATE) == (HDR_IMG_TYPE_WOLFBOOT | HDR_IMG_TYPE_AUTH)) {
        uint32_t update_version = wolfBoot_update_firmware_version();
        uint32_t current_version = wolfboot_version;
#if defined(WOLFBOOT_SELF_UPDATE_MONOLITHIC) && defined(WOLFBOOT_SELF_HEADER)
        /* The self-header has the installed payload's version, which may be
         * newer than the WOLFBOOT_VERSION this bootloader was built with */
        uint8_t *self_hdr = wolfBoot_get_self_header();

        if (self_hdr != NULL) {
            uint32_t self_version = wolfBoot_get_blob_version(self_hdr);

            /* A valid header always has a version. Without it the update
             * cannot be checked against the installed payload. */
            if (self_version == 0) {
                wolfBoot_printf("Self header version unreadable\n");
                return;
            }
            if (self_version > current_version) {
                current_version = self_version;
            }
        }
#endif
        if (update_version <= current_version) {
            /* Equal versions mean the new bootloader is clearing its own
             * staged image after a successful self-update, not rejecting a
             * downgrade, so only log the genuine older-image case */
            if (update_version < current_version) {
                wolfBoot_printf("Self update version 0x%x not newer than 0x%x, "
                    "erased\n", update_version, current_version);
            }
            wolfBoot_erase_partition(PART_UPDATE);
            return;
        }
#ifdef WOLFBOOT_SELF_UPDATE_MONOLITHIC
        /* Payload installs at ARCH_FLASH_OFFSET and may spill into the BOOT
         * partition, but must never reach BOOT's trailer sectors or the
         * UPDATE partition staging it */
        if (update.fw_size > (uint32_t)(WOLFBOOT_PARTITION_BOOT_ADDRESS -
                ARCH_FLASH_OFFSET) + WOLFBOOT_PARTITION_SIZE - TRAILER_LEN) {
            wolfBoot_printf("Self update image too large: %u\n",
                (unsigned int)update.fw_size);
            return;
        }
#endif
        if (wolfBoot_verify_integrity(&update) < 0) {
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
            wolfBoot_record_verify_failure(WOLFBOOT_FAILURE_PHASE_SELF_UPDATE,
                PART_UPDATE, &update);
#endif
            return;
        }
        if (wolfBoot_verify_authenticity(&update) < 0) {
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
            wolfBoot_record_verify_failure(WOLFBOOT_FAILURE_PHASE_SELF_UPDATE,
                PART_UPDATE, &update);
#endif
            return;
        }
        PART_SANITY_CHECK(&update);
        wolfBoot_self_update(&update);
    }
}
#endif /* RAM_CODE for self_update */

/* Reading a write-once trailer may erase its stale copy */
static void RAMFUNCTION trailer_read_unlock(void)
{
#ifdef NVM_FLASH_WRITEONCE
    hal_flash_unlock();
#ifdef EXT_FLASH
    ext_flash_unlock();
#endif
#endif
}

static void RAMFUNCTION trailer_read_lock(void)
{
#ifdef NVM_FLASH_WRITEONCE
#ifdef EXT_FLASH
    ext_flash_lock();
#endif
    hal_flash_lock();
#endif
}

#ifndef WOLFBOOT_SELF_UPDATE_MONOLITHIC
/* The swap-based update machinery (wolfBoot_copy_sector, wolfBoot_update, etc.)
 * is not used in monolithic self-update mode. */

/* Bytes to copy from the chunk at offset off of src, 0 to skip the chunk or
 * negative on error. With NVM_FLASH_ECC, copy whole write units up to the
 * image end and leave erased chunks erased. */
static int RAMFUNCTION copy_chunk_len(struct wolfBoot_image *src, uint32_t off)
{
#ifdef NVM_FLASH_ECC
    uint32_t end = WB_UNIT_ROUNDUP(src->fw_size + IMAGE_HEADER_SIZE);
    uint32_t len = FLASHBUFFER_SIZE;
    int erased;

    if (off >= end)
        return 0;
    if (end - off < len)
        len = end - off;
    erased = wb_flash_is_erased(src, off, len);
    if (erased < 0)
        return -1;
    return erased ? 0 : (int)len;
#else
    if (off < (src->fw_size + IMAGE_HEADER_SIZE + FLASHBUFFER_SIZE))
        return FLASHBUFFER_SIZE;
    return 0;
#endif
}

static int RAMFUNCTION wolfBoot_copy_sector(struct wolfBoot_image *src,
    struct wolfBoot_image *dst, uint32_t sector)
{
    int ret = 0;
    int len;
    uint32_t pos = 0;
    uint32_t src_sector_offset = (sector * WOLFBOOT_SECTOR_SIZE);
    uint32_t dst_sector_offset = src_sector_offset;
#ifdef EXT_ENCRYPTED
    uint8_t key[ENCRYPT_KEY_SIZE];
    uint8_t nonce[ENCRYPT_NONCE_SIZE];
    uint32_t iv_counter;
#endif

    if (src == dst)
        return 0;

    wolfBoot_printf("Copy sector %d (part %d->%d)\n",
        sector, src->part, dst->part);

    /* Kick the watchdog once per sector copy (no-op unless -DWATCHDOG) */
    wolfBoot_watchdog_feed();

    if (src->part == PART_SWAP)
        src_sector_offset = 0;
    if (dst->part == PART_SWAP)
        dst_sector_offset = 0;

#ifdef EXT_ENCRYPTED
    if (wolfBoot_initialize_encryption() < 0) {
        ret = -1;
        goto out;
    }

    wolfBoot_get_encrypt_key(key, nonce);
    if (src->part == PART_SWAP)
        iv_counter = dst_sector_offset;
    else
        /*
         * Always re-derive the IV starting from the source address.
         * This guarantees we do not reuse the same IV in the SWAP partition.
         */
        iv_counter = src_sector_offset;
    iv_counter /= ENCRYPT_BLOCK_SIZE;
    wolfBoot_crypto_set_iv(nonce, iv_counter);
#endif /* EXT_ENCRYPTED */

#ifdef EXT_FLASH
    if (PART_IS_EXT(src)) {
#ifndef BUFFER_DECLARED
#define BUFFER_DECLARED
        static uint8_t buffer[FLASHBUFFER_SIZE] XALIGNED(4);
#endif
        if (wb_flash_erase(dst, dst_sector_offset, WOLFBOOT_SECTOR_SIZE) < 0) {
            ret = -1;
            goto out;
        }
        while (pos < WOLFBOOT_SECTOR_SIZE)  {
          len = copy_chunk_len(src, src_sector_offset + pos);
          if (len < 0) {
              ret = -1;
              goto out;
          }
          /* The chunk size need not divide the sector */
          if ((uint32_t)len > WOLFBOOT_SECTOR_SIZE - pos)
              len = (int)(WOLFBOOT_SECTOR_SIZE - pos);
          if (len > 0) {
              /* bypass decryption, copy encrypted data into swap if its external */
              if (dst->part == PART_SWAP && SWAP_EXT) {
                  if (ext_flash_read((uintptr_t)(src->hdr) + src_sector_offset +
                                       pos,
                                 (void *)buffer, len)
                          != len) {
                      ret = -1;
                      goto out;
                  }
              } else {
                  if (ext_flash_check_read((uintptr_t)(src->hdr) +
                                         src_sector_offset + pos,
                                     (void *)buffer, len)
                          != len) {
                      ret = -1;
                      goto out;
                  }
              }

              if (wb_flash_write(dst, dst_sector_offset + pos, buffer,
                  len) < 0) {
                  ret = -1;
                  goto out;
              }
            }
            pos += FLASHBUFFER_SIZE;
        }
        ret = pos;
        goto out;
    }
#endif
    if (wb_flash_erase(dst, dst_sector_offset, WOLFBOOT_SECTOR_SIZE) < 0) {
        ret = -1;
        goto out;
    }
    while (pos < WOLFBOOT_SECTOR_SIZE) {
        len = copy_chunk_len(src, src_sector_offset + pos);
        if (len < 0) {
            ret = -1;
            goto out;
        }
        /* The chunk size need not divide the sector */
        if ((uint32_t)len > WOLFBOOT_SECTOR_SIZE - pos)
            len = (int)(WOLFBOOT_SECTOR_SIZE - pos);
        if (len > 0) {
            uint8_t *orig = (uint8_t*)(src->hdr + src_sector_offset + pos);
            if (wb_flash_write(dst, dst_sector_offset + pos, orig,
                    len) < 0) {
                ret = -1;
                goto out;
            }
        }
        pos += FLASHBUFFER_SIZE;
    }
    ret = pos;
out:
#ifdef EXT_ENCRYPTED
    wolfBoot_zeroize(key, sizeof(key));
    wolfBoot_zeroize(nonce, sizeof(nonce));
#endif
    return ret;
}

#ifdef EXT_ENCRYPTED
static int RAMFUNCTION wolfBoot_backup_last_boot_sector(uint32_t sector)
{
    int ret = 0;
    uint32_t pos = 0;
    uint32_t src_sector_offset = (sector * WOLFBOOT_SECTOR_SIZE);
    uint32_t dst_sector_offset = 0;
    uint8_t key[ENCRYPT_KEY_SIZE];
    uint8_t nonce[ENCRYPT_NONCE_SIZE];
    uint32_t iv_counter;
    uint8_t block[ENCRYPT_BLOCK_SIZE], encrypted_block[ENCRYPT_BLOCK_SIZE];
    struct wolfBoot_image src[1], dst[1];

    wolfBoot_open_image(src, PART_BOOT);
    wolfBoot_open_image(dst, PART_SWAP);

    wolfBoot_printf("Copy sector %d (part %d->%d)\n",
        sector, src->part, dst->part);

    wolfBoot_get_encrypt_key(key, nonce);
    wolfBoot_printf("In function wolfBoot_backup_last_boot_sector (sector # %u)\n",
            sector);

    iv_counter = src_sector_offset;
    iv_counter /= ENCRYPT_BLOCK_SIZE;
    if (wolfBoot_initialize_encryption() < 0) {
        ret = -1;
        goto out;
    }
    /*
     * Preserve the IV sequence used by the source sector so that the staging
     * copy in SWAP can be decrypted with exactly the same keystream when it is
     * restored to BOOT.
     */
    wolfBoot_crypto_set_iv(nonce, iv_counter);

    /* Erase swap space */
    wb_flash_erase(dst, dst_sector_offset, WOLFBOOT_SECTOR_SIZE);
    if (PART_IS_EXT(dst)) {
        uint8_t *orig = (uint8_t *)(WOLFBOOT_PARTITION_BOOT_ADDRESS) +
            src_sector_offset;
        while (pos < WOLFBOOT_SECTOR_SIZE) {
            XMEMCPY(block, orig + pos, ENCRYPT_BLOCK_SIZE);
            crypto_encrypt(encrypted_block, block, ENCRYPT_BLOCK_SIZE);
            wb_flash_write(dst, dst_sector_offset + pos, encrypted_block, ENCRYPT_BLOCK_SIZE);
            pos += ENCRYPT_BLOCK_SIZE;
        }
        ret = 0;
    } else {
        ret = wolfBoot_copy_sector(src, dst, sector);
    }
out:
    wolfBoot_zeroize(key, sizeof(key));
    wolfBoot_zeroize(nonce, sizeof(nonce));
    return ret;
}
#else
#define wolfBoot_backup_last_boot_sector(sec) wolfBoot_copy_sector(boot, swap, sec)
#endif

#if !defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER)

#ifdef EXT_ENCRYPTED
#   define TRAILER_OFFSET_WORDS \
        ((ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE) / sizeof(uint32_t))
#else
#   define TRAILER_OFFSET_WORDS 0
#endif

#ifndef EXT_ENCRYPTED
/* Version of the BOOT sector that the final erase backed up to SWAP, -1 when
 * that copy holds no complete header with a version */
static int RAMFUNCTION wolfBoot_swap_backup_version(uint32_t *ver)
{
    static uint8_t hdr[IMAGE_HEADER_SIZE] XALIGNED(4);
    struct wolfBoot_image swap;
    uint8_t *field = NULL;

    wolfBoot_open_image(&swap, PART_SWAP);
#ifdef NVM_FLASH_ECC
    /* A read of erased ECC flash can fault */
    if (wb_flash_is_erased(&swap, 0, sizeof(hdr)) != 0)
        return -1;
#endif
#if defined(EXT_FLASH) && PARTN_IS_EXT(PART_SWAP)
    if (ext_flash_read((uintptr_t)swap.hdr, hdr, sizeof(hdr)) !=
            (int)sizeof(hdr))
        return -1;
#else
    memcpy(hdr, swap.hdr, sizeof(hdr));
#endif
    if ((WOLFBOOT_HDR_GET_U32(hdr) != WOLFBOOT_MAGIC) ||
        (wolfBoot_find_header(hdr + IMAGE_HEADER_OFFSET, HDR_VERSION,
            &field) != WOLFBOOT_HDR_U32_SZ) || (field == NULL)) {
        return -1;
    }
    *ver = wolfBoot_get_blob_version(hdr);
    return 0;
}

/* After a swap, UPDATE holds the image that was in BOOT: the swap was a
 * rollback unless it installed a newer image. A resume has no BOOT state to
 * go by, so UPDATE, possibly external, must hold an authentic image newer
 * than BOOT. A resume that restores the header sector takes the BOOT version
 * from the SWAP backup, complete before FINAL_FLAGS. An unknown version is
 * not a rollback. */
static int RAMFUNCTION wolfBoot_swap_was_rollback(int resume, int from_swap)
{
    struct wolfBoot_image img;
    uint32_t cur = 0;
    uint32_t ver;
    int known;

    known = (wolfBoot_open_image(&img, PART_UPDATE) == 0);
    if (known && resume) {
        known = (wolfBoot_verify_integrity(&img) == 0) &&
            (wolfBoot_verify_authenticity(&img) == 0);
    }
    if (known && from_swap)
        known = (wolfBoot_swap_backup_version(&cur) == 0);
    else if (known && (wolfBoot_open_image(&img, PART_BOOT) == 0))
        cur = wolfBoot_current_firmware_version();
    else
        known = 0;
    if (!known)
        return 0;
    ver = wolfBoot_update_firmware_version();
    return (ver > cur) || (!resume && (ver == cur));
}
#endif

#if defined(WOLFBOOT_SPLIT_FLAGS) && defined(EXT_ENCRYPTED) && \
    !defined(CUSTOM_ENCRYPT_KEY)
/* BOOT is internal under PARTITION_FLAGS_HOME: no external flash access */
static int RAMFUNCTION staging_magic_present(uintptr_t tmpBootPos)
{
    uintptr_t addr = (uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS + tmpBootPos +
        TRAILER_OFFSET_WORDS * sizeof(uint32_t);
    uint32_t word;
    memcpy(&word, (void*)addr, sizeof(word));
    return word == WOLFBOOT_MAGIC_TRAIL;
}
#endif

/**
 * @brief Finish a swap or resume its cleanup after a reset.
 * CUSTOM_PARTITION_TRAILER uses a separate finalization path.
 *
 * 1. Back up the staging sector in SWAP and mark UPDATE as FINAL_FLAGS.
 * 2. With split flags, erase the external progress flags while FINAL_FLAGS
 *    still records the swap in BOOT.
 * 3. Reset the BOOT trailer. The default encrypted key store stages the
 *    key, nonce and WOLFBOOT_MAGIC_TRAIL across this step.
 * 4. Restore the staging sector and set BOOT to TESTING, or SUCCESS after
 *    a rollback. A shared write-once trailer commits both states together.
 * 5. Clear the UPDATE trailer if it was not already cleared in step 2.
 *
 * The staging sector (tmpBootPos) is positioned right before the final sectors
 * that will be erased. When the states share BOOT without an atomic
 * trailer commit, a reset can lose FINAL_FLAGS before TESTING is written.
 *
 * The function can be called in two modes:
 * - Normal mode (resume=0): Initiates the swap and erase process
 * - Resume mode (resume=1): Checks if a swap was interrupted and completes it
 *
 * @param resume If 1, checks for interrupted swap and resumes it; if 0, starts
 * new swap
 * @param rollback 1 when the swap restored the previous image; a resume works
 * it out again
 * @return 0 on success, negative value if no swap needed or on error
 */
static int RAMFUNCTION wolfBoot_swap_and_final_erase(int resume, int rollback)
{
    struct wolfBoot_image boot[1];
    struct wolfBoot_image update[1];
    struct wolfBoot_image swap[1];
    uint8_t updateState = IMG_STATE_NEW;
    int swapDone = 0;
    /* Calculate position of staging sector - just before the final sectors
     * that store partition state */
    uintptr_t tmpBootPos = WOLFBOOT_PARTITION_SIZE - TRAILER_LEN -
        WOLFBOOT_SECTOR_SIZE;
    uint32_t tmpBuffer[TRAILER_OFFSET_WORDS + 1];
    int ret = 0;

#ifdef WOLFBOOT_SPLIT_FLAGS
    /* An ordinary boot returns here without touching external flash */
    if (resume) {
        trailer_read_unlock();
        ret = wolfBoot_get_partition_state(PART_UPDATE, &updateState);
        trailer_read_lock();
        if ((ret != 0) || (updateState != IMG_STATE_FINAL_FLAGS)) {
#if defined(EXT_ENCRYPTED) && !defined(CUSTOM_ENCRYPT_KEY)
            /* Clearing the BOOT trailer erases FINAL_FLAGS before the key is
             * restored: the staged key record still marks that window */
            if (!staging_magic_present(tmpBootPos))
#endif
            {
                return -1;
            }
        }
    }
#endif

    /* open partitions (ignore failure) */
    wolfBoot_open_image(boot, PART_BOOT);
    wolfBoot_open_image(update, PART_UPDATE);
    wolfBoot_open_image(swap, PART_SWAP);
    trailer_read_unlock();
    wolfBoot_get_partition_state(PART_UPDATE, &updateState);
    trailer_read_lock();

    /* Read the trailer from the staging sector to check if we're resuming an
     * interrupted operation */
#ifdef NVM_FLASH_ECC
    if (wb_flash_is_erased(boot, tmpBootPos, sizeof(tmpBuffer)) == 1)
        memset(tmpBuffer, FLASH_BYTE_ERASED, sizeof(tmpBuffer));
    else
#endif
    {
#if defined(EXT_FLASH) && PARTN_IS_EXT(PART_BOOT)
        ext_flash_read((uintptr_t)(boot->hdr + tmpBootPos), (void*)tmpBuffer,
            sizeof(tmpBuffer));
#else
        memcpy(tmpBuffer, boot->hdr + tmpBootPos, sizeof(tmpBuffer));
#endif
    }

    /* Check if the magic trailer exists - indicates an interrupted swap
     * operation */
    /* final swap and erase flag is WOLFBOOT_MAGIC_TRAIL */
    if (tmpBuffer[TRAILER_OFFSET_WORDS] == WOLFBOOT_MAGIC_TRAIL) {
        swapDone = 1;
    }
    /* If we're in resume mode but no swap was in progress, return */
    if ((resume == 1) && (swapDone == 0) &&
        (updateState != IMG_STATE_FINAL_FLAGS)
    ) {
        /* Keep the invariant that every exit scrubs the staging buffer */
        wolfBoot_zeroize(tmpBuffer, sizeof(tmpBuffer));
        return -1;
    }
#if !defined(ALLOW_DOWNGRADE) && !defined(DELTA_UPDATES) && \
    !defined(EXT_ENCRYPTED)
    /* A downgrade would look the same, a delta update keeps the patch in
     * UPDATE and encrypted headers need their IV mapping: those keep TESTING */
    if (resume == 1)
        rollback = wolfBoot_swap_was_rollback(1,
            tmpBootPos < IMAGE_HEADER_SIZE);
#endif

    hal_flash_unlock();
#ifdef EXT_FLASH
    ext_flash_unlock();
#endif

    /* If update state isn't set to FINAL_FLAGS, this is the first run of the function */
    /* IMG_STATE_FINAL_FLAGS allows re-entry without blowing away swap */
    if ((updateState != IMG_STATE_FINAL_FLAGS)
#if defined(WOLFBOOT_SPLIT_FLAGS) && defined(EXT_ENCRYPTED) && \
    !defined(CUSTOM_ENCRYPT_KEY)
        /* Resuming after the BOOT trailer clear: the staging sector holds the
         * key record and swap still holds its backup */
        && (swapDone == 0)
#endif
    ) {
        /* First, backup the staging sector (sector at tmpBootPos) into swap partition */
        /* This sector will be modified with the magic trailer, so we need to preserve it */
        ret = wolfBoot_backup_last_boot_sector(
            tmpBootPos / WOLFBOOT_SECTOR_SIZE);
        if (ret < 0) {
#ifdef EXT_FLASH
            ext_flash_lock();
#endif
            hal_flash_lock();
            wolfBoot_zeroize(tmpBuffer, sizeof(tmpBuffer));
            return ret;
        }
        wolfBoot_printf("Copied boot sector to swap\n");
        /* Mark update as being in final swap phase to allow resumption if power fails */
        wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_FINAL_FLAGS);
    }
#ifdef WOLFBOOT_SPLIT_FLAGS
    /* The sector flags are erased while FINAL_FLAGS still records this phase:
     * a power cut must not leave stale flags once BOOT and UPDATE move on */
    ret = wb_trailer_clear(update, PART_UPDATE);
    if (ret < 0) {
#ifdef EXT_FLASH
        ext_flash_lock();
#endif
        hal_flash_lock();
        wolfBoot_zeroize(tmpBuffer, sizeof(tmpBuffer));
        return ret;
    }
#endif
/* Under CUSTOM_ENCRYPT_KEY the key lives in the provider, not in the BOOT
 * flash trailer: wb_trailer_clear() does not touch it, so the
 * backup/restore round-trip is unnecessary.  Staging the provider's key
 * in plaintext in general BOOT flash would defeat the protected store,
 * and a read-only provider (one whose wolfBoot_set_encrypt_key always
 * fails, like the in-tree SNVM) would break every update and leave the
 * staged key in flash across reboots.  Skip both halves of the
 * round-trip in that configuration. */
#if defined(EXT_ENCRYPTED) && !defined(CUSTOM_ENCRYPT_KEY)
    wolfBoot_printf("In function wolfBoot_final_swap: swapDone = %d\n", swapDone);
    if (swapDone == 0) {
        /* For encrypted images: Get the encryption key and IV */
        ret = wolfBoot_get_encrypt_key((uint8_t*)tmpBuffer,
            (uint8_t*)&tmpBuffer[ENCRYPT_KEY_SIZE / sizeof(uint32_t)]);
        if (ret != 0) {
#ifdef EXT_FLASH
            ext_flash_lock();
#endif
            hal_flash_lock();
            wolfBoot_zeroize(tmpBuffer, sizeof(tmpBuffer));
            return ret;
        }
        /* Set the magic trailer in the buffer and write it to the staging sector */
        tmpBuffer[TRAILER_OFFSET_WORDS] = WOLFBOOT_MAGIC_TRAIL;

        wb_flash_erase(boot, tmpBootPos, WOLFBOOT_SECTOR_SIZE);
        wb_flash_write(boot, tmpBootPos, (void*)tmpBuffer, sizeof(tmpBuffer));
    }
#endif
#ifdef WOLFBOOT_SHARED_TRAILER
    /* Keep FINAL_FLAGS to resume; a rollback keeps BOOT TESTING as well */
    ret = rollback ? 0 : wolfBoot_flags_home_reset_boot();
#else
    /* Erase the last sector(s) of boot partition (where partition state is stored) */
    ret = wb_trailer_clear(boot, PART_BOOT);
#endif
    if (ret < 0) {
#ifdef EXT_FLASH
        ext_flash_lock();
#endif
        hal_flash_lock();
        wolfBoot_zeroize(tmpBuffer, sizeof(tmpBuffer));
        return ret;
    }

#if defined(EXT_ENCRYPTED) && !defined(CUSTOM_ENCRYPT_KEY)
    /* Initialize encryption with the saved key.  Only the default backend
     * needs this: under CUSTOM_ENCRYPT_KEY the provider holds the key
     * across the trailer clear (see the staging block above).  The default
     * backend manages the internal flash lock itself around the key write
     * (it ends with the flash locked), so call it with the flash locked
     * and re-unlock afterwards for the remaining writes. */
    hal_flash_lock();
    ret = wolfBoot_set_encrypt_key((uint8_t*)tmpBuffer,
        (uint8_t*)&tmpBuffer[ENCRYPT_KEY_SIZE / sizeof(uint32_t)]);
    if (ret != 0) {
#ifdef EXT_FLASH
        ext_flash_lock();
#endif
        wolfBoot_zeroize(tmpBuffer, sizeof(tmpBuffer));
        return ret;
    }
    hal_flash_unlock();
#endif
    /* Restore the original contents of the staging sector (with the magic trailer if encrypted) */
    if (tmpBootPos < boot->fw_size + IMAGE_HEADER_SIZE) {
        wolfBoot_printf("Restoring last boot sector from swap\n");
        ret = wolfBoot_copy_sector(swap, boot,
            tmpBootPos / WOLFBOOT_SECTOR_SIZE);
        if (ret < 0) {
#ifdef EXT_FLASH
            ext_flash_lock();
#endif
            hal_flash_lock();
            wolfBoot_zeroize(tmpBuffer, sizeof(tmpBuffer));
            return ret;
        }
    }
    else {
        wb_flash_erase(boot, tmpBootPos, WOLFBOOT_SECTOR_SIZE);
    }

    /* Mark boot partition as TESTING - this tells bootloader to fallback if
     * update fails. A rollback restores the confirmed image. */
#ifdef WOLFBOOT_SHARED_TRAILER
    /* FINAL_FLAGS stays set until this write replaces it */
    ret = wolfBoot_flags_home_set_boot(rollback ? IMG_STATE_SUCCESS :
        IMG_STATE_TESTING);
    if (ret < 0) {
#ifdef EXT_FLASH
        ext_flash_lock();
#endif
        hal_flash_lock();
        wolfBoot_zeroize(tmpBuffer, sizeof(tmpBuffer));
        return ret;
    }
#else
    wolfBoot_set_partition_state(PART_BOOT, rollback ? IMG_STATE_SUCCESS :
        IMG_STATE_TESTING);
#endif

#ifndef WOLFBOOT_SPLIT_FLAGS
    /* Erase the last sector(s) of update partition */
    /* This resets the update partition state to IMG_STATE_NEW */
    wb_trailer_clear(update, PART_UPDATE);
#endif

#ifdef EXT_FLASH
    ext_flash_lock();
#endif
    hal_flash_lock();

    wolfBoot_zeroize(tmpBuffer, sizeof(tmpBuffer));
    return 0;
}
#ifdef __CCRX__
#pragma section
#endif
#endif /* !DISABLE_BACKUP && !CUSTOM_PARTITION_TRAILER */

#if !defined(DISABLE_BACKUP) && defined(CUSTOM_PARTITION_TRAILER)
/* UPDATE states of a rollback: header versions are mixed during the swap, so
 * the direction is recorded when it starts. ROLLBACK, FINAL_FLAGS and
 * FINAL_ROLLBACK are reached from the previous state by programming only, so
 * they are written in place: a trailer rewrite could be cut half-way. */
#ifndef WOLFBOOT_FLAGS_INVERT
#define IMG_STATE_ROLLBACK       0x60
#define IMG_STATE_FINAL_ROLLBACK 0x20
#else
#define IMG_STATE_ROLLBACK       0x9F
#define IMG_STATE_FINAL_ROLLBACK 0xDF
#endif

/* Resetting the sector flags rewrites the custom trailer, once per flag:
 * UPDATE leaves UPDATING first, or a resumed swap would swap again the
 * sectors already reset. BOOT is set before: a cut in the reset then leaves
 * at worst an erased trailer, which reads as NEW. */
static int RAMFUNCTION wolfBoot_custom_trailer_final(int resume, int rollback)
{
    uint8_t updateState;
    uint32_t sector;

    if (resume) {
        if (wolfBoot_get_partition_state(PART_UPDATE, &updateState) != 0)
            return -1;
        if (updateState == IMG_STATE_FINAL_FLAGS)
            rollback = 0;
        else if (updateState == IMG_STATE_FINAL_ROLLBACK)
            rollback = 1;
        else
            return -1;
    }

    hal_flash_unlock();
#ifdef EXT_FLASH
    ext_flash_unlock();
#endif
    if (!resume) {
        wolfBoot_set_partition_state(PART_UPDATE,
            rollback ? IMG_STATE_FINAL_ROLLBACK : IMG_STATE_FINAL_FLAGS);
    }
    wolfBoot_set_partition_state(PART_BOOT,
        rollback ? IMG_STATE_SUCCESS : IMG_STATE_TESTING);
    for (sector = 0; (sector * WOLFBOOT_SECTOR_SIZE) < WOLFBOOT_PARTITION_SIZE;
            sector++)
        wolfBoot_set_update_sector_flag(sector, SECT_FLAG_NEW);
    wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_NEW);
#ifdef EXT_FLASH
    ext_flash_lock();
#endif
    hal_flash_lock();
    return 0;
}
#endif /* !DISABLE_BACKUP && CUSTOM_PARTITION_TRAILER */

#ifdef DELTA_UPDATES

    #ifndef DELTA_BLOCK_SIZE
    #   define DELTA_BLOCK_SIZE 1024
    #endif

    /* The per-sector fill loop advances in DELTA_BLOCK_SIZE steps, so a
     * sector that is not a multiple of the block size would be written
     * past the one-sector SWAP partition and misalign the resume path. */
    #if (WOLFBOOT_SECTOR_SIZE % DELTA_BLOCK_SIZE) != 0
    #error "Delta update: WOLFBOOT_SECTOR_SIZE % DELTA_BLOCK_SIZE != 0"
    #endif

static inline uint32_t wb_delta_im2n(uint32_t val)
{
#ifdef BIG_ENDIAN_ORDER
    return (((val & 0x000000FFU) << 24) |
            ((val & 0x0000FF00U) << 8) |
            ((val & 0x00FF0000U) >> 8) |
            ((val & 0xFF000000U) >> 24));
#else
    return val;
#endif
}

static int delta_size_valid(uint32_t size)
{
    return size != 0 && size <= MAX_UPDATE_SIZE;
}

static int wolfBoot_delta_update(struct wolfBoot_image *boot,
    struct wolfBoot_image *update, struct wolfBoot_image *swap, int inverse,
    int resume)
{
    int sector = 0;
    int ret;
    int copy_ret;
    uint8_t flag;
    uint8_t delta_blk[DELTA_BLOCK_SIZE] XALIGNED_STACK(4);
    uint32_t *img_offset;
    uint32_t *img_size;
    uint32_t delta_img_offset = 0;
    uint32_t delta_img_size = 0;
    uint32_t total_size;
    uint32_t base_size;
    WB_PATCH_CTX ctx;
    uint32_t cur_v, upd_v, delta_base_v;
#ifdef EXT_ENCRYPTED
    uint8_t key[ENCRYPT_KEY_SIZE];
    uint8_t nonce[ENCRYPT_NONCE_SIZE];
    uint8_t enc_blk[DELTA_BLOCK_SIZE];
#endif
    uint16_t delta_base_hash_sz;
    uint8_t *delta_base_hash;
    uint16_t base_hash_sz;
    uint8_t *base_hash;

    base_size = boot->fw_size;
    if (base_size == 0) {
        if ((boot->hdr != NULL) &&
                (*((uint32_t *)boot->hdr) != WOLFBOOT_MAGIC)) {
            /* Resume after powerfail can leave the boot header erased. */
            boot->fw_size = WOLFBOOT_PARTITION_SIZE - IMAGE_HEADER_SIZE;
            base_size = MAX_UPDATE_SIZE;
        } else {
            return -1;
        }
    }

    /* Use biggest size for the swap */
    total_size = base_size + IMAGE_HEADER_SIZE;
    if ((update->fw_size + IMAGE_HEADER_SIZE) > total_size)
            total_size = update->fw_size + IMAGE_HEADER_SIZE;

    hal_flash_unlock();
#ifdef EXT_FLASH
    ext_flash_unlock();
#endif
    /* Read encryption key/IV before starting the update */
#ifdef EXT_ENCRYPTED
    wolfBoot_get_encrypt_key(key, nonce);
#endif
    if (wolfBoot_get_delta_info(PART_UPDATE, inverse, &img_offset, &img_size,
                &delta_base_hash, &delta_base_hash_sz) < 0) {
        ret = -1;
        goto out;
    }
    delta_img_size = wb_delta_im2n(*img_size);
    if (inverse) {
        delta_img_offset = wb_delta_im2n(*img_offset);
    } else {
        delta_img_offset = IMAGE_HEADER_SIZE;
    }
    cur_v = wolfBoot_current_firmware_version();
    upd_v = wolfBoot_update_firmware_version();
    delta_base_v = wolfBoot_get_diffbase_version(PART_UPDATE);

    if (delta_base_hash_sz != WOLFBOOT_SHA_DIGEST_SIZE) {
        if (delta_base_hash_sz == 0) {
            wolfBoot_printf("Warning: delta update: Base hash not found in image\n");
            delta_base_hash = NULL;
        } else {
            wolfBoot_printf("Error: delta update: Base hash size mismatch"
                    " (size: %x expected %x)\n", delta_base_hash_sz,
                    WOLFBOOT_SHA_DIGEST_SIZE);
            ret = -1;
            goto out;
        }
    }

#if defined(WOLFBOOT_HASH_SHA256)
    base_hash_sz = wolfBoot_find_header(boot->hdr + IMAGE_HEADER_OFFSET,
            HDR_SHA256, &base_hash);
#elif defined(WOLFBOOT_HASH_SHA384)
    base_hash_sz = wolfBoot_find_header(boot->hdr + IMAGE_HEADER_OFFSET,
            HDR_SHA384, &base_hash);
#elif defined(WOLFBOOT_HASH_SHA3_384)
    base_hash_sz = wolfBoot_find_header(boot->hdr + IMAGE_HEADER_OFFSET,
            HDR_SHA3_384, &base_hash);
#elif defined(WOLFBOOT_HASH_SM3)
    base_hash_sz = wolfBoot_find_header(boot->hdr + IMAGE_HEADER_OFFSET,
            HDR_SM3, &base_hash);
#else
    #error "Delta update: Fatal error, no hash algorithm defined!"
#endif

    if (inverse) {
        /* Fallback path: accept the delta when resuming or when the base image
         * matches the recorded diff origin. */
        if (resume ||
            ((cur_v == upd_v) && (delta_base_v <= cur_v)) ||
            ((cur_v == delta_base_v) && (upd_v >= cur_v))) {
            ret = wb_patch_init(&ctx, boot->hdr, boot->fw_size +
                    IMAGE_HEADER_SIZE, update->hdr + delta_img_offset,
                    delta_img_size);
        } else {
            wolfBoot_printf("Delta version check failed! "
                "Cur 0x%x, Upd 0x%x, Delta 0x%x\n",
                cur_v, upd_v, delta_base_v);
            ret = -1;
        }
    } else {
        if (!resume && (cur_v != delta_base_v)) {
            /* Wrong base image version, cannot apply delta patch */
            wolfBoot_printf("Delta Base 0x%x != Cur 0x%x\n",
                cur_v, delta_base_v);
            ret = -1;
        } else if (!resume && delta_base_hash &&
                ((base_hash == NULL) ||
                 (base_hash_sz != WOLFBOOT_SHA_DIGEST_SIZE) ||
                 (wolfBoot_hardened_CT_compare(base_hash, delta_base_hash,
                    WOLFBOOT_SHA_DIGEST_SIZE) != 0))) {
            /* Wrong or missing base image digest, cannot apply delta patch */
            wolfBoot_printf("Delta Base hash mismatch\n");
            ret = -1;
        } else {
            ret = wb_patch_init(&ctx, boot->hdr, boot->fw_size + IMAGE_HEADER_SIZE,
                    update->hdr + delta_img_offset, delta_img_size);
        }
    }
    if (ret < 0)
        goto out;

    while((sector * WOLFBOOT_SECTOR_SIZE) < (int)total_size) {
        int flag_ret = wolfBoot_get_update_sector_flag(sector, &flag);
        if (sector_flag_read_failed(flag_ret)) {
            ret = -1;
            goto out;
        }
        if ((flag_ret != 0) || (flag == SECT_FLAG_NEW)) {
            uint32_t len = 0;
            if (wb_flash_erase(swap, 0, WOLFBOOT_SECTOR_SIZE) < 0) {
                ret = -1;
                goto out;
            }
            while (len < WOLFBOOT_SECTOR_SIZE) {
                ret = wb_patch(&ctx, delta_blk, DELTA_BLOCK_SIZE);
                /* Reject a truncated or oversized first block before
                 * marking SWAP ready or touching the installed image. */
                if (sector == 0 && len == 0 &&
                        (ret < (int)IMAGE_HEADER_OFFSET ||
                         !delta_size_valid(wolfBoot_image_size(delta_blk)))) {
                    ret = -1;
                    goto out;
                }
                if (ret > 0) {
#ifdef EXT_ENCRYPTED
                    uint32_t iv_counter = sector * WOLFBOOT_SECTOR_SIZE + len;
                    int wr_ret;
                    if (wolfBoot_initialize_encryption() < 0) {
                        ret = -1;
                        goto out;
                    }
                    iv_counter /= ENCRYPT_BLOCK_SIZE;
                    /* Encrypt + send */
                    wolfBoot_crypto_set_iv(nonce, iv_counter);
                    crypto_encrypt(enc_blk, delta_blk, ret);
                    wr_ret = ext_flash_write(
                            (uint32_t)(WOLFBOOT_PARTITION_SWAP_ADDRESS + len),
                            enc_blk, ret);
                    if (wr_ret < 0) {
                        ret = wr_ret;
                        goto out;
                    }
#else
                    int wr_ret;
                    wr_ret = wb_flash_write(swap, len, delta_blk, ret);
                    if (wr_ret < 0) {
                        ret = wr_ret;
                        goto out;
                    }
#endif
                    len += ret;
                } else if (ret == 0) {
                    break;
                } else
                    goto out;
            }
            flag = SECT_FLAG_SWAPPING;
            if (sector_flag_write_failed(sector, flag)) {
                ret = -1;
                goto out;
            }
        } else {
            uint32_t len = 0;
            /* On resume BOOT may already be erased. Validate the actual
             * staged header, not output replayed from the damaged base. */
            if (sector == 0 && flag == SECT_FLAG_SWAPPING) {
                uint8_t hdr[IMAGE_HEADER_OFFSET] XALIGNED_STACK(4);
                ret = -1;
#ifdef NVM_FLASH_ECC
                if (wb_flash_is_erased(swap, 0, sizeof(hdr)) != 0)
                    goto out;
#endif
#if defined(EXT_FLASH) && PARTN_IS_EXT(PART_SWAP)
#ifdef EXT_ENCRYPTED
                if (wolfBoot_initialize_encryption() < 0)
                    goto out;
                wolfBoot_crypto_set_iv(nonce, 0);
#endif
                if (ext_flash_check_read((uintptr_t)swap->hdr, hdr,
                        sizeof(hdr)) != (int)sizeof(hdr))
                    goto out;
#else
                memcpy(hdr, swap->hdr, sizeof(hdr));
#endif
                if (!delta_size_valid(wolfBoot_image_size(hdr)))
                    goto out;
            }
            /* Consume one sector to advance the patch stream. */
            while (len < WOLFBOOT_SECTOR_SIZE) {
                ret = wb_patch(&ctx, delta_blk, DELTA_BLOCK_SIZE);
                if (ret == 0)
                    break;
                if (ret < 0)
                    goto out;
                len += ret;
            }
        }
        if (flag == SECT_FLAG_SWAPPING) {
           copy_ret = wolfBoot_copy_sector(swap, boot, sector);
           if (copy_ret < 0) {
               ret = -1;
               goto out;
           }
           flag = SECT_FLAG_UPDATED;
           if ((((sector + 1) * WOLFBOOT_SECTOR_SIZE) < WOLFBOOT_PARTITION_SIZE)
                   && sector_flag_write_failed(sector, flag)) {
               ret = -1;
               goto out;
           }
        }
        if (sector == 0) {
            /* New total image size after first sector is patched */
            uint32_t update_size;
            hal_flash_lock();
            update_size =
                wolfBoot_image_size((uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS);
            hal_flash_unlock();
            if (!delta_size_valid(update_size)) {
                ret = -1;
                goto out;
            }
            /* The header is authoritative after sector 0: stop at the
             * reconstructed size, and erase any remaining image sectors. */
            total_size = update_size + IMAGE_HEADER_SIZE;

        }
        sector++;
    }
    ret = 0;
    /* erase up to the trailer sectors */
    while((sector * WOLFBOOT_SECTOR_SIZE) < WOLFBOOT_PARTITION_SIZE -
        TRAILER_LEN) {
        wb_flash_erase(boot, sector * WOLFBOOT_SECTOR_SIZE, WOLFBOOT_SECTOR_SIZE);
        sector++;
    }
out:
#ifdef EXT_ENCRYPTED
    wolfBoot_zeroize(key, sizeof(key));
    wolfBoot_zeroize(nonce, sizeof(nonce));
#endif
#ifdef EXT_FLASH
    ext_flash_lock();
#endif
    hal_flash_lock();

#if !defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER)
    /* start re-entrant final erase, return code is only for resumption in
     * wolfBoot_start */
    if (ret == 0) {
        wolfBoot_swap_and_final_erase(0, 0);
    }
#endif
    /* encryption key was not erased, will be erased by success */
    return ret;
}

#endif


#ifdef WOLFBOOT_ARMORED
#    if defined(__GNUC__) && !defined(__clang__)
#        pragma GCC push_options
#        pragma GCC optimize("O0")
#    elif defined(__clang__)
#        pragma clang optimize off
#    elif defined(__IAR_SYSTEMS_ICC__)
#        pragma optimize=none
#    endif
#endif

#ifdef WOLFBOOT_COMPRESSED_UPDATE

/* Programmed in whole chunks at an aligned offset, so no flash word is ever
 * written twice between erases. A multiple of every programming unit in the
 * tree, the widest being the STM32H7's 32 bytes. */
#define COMPRESSED_WRITE_CHUNK 256

#if (WOLFBOOT_SECTOR_SIZE % COMPRESSED_WRITE_CHUNK) != 0
    #error "WOLFBOOT_SECTOR_SIZE must be a multiple of COMPRESSED_WRITE_CHUNK"
#endif
#if (COMPRESSED_WRITE_CHUNK % WOLFBOOT_FLASH_WRITE_UNIT) != 0
    #error "COMPRESSED_WRITE_CHUNK must be a multiple of WOLFBOOT_FLASH_WRITE_UNIT"
#endif

/* Two windows, so a back-reference is always resident; see src/gzip.c. */
static uint8_t compressed_window[
    GZIP_SINK_BUF_SIZE(WOLFBOOT_COMPRESSED_WINDOW_BITS)];

struct compressed_install {
    struct wolfBoot_image *boot;
    uint32_t next_off;     /* where the next programmed chunk lands */
    uint32_t erased_upto;  /* BOOT erased below this */
    uint32_t marked_upto;  /* sectors below this recorded as installed */
    uint32_t skip_upto;    /* output below this survived an earlier attempt */
    uint32_t pend_len;
    uint8_t  pend[COMPRESSED_WRITE_CHUNK];
};

static int compressed_emit(struct compressed_install *ci)
{
    uint32_t end = ci->next_off + ci->pend_len;
    uint32_t len = WB_UNIT_ROUNDUP(ci->pend_len);

    while (ci->erased_upto < end) {
        if (wb_flash_erase(ci->boot, ci->erased_upto, WOLFBOOT_SECTOR_SIZE)
                != 0) {
            return -1;
        }
        ci->erased_upto += WOLFBOOT_SECTOR_SIZE;
    }
    /* An image rarely ends on a write unit, and flash that programs whole
     * units only (NVM_FLASH_ECC) rejects a partial one. */
    memset(ci->pend + ci->pend_len, FLASH_BYTE_ERASED, len - ci->pend_len);
    if (wb_flash_write(ci->boot, ci->next_off, ci->pend, (int)len) != 0) {
        return -1;
    }
    ci->next_off = end;
    ci->pend_len = 0;
    /* Record a destination sector only once every byte of it is programmed,
     * so a resume never starts inside a half-written sector. */
    while ((ci->marked_upto + WOLFBOOT_SECTOR_SIZE) <= ci->next_off) {
        if (sector_flag_write_failed(
                (uint16_t)(ci->marked_upto / WOLFBOOT_SECTOR_SIZE),
                SECT_FLAG_UPDATED)) {
            return -1;
        }
        ci->marked_upto += WOLFBOOT_SECTOR_SIZE;
    }
    return 0;
}

/* Sink for the inflater: buffers into aligned chunks, erasing each sector
 * the first time it is reached. The decoder emits strictly forward and
 * once only, so a sector is never revisited. */
static int compressed_sink_write(void *ctx, uint32_t off, const uint8_t *buf,
    uint32_t len)
{
    struct compressed_install *ci = (struct compressed_install *)ctx;
    uint32_t n;

    /* Already programmed by an interrupted attempt. It still has to be
     * inflated, to rebuild the decoder's window, but not written back. */
    if (off < ci->skip_upto) {
        n = ci->skip_upto - off;
        if (n >= len) {
            return 0;
        }
        buf += n;
        len -= n;
    }
    while (len > 0) {
        n = (uint32_t)sizeof(ci->pend) - ci->pend_len;
        if (n > len) {
            n = len;
        }
        memcpy(ci->pend + ci->pend_len, buf, n);
        ci->pend_len += n;
        buf += n;
        len -= n;
        if (ci->pend_len == (uint32_t)sizeof(ci->pend)) {
            if (compressed_emit(ci) != 0) {
                return -1;
            }
        }
    }
    return 0;
}

#ifdef EXT_FLASH
/* An external container is not addressable, so it is pulled in through the
 * same reader the image hasher uses. */
static int compressed_src_read(void *ctx, uint32_t off, uint8_t *buf,
    uint32_t len)
{
    struct wolfBoot_image *img = (struct wolfBoot_image *)ctx;

    if (ext_flash_check_read((uintptr_t)img->fw_base + off, buf, (int)len)
            != (int)len) {
        return -1;
    }
    return 0;
}
#endif

/* Inflate the update partition into the boot partition, returning the number
 * of bytes installed or -1. The payload is a complete signed image, so what
 * lands in BOOT is an ordinary wolfBoot partition that the normal boot path
 * verifies; this step does not have to be trusted for the installed image to
 * be authentic. */
static int wolfBoot_inflate_update(struct wolfBoot_image *update,
    struct wolfBoot_image *boot, uint32_t uncompressed_sz,
    uint32_t window_bits)
{
    static struct compressed_install ci;
    uint32_t out_len = 0;
    uint32_t sector = 0;
    uint8_t flag;
    int ret;

    memset(&ci, 0, sizeof(ci));
    ci.boot = boot;

    /* Resume at the first destination sector not recorded as installed. */
    while (((sector + 1) * WOLFBOOT_SECTOR_SIZE) <= uncompressed_sz) {
        flag = SECT_FLAG_NEW;
        ret = wolfBoot_get_update_sector_flag((uint16_t)sector, &flag);
        if (sector_flag_read_failed(ret)) {
            return -1;
        }
        if (ret != 0) {
            break;
        }
        if (flag != SECT_FLAG_UPDATED) {
            break;
        }
        sector++;
    }
    ci.skip_upto = sector * WOLFBOOT_SECTOR_SIZE;
    ci.next_off = ci.skip_upto;
    ci.erased_upto = ci.skip_upto;
    ci.marked_upto = ci.skip_upto;
    if (ci.skip_upto > 0) {
        wolfBoot_printf("Resuming install at 0x%lx\n",
            (unsigned long)ci.skip_upto);
    }

    wolfBoot_printf("Inflating %lu bytes to %lu...\n",
        (unsigned long)update->fw_size, (unsigned long)uncompressed_sz);

#ifdef EXT_FLASH
    if (PART_IS_EXT(update)) {
        ret = wolfBoot_gunzip_sink(NULL, update->fw_size,
            compressed_src_read, update, compressed_window, window_bits,
            compressed_sink_write, &ci, uncompressed_sz, &out_len);
    }
    else
#endif
    {
        ret = wolfBoot_gunzip_sink(update->fw_base, update->fw_size,
            NULL, NULL, compressed_window, window_bits,
            compressed_sink_write, &ci, uncompressed_sz, &out_len);
    }
    if (ret != 0) {
        wolfBoot_printf("Inflate failed (%d)\n", ret);
        return -1;
    }
    /* The gzip trailer binds out_len; this binds it to the manifest. */
    if (out_len != uncompressed_sz) {
        wolfBoot_printf("Inflated %lu bytes, manifest says %lu\n",
            (unsigned long)out_len, (unsigned long)uncompressed_sz);
        return -1;
    }
    if (ci.pend_len > 0) {
        if (compressed_emit(&ci) != 0) {
            return -1;
        }
    }
    return (int)ci.next_off;
}

#endif /* WOLFBOOT_COMPRESSED_UPDATE */
#ifdef __CCRX__
#pragma section FRAM
#endif
static uint32_t wolfBoot_get_total_size(struct wolfBoot_image* boot,
    struct wolfBoot_image* update)
{
    uint32_t total_size = 0;

    /* Use biggest size for the swap */
    total_size = boot->fw_size + IMAGE_HEADER_SIZE;
    if ((update->fw_size + IMAGE_HEADER_SIZE) > total_size)
        total_size = update->fw_size + IMAGE_HEADER_SIZE;

    return total_size;
}

#if !defined(DISABLE_BACKUP) && !defined(DELTA_UPDATES) && \
    !defined(WOLFBOOT_SKIP_BOOT_VERIFY)
#ifndef ALLOW_DOWNGRADE
/* Read a little-endian u32 from header octets */
static uint32_t wolfBoot_hdr_le32(const uint8_t* p)
{
    return (uint32_t)(p[0] & 0xFFU) | ((uint32_t)(p[1] & 0xFFU) << 8) |
           ((uint32_t)(p[2] & 0xFFU) << 16) | ((uint32_t)(p[3] & 0xFFU) << 24);
}
#endif

/* Read the UPDATE image size from the copy of UPDATE sector 0 in SWAP. Used to
 * resume a swap after a power cut during the BOOT->UPDATE copy of sector 0,
 * which erases the UPDATE header. */
static uint32_t wolfBoot_swap_update_size(int fallback_allowed)
{
    struct wolfBoot_image swap;
    /* Magic, image size, version TLV */
    uint8_t               hdr[16] XALIGNED(4) = {0};
    uint32_t              size;
    uint8_t               flag = SECT_FLAG_NEW;
#if defined(EXT_ENCRYPTED) && defined(EXT_FLASH) && PARTN_IS_EXT(PART_SWAP)
    uint8_t key[ENCRYPT_KEY_SIZE];
    uint8_t nonce[ENCRYPT_NONCE_SIZE];
#endif

    if ((wolfBoot_get_update_sector_flag(0, &flag) != 0) ||
        (flag != SECT_FLAG_SWAPPING)) {
        return 0;
    }
    wolfBoot_open_image(&swap, PART_SWAP);
#ifdef NVM_FLASH_ECC
    /* A read of erased ECC flash can fault */
    if (wb_flash_is_erased(&swap, 0, sizeof(hdr)) != 0) {
        return 0;
    }
#endif
#if defined(EXT_FLASH) && PARTN_IS_EXT(PART_SWAP)
#ifdef EXT_ENCRYPTED
    /* External SWAP holds the sector still encrypted as at UPDATE offset 0,
     * with the normal IV mapping */
    if (wolfBoot_initialize_encryption() < 0) {
        return 0;
    }
    wolfBoot_get_encrypt_key(key, nonce);
    wolfBoot_enable_fallback_iv(0);
    wolfBoot_crypto_set_iv(nonce, 0);
    ext_flash_check_read((uintptr_t)swap.hdr, hdr, sizeof(hdr));
    wolfBoot_zeroize(key, sizeof(key));
    wolfBoot_zeroize(nonce, sizeof(nonce));
#else
    ext_flash_read((uintptr_t)swap.hdr, hdr, sizeof(hdr));
#endif
#else
    /* Internal SWAP holds the sector as plaintext, also in encrypted builds */
    memcpy(hdr, swap.hdr, sizeof(hdr));
#endif
    size = wolfBoot_image_size(hdr);
    if ((WOLFBOOT_HDR_GET_U32(hdr) != WOLFBOOT_MAGIC) ||
        (size > MAX_UPDATE_SIZE)) {
        return 0;
    }
#ifndef ALLOW_DOWNGRADE
    /* Block rollback unless falling back */
    if ((fallback_allowed == 0) &&
        ((wolfBoot_hdr_le32(hdr + 8) !=
          (HDR_VERSION | ((uint32_t)WOLFBOOT_HDR_U32_SZ << 16))) ||
         (wolfBoot_hdr_le32(hdr + 12) <=
          wolfBoot_current_firmware_version()))) {
        return 0;
    }
#else
    (void)fallback_allowed;
#endif
    return size;
}
#else
/* SWAP doesn't hold a copy of the UPDATE header for these cases */
#define wolfBoot_swap_update_size(fallback_allowed) 0
#endif

#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
/* Record a failure according to image verification flags */
static void RAMFUNCTION wolfBoot_record_verify_failure(uint8_t phase,
        uint8_t part, struct wolfBoot_image *img)
{
    uint8_t cause;
    uint32_t version;
    if (!img->hdr_ok)
        cause = WOLFBOOT_FAILURE_CAUSE_HEADER;
    else if (!img->sha_ok)
        cause = WOLFBOOT_FAILURE_CAUSE_HASH;
    else
        cause = WOLFBOOT_FAILURE_CAUSE_SIGNATURE;
    version = img->hdr_ok ? wolfBoot_get_image_version(part) : 0;
    wolfBoot_record_failure(phase, cause, part, version);
}
#endif

static int RAMFUNCTION wolfBoot_update(int fallback_allowed)
{
    uint32_t total_size = 0;
    const uint32_t sector_size = WOLFBOOT_SECTOR_SIZE;
    uint32_t sector = 0;
    int ret = 0;
    /* we need to pre-set flag to SECT_FLAG_NEW in case magic hasn't been set
     * on the update partition as part of the delta update direction check. if
     * magic has not been set flag will have an un-determined value when we go
     * to check it */
    uint8_t flag = SECT_FLAG_NEW;
    struct wolfBoot_image boot, update;
#ifndef DISABLE_BACKUP
    struct wolfBoot_image swap;
#endif
    uint16_t update_type;
#ifndef DISABLE_BACKUP
    /* Only the swap loop exchanges the two sizes. */
    uint32_t fw_size;
#endif
#ifndef DISABLE_BACKUP
    uint32_t size;
#endif
#if defined(DELTA_UPDATES)
    int inverse = 0;
#endif
    int fallback_image = 0;
#ifdef WOLFBOOT_COMPRESSED_UPDATE
    uint32_t comp_size = 0;
    uint32_t comp_window = 0;
    int comp = 0;
#endif
#ifndef DISABLE_BACKUP
    int rollback_needed = 0;
    int bootStateRet = -1;
    uint8_t bootState = 0;
#endif
    int copy_ret = 0;
#if defined(DISABLE_BACKUP) && defined(EXT_ENCRYPTED)
    uint8_t key[ENCRYPT_KEY_SIZE];
    uint8_t nonce[ENCRYPT_NONCE_SIZE];
#endif
#ifdef DELTA_UPDATES
    uint8_t st;
    int resume = 0;
    int stateRet = -1;
#endif
    uint32_t cur_ver, upd_ver;

    wolfBoot_printf("Starting Update (fallback allowed %d)\n",
        fallback_allowed);

    /* No Safety check on open: we might be in the middle of a broken update */
    {
        int update_open;
#ifdef EXT_ENCRYPTED
        /* Start with the standard IV mapping for every fresh update attempt. */
        wolfBoot_enable_fallback_iv(0);
#endif
        update_open = wolfBoot_open_image(&update, PART_UPDATE);
#ifdef EXT_ENCRYPTED
        if (update_open < 0) {
            int prev = wolfBoot_enable_fallback_iv(1);
            (void)prev;
            update_open = wolfBoot_open_image(&update, PART_UPDATE);
            if (update_open >= 0) {
                fallback_image = 1;
            }
        }
#endif
        if (update_open < 0) {
            /* A power cut mid-swap may have erased the UPDATE header, try to
             * resume using the copy in SWAP */
            trailer_read_unlock();
            update.fw_size = wolfBoot_swap_update_size(fallback_allowed);
            trailer_read_lock();
            if (update.fw_size == 0) {
#ifdef EXT_ENCRYPTED
                wolfBoot_enable_fallback_iv(0);
#endif
                return -1;
            }
        }
#ifdef EXT_ENCRYPTED
        wolfBoot_enable_fallback_iv(fallback_image);
#endif
        wolfBoot_open_image(&boot, PART_BOOT);
#ifndef DISABLE_BACKUP
        wolfBoot_open_image(&swap, PART_SWAP);
#endif

#if defined(EXT_ENCRYPTED) && defined(DELTA_UPDATES)
        wolfBoot_printf("Update partition fallback image: %d\n", fallback_image);
        if (fallback_image)
            inverse = 1;
#endif
    }

    /* get total size */
#ifdef WOLFBOOT_COMPRESSED_UPDATE
    /* The inflated payload is a complete signed image, so its length is the
     * whole of what BOOT will hold. */
    comp = wolfBoot_image_compression(&update, &comp_size, &comp_window);
    if (comp < 0) {
        wolfBoot_printf("Update carries an unusable compression tag\n");
        return -1;
    }
    if (comp == 0) {
        wolfBoot_printf("COMPRESSED_UPDATE: update is not compressed\n");
        return -1;
    }
    if (comp_window != WOLFBOOT_COMPRESSED_WINDOW_BITS) {
        /* The window sizes this build's buffer, so a mismatch cannot be
         * decoded here even though the image is otherwise valid. */
        wolfBoot_printf("Image window 2^%lu, this build has 2^%d\n",
            (unsigned long)comp_window, WOLFBOOT_COMPRESSED_WINDOW_BITS);
        return -1;
    }
    if ((comp_size <= IMAGE_HEADER_SIZE) ||
            (comp_size > (MAX_UPDATE_SIZE + IMAGE_HEADER_SIZE))) {
        wolfBoot_printf("Inflated size %lu does not fit the boot partition\n",
            (unsigned long)comp_size);
        return -1;
    }
    total_size = comp_size;
#else
    total_size = wolfBoot_get_total_size(&boot, &update);
#endif
    if (total_size <= IMAGE_HEADER_SIZE) {
        wolfBoot_printf("Image total size %u invalid!\n", total_size);
        return -1;
    }
    /* In case this is a new update, do the required
     * checks on the firmware update
     * before starting the swap
     */
    update_type = wolfBoot_get_image_type(PART_UPDATE);

    cur_ver = wolfBoot_current_firmware_version();
    upd_ver = wolfBoot_update_firmware_version();
    trailer_read_unlock();
#ifndef DISABLE_BACKUP
    bootStateRet = wolfBoot_get_partition_state(PART_BOOT, &bootState);
#if defined(EXT_ENCRYPTED) || defined(CUSTOM_PARTITION_TRAILER)
    /* Compared before the swap moves the headers: a custom trailer records
     * the result, and encrypted headers are not re-read after the swap */
    if ((bootStateRet == 0) && (bootState == IMG_STATE_TESTING) &&
        (fallback_allowed != 0) && (cur_ver >= upd_ver)) {
        rollback_needed = 1;
    }
#endif
#endif

    /* An unreadable flag could make a half-done swap look new */
    if (sector_flag_read_failed(wolfBoot_get_update_sector_flag(0, &flag))) {
        trailer_read_lock();
        return -1;
    }
#if !defined(DISABLE_BACKUP) && defined(CUSTOM_PARTITION_TRAILER)
    if (flag != SECT_FLAG_NEW) {
        uint8_t updateState;
        rollback_needed = (wolfBoot_get_partition_state(PART_UPDATE,
            &updateState) == 0) && (updateState == IMG_STATE_ROLLBACK);
    }
#endif
    trailer_read_lock();
    /* Check the first sector to detect interrupted update */
    if (flag == SECT_FLAG_NEW) {
        if (((update_type & HDR_IMG_TYPE_PART_MASK) != HDR_IMG_TYPE_APP) ||
            ((update_type & HDR_IMG_TYPE_AUTH_MASK) != HDR_IMG_TYPE_AUTH)) {
            wolfBoot_printf("Update type invalid 0x%x!=0x%x\n",
                update_type, HDR_IMG_TYPE_AUTH);
            return -1;
        }
        if (update.fw_size > MAX_UPDATE_SIZE) {
            wolfBoot_printf("Invalid update size %u\n", update.fw_size);
            return -1;
        }
        if (!fallback_image) {
            if (!update.hdr_ok
                    || (wolfBoot_verify_integrity(&update) < 0)
                    || (wolfBoot_verify_authenticity(&update) < 0)) {
                wolfBoot_printf("Update verify failed: Hdr %d, Hash %d, Sig %d\n",
                    update.hdr_ok, update.sha_ok, update.signature_ok);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
                wolfBoot_record_verify_failure(WOLFBOOT_FAILURE_PHASE_UPDATE,
                    PART_UPDATE, &update);
#endif
                return -1;
            }
        } else {
#ifdef EXT_ENCRYPTED
            int prev = wolfBoot_force_fallback_iv(1);
#endif
            if (!update.hdr_ok
                    || (wolfBoot_verify_integrity(&update) < 0)
                    || (wolfBoot_verify_authenticity(&update) < 0)) {
#ifdef EXT_ENCRYPTED
                wolfBoot_force_fallback_iv(prev);
#endif
                wolfBoot_printf("Update verify failed: Hdr %d, Hash %d, Sig %d\n",
                    update.hdr_ok, update.sha_ok, update.signature_ok);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
                wolfBoot_record_verify_failure(WOLFBOOT_FAILURE_PHASE_UPDATE,
                    PART_UPDATE, &update);
#endif
                return -1;
            }
#ifdef EXT_ENCRYPTED
            wolfBoot_force_fallback_iv(prev);
#endif
        }
        PART_SANITY_CHECK(&update);


        wolfBoot_printf("Versions: Current 0x%x, Update 0x%x\n",
            cur_ver, upd_ver);

#ifndef ALLOW_DOWNGRADE
        {
            uint32_t fb_ok = (fallback_allowed == 1);
            VERIFY_VERSION_ALLOWED(fb_ok);
            (void)fb_ok;
        }
        if ((fallback_allowed == 0) && (cur_ver >= upd_ver)) {
            wolfBoot_printf("Update version not allowed\n");
            return -1;
        }
#endif
    }

#ifdef DELTA_UPDATES
    if (cur_ver > upd_ver)
        inverse = 1;

    if ((update_type & 0x00F0) == HDR_IMG_TYPE_DIFF) {
        /* if magic isn't set stateRet will be -1 but that means we're on a
         * fresh partition and aren't resuming */
        trailer_read_unlock();
        stateRet = wolfBoot_get_partition_state(PART_UPDATE, &st);
        trailer_read_lock();

        /* if we've already written a sector or we've mangled the boot partition
         * header we can't determine the direction by version numbers. instead
         * use the update partition state, updating means regular, new means
         * reverting */
        /* Any touched sector (or lack of recorded version) means we are
         * recovering from an interrupted delta application. */
        if ((flag != SECT_FLAG_NEW) || (cur_ver == 0)) {
            resume = 1;
            if (stateRet == 0) {
                /* Partition trailer tells us whether we were mid-upgrade
                 * (UPDATING) or reverting an older image. */
                if (st == IMG_STATE_UPDATING) {
                    inverse = 0;
                } else {
                    if (cur_ver < upd_ver)
                        inverse = 1;
                    else
                        inverse = 0;
                }
            }
        }
        /* If we're dealing with a "ping-pong" fallback that wasn't interrupted
         * we need to mark the update partition state as NEW (not UPDATING),
         * otherwise there's no way to tell, once interrupted, that this was a
         * revert rather than a forward update */
        else if ((inverse == 0) && (fallback_allowed == 1) &&
                 (cur_ver >= upd_ver)) {
            hal_flash_unlock();
#ifdef EXT_FLASH
            ext_flash_unlock();
#endif
            wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_NEW);
#ifdef EXT_FLASH
            ext_flash_lock();
#endif
            hal_flash_lock();
            inverse = 1;
        }

        return wolfBoot_delta_update(&boot, &update, &swap, inverse, resume);
    }
#endif

#ifndef DISABLE_BACKUP
    /* Interruptible swap */

    hal_flash_unlock();
    #ifdef EXT_FLASH
    ext_flash_unlock();
    #endif
#ifdef CUSTOM_PARTITION_TRAILER
    if (rollback_needed)
        wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_ROLLBACK);
#endif
    /* Interruptible swap
     * The status is saved in the sector flags of the update partition.
     * If something goes wrong, the operation will be resumed upon reboot.
     */
    while ((sector * sector_size) < total_size) {
        flag = SECT_FLAG_NEW;
        if (sector_flag_read_failed(
                wolfBoot_get_update_sector_flag(sector, &flag))) {
            /* Redoing an UPDATED sector would destroy its backup */
            flag = SECT_FLAG_UPDATED;
            copy_ret = -1;
        }
        switch (flag) {
            case SECT_FLAG_NEW:
               flag = SECT_FLAG_SWAPPING;
               copy_ret = wolfBoot_copy_sector(&update, &swap, sector);
               if (copy_ret < 0)
                   break;
               if (SECTOR_HAS_FLAG(sector) &&
                   sector_flag_write_failed(sector, flag)) {
                   copy_ret = -1;
                   break;
               }
                /* FALL THROUGH */
            case SECT_FLAG_SWAPPING:
                size = total_size - (sector * sector_size);
                if (size > sector_size)
                    size = sector_size;
                flag = SECT_FLAG_BACKUP;
                {
#ifdef EXT_ENCRYPTED
                    /*
                     * When we are performing a fallback, force the alternate
                     * IV offset only for the segment copied from BOOT into
                     * UPDATE.  All other copies see the offset that was
                     * active beforehand (0 for the normal path, fallback
                     * offset for the recovery path).
                     */
                    int prev_iv = wolfBoot_enable_fallback_iv(1);
#endif
                    copy_ret = wolfBoot_copy_sector(&boot, &update, sector);
#ifdef EXT_ENCRYPTED
                    wolfBoot_enable_fallback_iv(prev_iv);
#endif
                }
                if (copy_ret < 0)
                    break;
                if (SECTOR_HAS_FLAG(sector) &&
                    sector_flag_write_failed(sector, flag)) {
                    copy_ret = -1;
                    break;
                }
                /* FALL THROUGH */
            case SECT_FLAG_BACKUP:
                size = total_size - (sector * sector_size);
                if (size > sector_size)
                    size = sector_size;
                flag = SECT_FLAG_UPDATED;
                copy_ret = wolfBoot_copy_sector(&swap, &boot, sector);
                if (copy_ret < 0)
                    break;
                if (SECTOR_HAS_FLAG(sector) &&
                    sector_flag_write_failed(sector, flag)) {
                    copy_ret = -1;
                }
                break;
            case SECT_FLAG_UPDATED:
                /* FALL THROUGH */
            default:
                break;
        }
        if (copy_ret < 0) {
            /* A flash operation failed: do not advance any further, the
             * sector flags still describe the last completed step so the
             * swap can be resumed from there. */
            wolfBoot_printf("Sector %d copy failed, aborting swap\n", sector);
#ifdef EXT_FLASH
            ext_flash_lock();
#endif
            hal_flash_lock();
#ifdef EXT_ENCRYPTED
            wolfBoot_enable_fallback_iv(0);
#endif
            return -1;
        }
        sector++;

        /* headers that can be in different positions depending on when the
         * power fails are now in a known state, re-read and swap fw_size
         * because the locations are correct but the metadata is now swapped
         * also recalculate total_size since it could be invalid */
        if (sector == 1) {
            wolfBoot_open_image(&boot, PART_BOOT);
            wolfBoot_open_image(&update, PART_UPDATE);

            /* swap the fw_size since they're now swapped */
            fw_size = boot.fw_size;
            boot.fw_size = update.fw_size;
            update.fw_size = fw_size;

            /* get total size */
            total_size = wolfBoot_get_total_size(&boot, &update);
        }
    }

    /* Erase remainder of partition */
#if defined(WOLFBOOT_FLASH_MULTI_SECTOR_ERASE) || defined(PRINTF_ENABLED)
    /* calculate number of remaining bytes */
    /* reserve the trailer sectors */
    size = WOLFBOOT_PARTITION_SIZE - (sector * sector_size) - TRAILER_LEN;

    wolfBoot_printf("Erasing remainder of partition (%d sectors)...\n",
        size/sector_size);
#endif

#ifdef WOLFBOOT_FLASH_MULTI_SECTOR_ERASE
    /* Erase remainder of flash sectors in one HAL command. */
    /* This can improve performance if the HAL supports erase of
     * multiple sectors */
    wb_flash_erase(&boot, sector * sector_size, size);
    wb_flash_erase(&update, sector * sector_size, size);
#else
    /* Iterate over every remaining sector and erase individually. */
    /* This loop is smallest code size */
    while ((sector * sector_size) < WOLFBOOT_PARTITION_SIZE -
        (WOLFBOOT_TRAILER_SECTORS * sector_size)) {
        wb_flash_erase(&boot, sector * sector_size, sector_size);
        wb_flash_erase(&update, sector * sector_size, sector_size);
        wolfBoot_watchdog_feed();
        sector++;
    }
#endif /* WOLFBOOT_FLASH_MULTI_SECTOR_ERASE */

    /* encryption key was not erased, will be erased by success */
    #ifdef EXT_FLASH
    ext_flash_lock();
    #endif
    hal_flash_lock();

#if !defined(CUSTOM_PARTITION_TRAILER)
#ifndef EXT_ENCRYPTED
    /* Which image is older is only certain once the swap is done, also when
     * it resumed after a power cut */
    if ((bootStateRet == 0) && (bootState == IMG_STATE_TESTING) &&
        (fallback_allowed != 0) && wolfBoot_swap_was_rollback(0, 0)) {
        rollback_needed = 1;
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
        /* The image that failed to confirm is in UPDATE now */
        cur_ver = wolfBoot_update_firmware_version();
#endif
    }
#endif
    /* start re-entrant final erase, return code is only for resumption in
     * wolfBoot_start */
    ret = wolfBoot_swap_and_final_erase(0, rollback_needed);
    if (ret != 0)
        return ret;
#else
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    /* The image that failed to confirm is in UPDATE now. cur_ver was read
     * from the image header in BOOT at the start of this function. When the
     * swap resumed after a power cut, that header may already have been
     * swapped: BOOT then holds the header of the image being restored, or
     * no valid header if the power was cut while it was being copied. */
    if (rollback_needed)
        cur_ver = wolfBoot_update_firmware_version();
#endif
    (void)wolfBoot_custom_trailer_final(0, rollback_needed);
#endif
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
    if (rollback_needed) {
        wolfBoot_record_failure(WOLFBOOT_FAILURE_PHASE_ROLLBACK,
            WOLFBOOT_FAILURE_CAUSE_NOT_CONFIRMED, PART_BOOT, cur_ver);
    }
#endif

#else /* DISABLE_BACKUP */
#ifdef WOLFBOOT_ELF_FLASH_SCATTER
    unsigned long entry;
#ifdef DEBUG_ELF
    wolfBoot_printf("ELF Scattered image digest check\n");
#endif /* DEBUG_ELF */
    if (wolfBoot_check_flash_image_elf(PART_BOOT, &entry) < 0) {
        wolfBoot_printf("ELF Scattered image digest check: failed. Restoring "
                        "scattered image...\n");
        if (wolfBoot_load_flash_image_elf(PART_BOOT, &entry,
                                          PART_IS_EXT(&boot)) < 0) {
            wolfBoot_printf(
                "ELF: [UPDATE] ERROR: could not restore scattered image\n");
            wolfBoot_panic();
        }
        if (wolfBoot_check_flash_image_elf(PART_BOOT, &entry) < 0) {
            wolfBoot_printf(
                "Fatal: Could not verify digest after scattering. Panic().\n");
            wolfBoot_panic();
        }
    }
    wolfBoot_printf(
        "Scattered image correctly verified. Setting entry point to %lx\n",
        entry);
    wolfBoot_image_set_fw_base(&boot, (void*)entry);
#endif
    /* Direct Swap without power fail safety */

    hal_flash_unlock();
#ifdef EXT_FLASH
    ext_flash_unlock();
#endif

#ifdef EXT_ENCRYPTED
    wolfBoot_get_encrypt_key(key, nonce);
#endif

#ifdef WOLFBOOT_COMPRESSED_UPDATE
    /* Inflate the UPDATE partition into BOOT. UPDATE is only read, so an
     * interrupted install still has an intact source to resume from. */
    copy_ret = wolfBoot_inflate_update(&update, &boot, comp_size,
        comp_window);
    if (copy_ret < 0) {
        wolfBoot_printf("Inflate failed, aborting install\n");
#ifdef EXT_FLASH
        ext_flash_lock();
#endif
        hal_flash_lock();
#ifdef EXT_ENCRYPTED
        wolfBoot_zeroize(key, sizeof(key));
        wolfBoot_zeroize(nonce, sizeof(nonce));
        wolfBoot_enable_fallback_iv(0);
#endif
        return -1;
    }
    sector = ((uint32_t)copy_ret + sector_size - 1) / sector_size;
#else
    /* Directly copy the content of the UPDATE partition into the BOOT
     * partition. */
    while ((sector * sector_size) < total_size) {
        copy_ret = wolfBoot_copy_sector(&update, &boot, sector);
        if (copy_ret < 0) {
            /* Never confirm a boot image that was not fully written. */
            wolfBoot_printf("Sector %d copy failed, aborting swap\n", sector);
#ifdef EXT_FLASH
            ext_flash_lock();
#endif
            hal_flash_lock();
#ifdef EXT_ENCRYPTED
            wolfBoot_zeroize(key, sizeof(key));
            wolfBoot_zeroize(nonce, sizeof(nonce));
            wolfBoot_enable_fallback_iv(0);
#endif
            return -1;
        }
        sector++;
    }
#endif /* WOLFBOOT_COMPRESSED_UPDATE */
    /* erase remainder of partition */
    wolfBoot_printf("Erasing remainder of partition (%d sectors)...\n",
        (WOLFBOOT_PARTITION_SIZE - (sector * sector_size)) / sector_size);
    while ((sector * sector_size) < WOLFBOOT_PARTITION_SIZE) {
        wb_flash_erase(&boot, sector * sector_size, sector_size);
        sector++;
    }


    wolfBoot_set_partition_state(PART_BOOT, IMG_STATE_SUCCESS);

    /* Consume the update: erase the update partition's trailer sector(s),
     * as the swap path does, so the next boot does not re-run
     * wolfBoot_update(0) on the same image (a wasted verification, and a
     * full BOOT re-flash on every boot with ALLOW_DOWNGRADE). Erasing, not
     * programming IMG_STATE_NEW: NOR can only clear bits, so a raw write of
     * 0xFF over UPDATING is a no-op. Best effort: in setups where the
     * bootloader cannot write the update partition - the reason
     * DISABLE_BACKUP exists - the application owns the update partition and
     * must clear the state itself. */
    wb_trailer_clear(&update, PART_UPDATE);

    #ifdef EXT_FLASH
    ext_flash_lock();
    #endif
    hal_flash_lock();

    /* Save the encryption key after swapping */
#ifdef EXT_ENCRYPTED
    ret = wolfBoot_set_encrypt_key(key, nonce);
    wolfBoot_zeroize(key, sizeof(key));
    wolfBoot_zeroize(nonce, sizeof(nonce));
    if (ret != 0)
        return ret;
#endif
#endif /* DISABLE_BACKUP */
#ifdef EXT_ENCRYPTED
    /* Make sure we leave the global IV offset in its normal state. */
    wolfBoot_enable_fallback_iv(0);
#endif
    return ret;
}
#ifdef __CCRX__
#pragma section
#endif
#endif /* !WOLFBOOT_SELF_UPDATE_MONOLITHIC */

#if defined(ARCH_SIM) && defined(WOLFBOOT_TPM) && defined(WOLFBOOT_TPM_SEAL)
int wolfBoot_unlock_disk(void)
{
    int ret;
    struct wolfBoot_image img;
    uint8_t secret[WOLFBOOT_MAX_SEAL_SZ];
    int     secretSz = sizeof(secret);
    uint8_t* policy = NULL, *pubkey_hint = NULL;
    uint16_t policySz = 0;
    int      nvIndex = 0; /* where the sealed blob is stored in NV */

    memset(secret, 0, sizeof(secret));

    wolfBoot_printf("Unlocking disk...\n");

    /* check policy */
    ret = wolfBoot_open_image(&img, PART_BOOT);
    if (ret == 0) {
        ret = wolfBoot_get_header(&img, HDR_PUBKEY, &pubkey_hint);
        ret = (ret  == WOLFBOOT_SHA_DIGEST_SIZE) ? 0 : -1;
    }
    if (ret == 0) {
        ret = wolfBoot_get_policy(&img, &policy, &policySz);
        if (ret == -TPM_RC_POLICY_FAIL) {
            /* the image is not signed with a policy */
            wolfBoot_printf("Image policy signature missing!\n");
        }
    }
    if (ret == 0) {
        /* try to unseal the secret */
        ret = wolfBoot_unseal(pubkey_hint, policy, policySz, nvIndex,
            secret, &secretSz);
        if (ret != 0) { /* if secret does not exist, expect TPM_RC_HANDLE here */
            if ((ret & RC_MAX_FMT1) == TPM_RC_HANDLE) {
                wolfBoot_printf("Sealed secret does not exist!\n");
            }
            /* create secret to seal */
            secretSz = 32;
            ret = wolfBoot_get_random(secret, secretSz);
            if (ret == 0) {
                wolfBoot_printf("Creating new secret (%d bytes)\n", secretSz);

                /* seal new secret */
                ret = wolfBoot_seal(pubkey_hint, policy, policySz, nvIndex,
                    secret, secretSz);
            }
            if (ret == 0) {
                uint8_t secretCheck[WOLFBOOT_MAX_SEAL_SZ];
                int     secretCheckSz = sizeof(secretCheck);

                /* unseal again to make sure it works */
                memset(secretCheck, 0, sizeof(secretCheck));
                ret = wolfBoot_unseal(pubkey_hint, policy, policySz, nvIndex,
                    secretCheck, &secretCheckSz);
                if (ret == 0) {
                    if (secretSz != secretCheckSz ||
                        wolfBoot_local_constant_compare(secret, secretCheck,
                            (uint32_t)secretSz) != 0)
                    {
                        wolfBoot_printf("secret check mismatch!\n");
                        ret = -1;
                    }
                }

                wolfBoot_printf("Secret Check %d bytes\n", secretCheckSz);
                TPM2_ForceZero(secretCheck, sizeof(secretCheck));
            }
        }
    }

    if (ret == 0) {
        wolfBoot_printf("Secret %d bytes\n", secretSz);

        /* TODO: Unlock disk */


        /* Extend a PCR from the mask to prevent future unsealing.
         * Non-sim only: extending on the simulator would lock the
         * PCR and block future unseals (eb2978ab). The function is
         * ARCH_SIM-only today, so the block is inert until the
         * unlock path is ported. */
    #if !defined(ARCH_SIM) && !defined(WOLFBOOT_NO_UNSEAL_PCR_EXTEND)
        {
        uint32_t pcrMask;
        uint32_t pcrArraySz;
        uint8_t  pcrArray[1]; /* get one PCR from mask */
        /* random value to extend the first PCR mask */
        const uint8_t digest[WOLFBOOT_TPM_PCR_DIG_SZ] = {
            0xEA, 0xA7, 0x5C, 0xF6, 0x91, 0x7C, 0x77, 0x91,
            0xC5, 0x33, 0x16, 0x6D, 0x74, 0xFF, 0xCE, 0xCD,
            0x27, 0xE3, 0x47, 0xF6, 0x82, 0x1D, 0x4B, 0xB1,
            0x32, 0x70, 0x88, 0xFC, 0x69, 0xFF, 0x6C, 0x02,
        };
        memcpy(&pcrMask, policy, sizeof(pcrMask));
        pcrArraySz = wolfBoot_tpm_pcrmask_sel(pcrMask,
            pcrArray, sizeof(pcrArray)); /* get first PCR from mask */
        wolfBoot_tpm2_extend(pcrArray[0], (uint8_t*)digest, __LINE__);
        }
    #endif
    }
    else {
        wolfBoot_printf("unlock disk failed! %d (%s)\n",
            ret, wolfTPM2_GetRCString(ret));
    }

    TPM2_ForceZero(secret, sizeof(secret));
    return ret;
}
#endif
#ifdef __CCRX__
#pragma section FRAM
#endif
#if defined(MMU) || defined(WOLFBOOT_FDT)
/* No device tree here, but hooks.h advertises the accessor for every
 * MMU/WOLFBOOT_FDT build, so a conforming hook must still link. */
void* wolfBoot_get_dts_address(void)
{
    return NULL;
}
#endif

#if defined(WOLFBOOT_SECURE_APP)
static int wolfBoot_prepare_secure_handoff(
    const struct wolfBoot_image* boot)
{
    volatile wolfBoot_secure_handoff_t* handoff =
        (volatile wolfBoot_secure_handoff_t*)
            WOLFBOOT_SECURE_HANDOFF_ADDRESS;
    uint32_t lifecycle = WOLFBOOT_SECURE_HANDOFF_LIFECYCLE_UNKNOWN;

    if ((boot == NULL) || (boot->sha_hash == NULL)) {
        return -1;
    }

    if (hal_attestation_get_lifecycle(&lifecycle) != 0) {
        lifecycle = WOLFBOOT_SECURE_HANDOFF_LIFECYCLE_UNKNOWN;
    }
    return wolfBoot_secure_handoff_build(handoff, boot->sha_hash,
        wolfBoot_get_blob_version(boot->hdr), lifecycle);
}
#endif

void RAMFUNCTION wolfBoot_start(void)
{
    int bootRet;
#ifndef WOLFBOOT_SELF_UPDATE_MONOLITHIC
    int updateRet;
#if !defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER)
    int resumedFinalErase;
#endif
    uint8_t bootState;
    uint8_t updateState;
#endif /* !WOLFBOOT_SELF_UPDATE_MONOLITHIC */
    struct wolfBoot_image boot;
    BENCHMARK_DECLARE();

#if defined(ARCH_SIM) && defined(WOLFBOOT_TPM) && defined(WOLFBOOT_TPM_SEAL)
    wolfBoot_unlock_disk();
#endif

#ifdef RAM_CODE
#if defined(WOLFBOOT_CONFIRMED_IMAGE_POLICY) && \
    !defined(WOLFBOOT_SELF_UPDATE_MONOLITHIC)
    wolfBoot_commit_pending_policy();
#endif
    wolfBoot_check_self_update();
#endif

#ifndef WOLFBOOT_SELF_UPDATE_MONOLITHIC

#ifdef NVM_FLASH_WRITEONCE
    /* nvm_select_fresh_sector needs unlocked flash in cases where the unused
     * sector needs to be erased */
    hal_flash_unlock();
#ifdef EXT_FLASH
    ext_flash_unlock();
#endif
#endif

#ifdef SECURE_PKCS11
    WP11_Library_Init();
#endif

    bootRet =   wolfBoot_get_partition_state(PART_BOOT, &bootState);
    updateRet = wolfBoot_get_partition_state(PART_UPDATE, &updateState);

#ifdef NVM_FLASH_WRITEONCE
    hal_flash_lock();
#ifdef EXT_FLASH
    ext_flash_lock();
#endif
#endif

#if defined(WOLFBOOT_CONFIRMED_IMAGE_POLICY) && !defined(RAM_CODE)
    wolfBoot_commit_pending_policy();
#endif

#if !defined(DISABLE_BACKUP) && !defined(CUSTOM_PARTITION_TRAILER)
    /* resume the final erase in case the power failed before it finished */
    resumedFinalErase = wolfBoot_swap_and_final_erase(1, 0);
    /* A resumed rollback leaves BOOT confirmed instead of TESTING, also when
     * only its last cleanup erase failed */
    if ((bootRet == 0) && (bootState == IMG_STATE_TESTING)) {
        trailer_read_unlock();
        bootRet = wolfBoot_get_partition_state(PART_BOOT, &bootState);
        trailer_read_lock();
    }
    if ((resumedFinalErase != 0) ||
        ((bootRet == 0) && (bootState == IMG_STATE_TESTING)))
#elif !defined(DISABLE_BACKUP)
    /* resume the final step in case the power failed before it finished */
    if (wolfBoot_custom_trailer_final(1, 0) != 0)
#endif
    {
        /* Check if the BOOT partition is still in TESTING,
         * to trigger fallback.
         */
        if ((bootRet == 0) && (bootState == IMG_STATE_TESTING)) {
            if (updateRet != 0) {
                hal_flash_unlock();
#ifdef EXT_FLASH
                ext_flash_unlock();
#endif
                wolfBoot_set_partition_state(PART_UPDATE, IMG_STATE_UPDATING);
#ifdef EXT_FLASH
                ext_flash_lock();
#endif
                hal_flash_lock();
                updateRet = 0;
                updateState = IMG_STATE_UPDATING;
            }
            wolfBoot_update(1);
        }

        /* Check for new updates in the UPDATE partition or if we were
         * interrupted during the flags setting */
        else if ((updateRet == 0) && (updateState == IMG_STATE_UPDATING)) {
            /* Check for new updates in the UPDATE partition */
            wolfBoot_update(0);
        }
    }

#else /* WOLFBOOT_SELF_UPDATE_MONOLITHIC */
#ifdef SECURE_PKCS11
    WP11_Library_Init();
#endif
#endif /* !WOLFBOOT_SELF_UPDATE_MONOLITHIC */

    bootRet = wolfBoot_open_image(&boot, PART_BOOT);
    wolfBoot_printf("Booting version: 0x%x\n",
        wolfBoot_get_blob_version(boot.hdr));

#ifndef WOLFBOOT_SKIP_BOOT_VERIFY
    if (bootRet >= 0) {
        wolfBoot_printf("Checking integrity...");
        BENCHMARK_START();
        bootRet = wolfBoot_verify_integrity(&boot);
        if (bootRet >= 0)
            BENCHMARK_END("done");
    }
    if (bootRet >= 0) {
        wolfBoot_printf("Verifying signature...");
        BENCHMARK_START();
        bootRet = wolfBoot_verify_authenticity(&boot);
        if (bootRet >= 0)
            BENCHMARK_END("done");
    }
    if (bootRet < 0) {
        wolfBoot_printf("Boot failed: Hdr %d, Hash %d, Sig %d\n",
            boot.hdr_ok, boot.sha_ok, boot.signature_ok);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
        wolfBoot_record_verify_failure(WOLFBOOT_FAILURE_PHASE_BOOT,
            PART_BOOT, &boot);
#endif
#ifndef WOLFBOOT_SELF_UPDATE_MONOLITHIC
        wolfBoot_printf("Trying emergency update\n");
        if (likely(wolfBoot_update(1) < 0)) {
            /* panic: no boot option available. */
            wolfBoot_printf("Boot failed! No boot option available!\n");
        #ifdef WOLFBOOT_TPM
            wolfBoot_tpm2_deinit();
        #endif
            wolfBoot_panic();
        } else {
            /* Emergency update successful, try to re-open boot image */
            if (unlikely(((wolfBoot_open_image(&boot, PART_BOOT) < 0) ||
                    (wolfBoot_verify_integrity(&boot) < 0)  ||
                    (wolfBoot_verify_authenticity(&boot) < 0)
                    ))) {
                wolfBoot_printf("Boot (try 2) failed: Hdr %d, Hash %d, Sig %d\n",
                    boot.hdr_ok, boot.sha_ok, boot.signature_ok);
#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
                wolfBoot_record_verify_failure(WOLFBOOT_FAILURE_PHASE_RECOVERY,
                    PART_BOOT, &boot);
#endif
                /* panic: something went wrong after the emergency update */
            #ifdef WOLFBOOT_TPM
                wolfBoot_tpm2_deinit();
            #endif
                wolfBoot_panic();
            }
        }
#else
        /* Monolithic mode: no emergency update path available */
    #ifdef WOLFBOOT_TPM
        wolfBoot_tpm2_deinit();
    #endif
        wolfBoot_panic();
#endif /* !WOLFBOOT_SELF_UPDATE_MONOLITHIC */
    }
    if ((boot.hdr_ok != 1U) || (boot.sha_ok != 1U) ||
        (boot.signature_ok != 1U)) {
        wolfBoot_panic();
    }
    PART_SANITY_CHECK(&boot);
#ifdef WOLFBOOT_CONFIRMED_IMAGE_POLICY
    {
        uint8_t rst = 0;
        if (wolfBoot_apply_confirmed_image(&boot,
                (wolfBoot_get_partition_state(PART_BOOT, &rst) == 0) &&
                (rst == IMG_STATE_SUCCESS)) != 0) {
            wolfBoot_panic();
        }
    }
#endif
#else
    if (bootRet < 0) {
        wolfBoot_panic();
    }
#endif

#ifdef WOLFBOOT_ELF_FLASH_SCATTER
    unsigned long entry;
#ifdef DEBUG_ELF
    wolfBoot_printf("ELF Scattered image digest check\n");
#endif /* DEBUG_ELF */
    if (wolfBoot_check_flash_image_elf(PART_BOOT, &entry) < 0) {
        wolfBoot_printf("ELF Scattered image digest check: failed. Restoring "
                        "scattered image...\n");
        if (wolfBoot_load_flash_image_elf(PART_BOOT, &entry,
                                          PART_IS_EXT(&boot)) < 0) {
            wolfBoot_printf(
                "ELF: [BOOT] ERROR: could not store scattered image\n");
            wolfBoot_panic();
        }
        if (wolfBoot_check_flash_image_elf(PART_BOOT, &entry) < 0) {
            wolfBoot_printf(
                "Fatal: Could not verify digest after scattering. Panic().\n");
            wolfBoot_panic();
        }
    }
    wolfBoot_printf(
        "Scattered image correctly verified. Setting entry point to %lx\n",
        entry);
    wolfBoot_image_set_fw_base(&boot, (void*)entry);
#endif


#if defined(WOLFBOOT_TPM) && !defined(WOLFCRYPT_SECURE_MODE)
    /* leave TPM2 available to be called from non-secure callable */
    wolfBoot_tpm2_deinit();
#elif defined(WOLFBOOT_TPM_POLICY_NV) && !defined(WOLFBOOT_ANTI_ROLLBACK) && \
    !defined(ARCH_SIM)
    /* The TPM stays up for the secure services, but the application must
     * not be able to undefine the policy indices */
    if (wolfBoot_tpm_policy_nv_lock() != 0) {
        wolfBoot_printf("Error locking the TPM platform hierarchy\n");
        wolfBoot_panic();
    }
#endif

#ifdef ENCRYPT_PKCS11
    pkcs11_crypto_deinit();
#endif
#ifdef EXT_ENCRYPTED
    /* The application takes over the RAM that held wolfBoot's .bss (and on
     * MMU targets all of DDR) at handoff: wipe the expanded key material
     * out of the cipher contexts before it does. */
    wolfBoot_encrypt_deinit();
#endif

#ifdef WOLFBOOT_ENABLE_WOLFHSM_CLIENT
    (void)hal_hsm_disconnect();
#elif defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
    (void)hal_hsm_server_cleanup();
#endif

#ifndef TZEN
    if (hal_flash_protect(WOLFBOOT_ORIGIN, BOOTLOADER_PARTITION_SIZE) < 0) {
        wolfBoot_printf("Error protecting bootloader flash region\n");
        wolfBoot_panic();
    }
#endif
#ifdef WOLFBOOT_HOOK_PREBOOT
    /* Before hal_prepare_boot(), so a hook still has the MMU and caches as
     * wolfBoot set them up. */
    wolfBoot_hook_preboot(&boot);
#endif
    hal_prepare_boot();

#ifdef WOLFBOOT_HOOK_BOOT
    wolfBoot_hook_boot(&boot);
#endif
#ifndef WOLFBOOT_SKIP_BOOT_VERIFY
    PART_SANITY_CHECK(&boot);
    FW_BASE_SANITY_CHECK(&boot);
#endif
#if defined(WOLFBOOT_SECURE_APP)
    if (wolfBoot_prepare_secure_handoff(&boot) != 0) {
        wolfBoot_panic();
    }
#endif
    do_boot((void *)boot.fw_base);
}
#ifdef __CCRX__
#pragma section
#endif
#ifdef WOLFBOOT_ARMORED
#    if defined(__GNUC__) && !defined(__clang__)
#        pragma GCC pop_options
#    elif defined(__clang__)
#        pragma clang optimize on
#    elif defined(__IAR_SYSTEMS_ICC__)
#        pragma optimize=default
#    endif
#endif
