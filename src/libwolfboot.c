/* libwolfboot.c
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
/**
 * @file libwolfboot.c
 *
 * @brief wolfBoot library implementation.
 *
 * This file contains the implementation of the wolfBoot library.
 */
#include <stdint.h>

#include "hal.h"
#include "wolfboot/wolfboot.h"
#include "image.h"
#include "printf.h"

#ifdef WATCHDOG
/* Weak no-op default; a port HAL overrides this to service the watchdog.
 * RAMFUNCTION so the fallback is safe when called from the RAM-resident flash
 * paths (update_flash.c) on RAM_CODE targets. */
void RAMFUNCTION WEAKFUNCTION wolfBoot_watchdog_feed(void)
{
}
#endif

#ifdef UNIT_TEST
/**
 * @def unit_dbg
 * @brief Conditional debug macro for unit tests.
 *
 * Conditional debug macro for unit tests, redirects to wolfBoot_printf.
 */
#   define unit_dbg wolfBoot_printf
#else
/**
 * @def unit_dbg
 * @brief Empty macro for unit_dbg in non-test builds.
 *
 * Empty macro for unit_dbg in non-test builds.
 */
#   define unit_dbg(...) do{}while(0)
#endif

#ifndef TRAILER_SKIP
/**
 * @def TRAILER_SKIP
 * @brief Trailer skip value for partition encryption.
 *
 * Trailer skip value for partition encryption, defaults to 0 if not defined.
 */
#   define TRAILER_SKIP 0
#endif

#include <stddef.h> /* for size_t */

#if defined(EXT_ENCRYPTED) && (defined(__WOLFBOOT) || defined(UNIT_TEST) || defined(MMU))
#include "encrypt.h"
static int encrypt_initialized = 0;

static uint8_t encrypt_iv_nonce[ENCRYPT_NONCE_SIZE] XALIGNED(4);
static uint32_t encrypt_iv_offset = 0;
static int fallback_iv_forced = 0;

static int encrypt_key_is_valid(const uint8_t *key, uint32_t len)
{
    const volatile uint8_t *vkey = key;
    uint8_t has_one = 0;
    uint8_t has_zero = 0;
    uint32_t i;

    for (i = 0; i < len; i++) {
        has_one |= vkey[i];
        has_zero |= (uint8_t)~vkey[i];
    }

    return (has_one != 0) && (has_zero != 0);
}

#define FALLBACK_IV_OFFSET 0x00100000U
    #if !defined(XMEMSET)
        #include <string.h>
        #define XMEMSET memset
        #define XMEMCPY memcpy
        #define XMEMCMP memcmp
    #endif
#if defined(ENCRYPT_WITH_AES128) || defined(ENCRYPT_WITH_AES256)
extern void aes_set_iv(uint8_t *nonce, uint32_t address);
#endif

#if defined (__WOLFBOOT) || defined (UNIT_TEST)
int wolfBoot_initialize_encryption(void)
{
    if (!encrypt_initialized) {
        if (crypto_init() != 0) {
            return -1;
        }
        encrypt_initialized = 1;
    }
    return 0;
}
#endif

#else
    #define wolfBoot_initialize_encryption() (0)
#endif /* EXT_ENCRYPTED */



/* Despite the name, ENCRYPT_TMP_SECRET_OFFSET* set the end-of-partition
 * trailer position for all builds (PART_*_ENDFLAGS derive from them); only
 * encrypted builds also keep the tmp key/nonce there. */
#if defined(EXT_FLASH) && defined(EXT_ENCRYPTED)
    #define ENCRYPT_TMP_SECRET_OFFSET (WOLFBOOT_PARTITION_SIZE - \
                         (TRAILER_SKIP + ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE))
    /* Same trailer layout at the end of the (possibly larger) UPDATE slot */
    #define ENCRYPT_TMP_SECRET_OFFSET_UPDATE (WOLFBOOT_PARTITION_UPDATE_SIZE - \
                         (TRAILER_SKIP + ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE))
    #define TRAILER_OVERHEAD (4 + 1 + (WOLFBOOT_PARTITION_SIZE  / \
                             (2 * WOLFBOOT_SECTOR_SIZE)))
                             /* MAGIC (4B) + PART_FLAG (1B) + (N_SECTORS / 2) */
    #define START_FLAGS_OFFSET (ENCRYPT_TMP_SECRET_OFFSET - TRAILER_OVERHEAD)
    /* The same cut-off for the UPDATE slot, which is where it is actually
     * applied. Identical for a symmetric layout; with the slots sized
     * independently the BOOT-derived one lands outside the UPDATE partition
     * and its trailer would be encrypted along with the image. */
    #define TRAILER_OVERHEAD_UPDATE (4 + 1 + (WOLFBOOT_PARTITION_UPDATE_SIZE / \
                             (2 * WOLFBOOT_SECTOR_SIZE)))
    #define START_FLAGS_OFFSET_UPDATE \
        (ENCRYPT_TMP_SECRET_OFFSET_UPDATE - TRAILER_OVERHEAD_UPDATE)
    #define SECTOR_FLAGS_SIZE (WOLFBOOT_SECTOR_SIZE - (4 + 1 + \
        ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE))
    /* MAGIC (4B) + PART_FLAG (1B) + ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE */
#else
    #define ENCRYPT_TMP_SECRET_OFFSET (WOLFBOOT_PARTITION_SIZE - (TRAILER_SKIP))
    #define ENCRYPT_TMP_SECRET_OFFSET_UPDATE \
        (WOLFBOOT_PARTITION_UPDATE_SIZE - (TRAILER_SKIP))
    #define SECTOR_FLAGS_SIZE (WOLFBOOT_SECTOR_SIZE - (4 + 1))
    /* MAGIC (4B) + PART_FLAG (1B) */
#endif /* EXT_FLASH && EXT_ENCRYPTED */

#if !defined(__WOLFBOOT) && !defined(UNIT_TEST) && \
    (!defined(EXT_ENCRYPTED) || defined(BUILD_TOOL))
    /* Avoid redefining if already defined by wolfSSL headers */
    #if !defined(XMEMSET)
        #define XMEMSET memset
        #define XMEMCPY memcpy
        #define XMEMCMP memcmp
    #endif
#endif

#ifndef NULL
#   define NULL (void *)0
#endif

#ifndef WOLFBOOT_FLASH_ERASE_UNIT
#define WOLFBOOT_FLASH_ERASE_UNIT WOLFBOOT_SECTOR_SIZE
#endif

#if WOLFBOOT_FLASH_ERASE_UNIT <= 0
    #error WOLFBOOT_FLASH_ERASE_UNIT must be positive
#elif (WOLFBOOT_SECTOR_SIZE % WOLFBOOT_FLASH_ERASE_UNIT) != 0
    #error WOLFBOOT_FLASH_ERASE_UNIT must divide WOLFBOOT_SECTOR_SIZE
#endif

#ifndef NVM_CACHE_SIZE
    #ifdef NVM_FLASH_WRITEONCE
        #define NVM_CACHE_SIZE WOLFBOOT_SECTOR_SIZE
    #else
        #define NVM_CACHE_SIZE WOLFBOOT_FLASH_ERASE_UNIT
    #endif
#endif

#ifndef NVM_FLASH_WRITEONCE
typedef char wolfBoot_encrypt_cache_size_check[
    (NVM_CACHE_SIZE >= WOLFBOOT_FLASH_ERASE_UNIT) ? 1 : -1];
#endif

#ifdef BUILD_TOOL
/* Building for a local utility tool */
#undef EXT_FLASH
#undef EXT_ENCRYPTED
#undef WOLFBOOT_FIXED_PARTITIONS
#endif

#if defined(EXT_FLASH) && !defined(WOLFBOOT_NO_PARTITIONS) && \
    !defined(CUSTOM_PARTITION_TRAILER) && !defined(NVM_FLASH_JOURNAL)
static uint32_t ext_cache;
#endif


/* EXT_ENCRYPTED is listed because the key-handling code below calls
 * ForceZero() unconditionally, including from the test-app build of this file,
 * where __WOLFBOOT is not defined. NVM_FLASH_WRITEONCE is deliberately NOT
 * listed: the partition-trailer helpers scrub with nvm_cache_scrub(), so the
 * NVM path stays free of the wolfSSL headers that tools/check_config and the
 * STM32Cube test-app cannot resolve. */
#if defined(__WOLFBOOT) || defined(UNIT_TEST) || defined(EXT_ENCRYPTED)
#define WOLFSSL_MISC_INCLUDED /* allow misc.c code to be inlined */
#include <wolfssl/wolfcrypt/types.h>
#include <wolfssl/wolfcrypt/wc_port.h>
#include <wolfcrypt/src/misc.c> /* for ByteReverseWord32 */
#if defined(EXT_ENCRYPTED) || defined(UNIT_TEST)
static uint32_t wb_reverse_word32(uint32_t x)
{
    return ByteReverseWord32(x);
}
#endif
#endif

#if (defined(WOLFBOOT_FIXED_PARTITIONS) || defined(EXT_FLASH) || \
    defined(NVM_FLASH_WRITEONCE)) && !defined(WOLFBOOT_NO_PARTITIONS)
static const uint32_t wolfboot_magic_trail = WOLFBOOT_MAGIC_TRAIL;
#endif

/* Top addresses for FLAGS field
 *  - PART_BOOT_ENDFLAGS = top of flags for BOOT partition
 *  - PART_UPDATE_ENDFLAGS = top of flags for UPDATE_PARTITION
 */

#ifndef PART_BOOT_ENDFLAGS
#define PART_BOOT_ENDFLAGS   (WOLFBOOT_PARTITION_BOOT_ADDRESS + ENCRYPT_TMP_SECRET_OFFSET)
#endif
#define FLAGS_BOOT_EXT() PARTN_IS_EXT(PART_BOOT)

#ifdef WOLFBOOT_PARTITION_FLAGS_HOME
/*
 * In FLAGS_HOME mode, all FLAGS live at the end of the boot partition.
 * With PARTITION_FLAGS_HOME the UPDATE partition flag and magic live there
 * too, but the UPDATE sector flags stay at the end of the update partition:
 *                        / -12    /-8       /-4     / END
 *  |Sn| ... |S2|S1|S0|PU|  MAGIC  |X|X|X|PB| MAGIC |
 *   ^--sectors   --^  ^--update           ^---boot partition
 *      flags             partition            flag
 *                        flag
 *
 * */
#define HOME_BOOT_RECORD_SIZE 8
#define PART_UPDATE_ENDFLAGS (PART_BOOT_ENDFLAGS - HOME_BOOT_RECORD_SIZE)
#define FLAGS_UPDATE_EXT() PARTN_IS_EXT(PART_BOOT)
#else
/* FLAGS are at the end of each partition */
#define PART_UPDATE_ENDFLAGS (WOLFBOOT_PARTITION_UPDATE_ADDRESS + ENCRYPT_TMP_SECRET_OFFSET_UPDATE)
#define FLAGS_UPDATE_EXT() PARTN_IS_EXT(PART_UPDATE)
#endif

#ifdef WOLFBOOT_SPLIT_FLAGS
#define PART_UPDATE_SECTOR_ENDFLAGS \
    (WOLFBOOT_PARTITION_UPDATE_ADDRESS + ENCRYPT_TMP_SECRET_OFFSET_UPDATE)
#else
#define PART_UPDATE_SECTOR_ENDFLAGS PART_UPDATE_ENDFLAGS
#endif

/* Weak no-op default: targets whose flash reads are not cached need not
 * implement this. It lives outside NVM_FLASH_WRITEONCE because callers such
 * as src/pkcs11_store.c are built independently of that option. */
void WEAKFUNCTION hal_cache_invalidate(void)
{
    /* if cache flushing is required implement in hal */
}

/* Weak default; a port with the MMU and D-cache on overrides it. Fails
 * rather than succeeding: a silent no-op would leave the caller sharing
 * write-back memory with a non-coherent master. */
int WEAKFUNCTION hal_dma_set_noncached(uintptr_t start, uintptr_t end)
{
    (void)start;
    (void)end;
    return -1;
}

/* Weak default erased check that compares a plain read with
 * FLASH_BYTE_ERASED. A HAL overrides it where a plain read is not reliable. */
int RAMFUNCTION WEAKFUNCTION hal_flash_is_erased(haladdr_t address, int len)
{
    const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)address;
    int i;

    for (i = 0; i < len; i++) {
        if (p[i] != FLASH_BYTE_ERASED)
            return 0;
    }
    return 1;
}

#ifdef EXT_FLASH
/* Weak default erased check for external flash, read through the HAL */
int RAMFUNCTION WEAKFUNCTION ext_flash_is_erased(uintptr_t address, int len)
{
    uint8_t buf[32];
    int n, i;

    while (len > 0) {
        n = (len > (int)sizeof(buf)) ? (int)sizeof(buf) : len;
        if (ext_flash_read(address, buf, n) != n)
            return -1;
        for (i = 0; i < n; i++) {
            if (buf[i] != FLASH_BYTE_ERASED)
                return 0;
        }
        address += n;
        len -= n;
    }
    return 1;
}
#endif

#if defined(WOLFBOOT_PERSIST_FAILURE_STATUS) || defined(NVM_FLASH_JOURNAL)
/* CRC32 (IEEE 802.3), bitwise to keep the code small */
static uint32_t RAMFUNCTION wb_crc32(const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t i, j;
    for (i = 0; i < len; i++) {
        crc ^= p[i];
        for (j = 0; j < 8; j++)
            crc = (crc >> 1) ^ (0xEDB88320UL & (0U - (crc & 1U)));
    }
    return crc ^ 0xFFFFFFFFUL;
}
#endif

#if (defined(NVM_FLASH_JOURNAL) || defined(NVM_FLASH_ECC)) && \
    defined(WOLFBOOT_FIXED_PARTITIONS)
static int RAMFUNCTION part_is_erased(uint8_t part, uintptr_t addr, int len)
{
#ifdef EXT_FLASH
    if (PARTN_IS_EXT(part))
        return ext_flash_is_erased(addr, len);
#endif
    (void)part;
    return hal_flash_is_erased(addr, len);
}
#endif

#ifdef NVM_FLASH_WRITEONCE
/* Some internal FLASH memory models don't allow
 * multiple writes after erase in the same page/area.
 *
 * NVM_FLASH_WRITEONCE uses a redundant two-sector model
 * to mitigate the effect of power failures.
 *
 */

#ifndef WOLFBOOT_FLAGS_INVERT
#define FLAG_CMP(a,b) ((a < b)? 0 : 1)
#else
#define FLAG_CMP(a,b) ((a > b)? 0 : 1)
#endif

#include <stddef.h>
#include <string.h>
uint8_t NVM_CACHE[NVM_CACHE_SIZE] XALIGNED(16);
static int nvm_cached_sector = 0;

#if (NVM_CACHE_SIZE <= 0)
#error "NVM_CACHE_SIZE must be positive"
#elif (NVM_CACHE_SIZE > WOLFBOOT_SECTOR_SIZE)
#error "NVM_CACHE_SIZE must not exceed WOLFBOOT_SECTOR_SIZE"
#elif ((WOLFBOOT_SECTOR_SIZE % NVM_CACHE_SIZE) != 0)
#error "WOLFBOOT_SECTOR_SIZE must be a multiple of NVM_CACHE_SIZE"
#elif ((NVM_CACHE_SIZE % WOLFBOOT_FLASH_WRITE_UNIT) != 0)
#error "NVM_CACHE_SIZE must be a multiple of WOLFBOOT_FLASH_WRITE_UNIT"
#elif ((FLASHBUFFER_SIZE % WOLFBOOT_FLASH_WRITE_UNIT) != 0)
#error "FLASHBUFFER_SIZE must be a multiple of WOLFBOOT_FLASH_WRITE_UNIT"
#elif (FLASHBUFFER_SIZE != WOLFBOOT_SECTOR_SIZE) && (FLASHBUFFER_SIZE <= 0)
#error "FLASHBUFFER_SIZE must be positive"
#elif (FLASHBUFFER_SIZE != WOLFBOOT_SECTOR_SIZE) && \
        (FLASHBUFFER_SIZE > NVM_CACHE_SIZE)
#error "When FLASHBUFFER_SIZE is used for chunked writes, it must not exceed NVM_CACHE_SIZE"
#elif (FLASHBUFFER_SIZE != WOLFBOOT_SECTOR_SIZE) && \
        ((NVM_CACHE_SIZE % FLASHBUFFER_SIZE) != 0)
#error "When FLASHBUFFER_SIZE is used for chunked writes, NVM_CACHE_SIZE must be a multiple of FLASHBUFFER_SIZE"
#endif

/* Scrub the staging buffer without depending on wolfCrypt: ForceZero()
 * would pull wolfSSL headers into every NVM_FLASH_WRITEONCE build,
 * including tools/check_config and the STM32Cube test-app, which cannot
 * supply them. A volatile byte loop also suits the RAMFUNCTION callers,
 * since ForceZero() lives in flash. */
static void RAMFUNCTION nvm_cache_scrub(void)
{
    volatile uint8_t *p = (volatile uint8_t *)NVM_CACHE;
    unsigned int i;

    for (i = 0; i < NVM_CACHE_SIZE; i++)
        p[i] = 0;
}
static uint8_t get_base_offset(uint8_t *base, uintptr_t off)
{
    return *(uint8_t*)((uintptr_t)base - off); /* ignore array bounds error */
}

#if defined(WOLFBOOT_PARTITION_FLAGS_HOME) && defined(NVM_FLASH_WRITEONCE)
/* Whether shared copy sel holds FINAL_FLAGS, the final swap's resume record */
static int RAMFUNCTION flags_home_final(int sel)
{
    uintptr_t end = PART_UPDATE_ENDFLAGS - ((uintptr_t)sel * WOLFBOOT_SECTOR_SIZE);

    return (*((uint32_t*)(end - sizeof(uint32_t))) == WOLFBOOT_MAGIC_TRAIL) &&
        (*((uint8_t*)(end - sizeof(uint32_t) - 1U)) == IMG_STATE_FINAL_FLAGS);
}

/* BOOT record of shared copy sel: 0 no magic, 1 magic only, 2 magic and state */
static int RAMFUNCTION flags_home_boot_record(int sel)
{
    uintptr_t end = PART_BOOT_ENDFLAGS - ((uintptr_t)sel * WOLFBOOT_SECTOR_SIZE);

    if (*((uint32_t*)(end - sizeof(uint32_t))) != WOLFBOOT_MAGIC_TRAIL)
        return 0;
    if (*((uint8_t*)(end - sizeof(uint32_t) - 1U)) == FLASH_BYTE_ERASED)
        return 1;
    return 2;
}
#endif

#ifdef __CCRX__
#pragma section FRAM
#endif
static int RAMFUNCTION nvm_select_fresh_sector(int part)
{
    int sel;
    uintptr_t off;
    uint8_t *base;
    uint8_t* addrErase = 0;
    uint32_t word_0;
    uint32_t word_1;

#if defined(EXT_FLASH) && !defined(WOLFBOOT_PARTITION_FLAGS_HOME)
    if ((part == PART_UPDATE) && FLAGS_UPDATE_EXT()) {
        return 0;
    }
#endif

    hal_cache_invalidate();

    if (part == PART_BOOT) {
        base = (uint8_t *)PART_BOOT_ENDFLAGS;
        addrErase = (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS +
            WOLFBOOT_PARTITION_SIZE - WOLFBOOT_SECTOR_SIZE;
    }
    else {
        base = (uint8_t *)PART_UPDATE_ENDFLAGS;
#ifdef WOLFBOOT_PARTITION_FLAGS_HOME
        addrErase = (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS +
            WOLFBOOT_PARTITION_SIZE - WOLFBOOT_SECTOR_SIZE;
#else
        addrErase = (uint8_t *)WOLFBOOT_PARTITION_UPDATE_ADDRESS +
            WOLFBOOT_PARTITION_UPDATE_SIZE - WOLFBOOT_SECTOR_SIZE;
#endif
    }

#if defined(WOLFBOOT_PARTITION_FLAGS_HOME) && defined(NVM_FLASH_WRITEONCE)
    /* A shared copy written last ends with the BOOT magic: a copy without it
     * does not replace one that holds a whole BOOT record, unless it holds
     * FINAL_FLAGS, which a torn erase of the old copy must not hide */
    if (part == PART_UPDATE) {
        int rec_0 = flags_home_boot_record(0);
        int rec_1 = flags_home_boot_record(1);

        if ((rec_0 == 2) && (rec_1 == 0) && !flags_home_final(1)) {
            sel = 0;
            goto finish;
        }
        if ((rec_1 == 2) && (rec_0 == 0) && !flags_home_final(0)) {
            sel = 1;
            goto finish;
        }
    }
#endif

    /* check magic in case the sector is corrupt */
    word_0 = *((uint32_t*)((uintptr_t)base -  sizeof(uint32_t)));
    word_1 = *((uint32_t*)((uintptr_t)base - (WOLFBOOT_SECTOR_SIZE + sizeof(uint32_t))));

    if (word_0 == WOLFBOOT_MAGIC_TRAIL && word_1 != WOLFBOOT_MAGIC_TRAIL) {
        sel = 0;
        goto finish;
    }
    else if (word_0 != WOLFBOOT_MAGIC_TRAIL && word_1 == WOLFBOOT_MAGIC_TRAIL) {
        sel = 1;
        goto finish;
    } else if (word_0 != WOLFBOOT_MAGIC_TRAIL && word_1 != WOLFBOOT_MAGIC_TRAIL) {
        /* none of the partition has a valid trailer, default to '0' */
        sel = 0;
        goto finish;
    }

    /* Default to last sector if no match is found */
    sel = 0;

    /* Select the sector with more flags set. Partition flag is at offset '4'.
     * Sector flags begin from offset '5'.
     */
    for (off = 4; off < WOLFBOOT_SECTOR_SIZE; off++) {
        volatile uint8_t byte_0 = get_base_offset(base, off);
        volatile uint8_t byte_1 = get_base_offset(base, (WOLFBOOT_SECTOR_SIZE + off));

        if (byte_0 == FLASH_BYTE_ERASED && byte_1 != FLASH_BYTE_ERASED) {
            sel = 1;
            break;
        }
        else if (byte_0 != FLASH_BYTE_ERASED && byte_1 == FLASH_BYTE_ERASED) {
            sel = 0;
            break;
        }
        else if ((byte_0 == FLASH_BYTE_ERASED) &&
                (byte_1 == FLASH_BYTE_ERASED)) {
            /* Examine previous position one byte ahead */
            byte_0 = get_base_offset(base, (off - 1));
            byte_1 = get_base_offset(base, ((WOLFBOOT_SECTOR_SIZE + off) - 1));

            sel = FLAG_CMP(byte_0, byte_1);
            break;
        }
    }
finish:
    /* Erase the non-selected partition, requires unlocked flash */
    addrErase -= WOLFBOOT_SECTOR_SIZE * (!sel);
    if (*((uint32_t*)(addrErase + WOLFBOOT_SECTOR_SIZE - sizeof(uint32_t)))
            != FLASH_WORD_ERASED) {
        hal_flash_erase((uintptr_t)addrErase, WOLFBOOT_SECTOR_SIZE);
    }
    return sel;
}

typedef struct nvm_sector_patch {
    uint32_t offset;
    const uint8_t *data;
    uint32_t length;
} nvm_sector_patch_t;

static int RAMFUNCTION nvm_sector_copy_with_patches(uintptr_t src_sector,
    uintptr_t dst_sector, const nvm_sector_patch_t *patches,
    size_t patch_count, int clear_sector)
{
    uint32_t off = 0, chunk_start = 0, chunk_end = 0;
    int ret;

    for (off = 0; off < WOLFBOOT_SECTOR_SIZE; off += NVM_CACHE_SIZE) {
        size_t i;
        chunk_start = off;
        chunk_end = off + NVM_CACHE_SIZE;

        if (clear_sector)
            XMEMSET(NVM_CACHE, FLASH_BYTE_ERASED, NVM_CACHE_SIZE);
        else
            XMEMCPY(NVM_CACHE, (void *)(src_sector + off), NVM_CACHE_SIZE);
        for (i = 0; i < patch_count; i++) {
            uint32_t patch_end = patches[i].offset + patches[i].length;

            if ((patches[i].length > 0) && (patch_end > chunk_start) &&
                    (patches[i].offset < chunk_end)) {
                uint32_t start = (patches[i].offset > chunk_start) ?
                    patches[i].offset : chunk_start;
                uint32_t end = (patch_end < chunk_end) ?
                    patch_end : chunk_end;
                XMEMCPY(NVM_CACHE + (start - chunk_start),
                    patches[i].data + (start - patches[i].offset),
                    end - start);
            }
        }
#if FLASHBUFFER_SIZE != WOLFBOOT_SECTOR_SIZE
        uint32_t chunk_off;
        for (chunk_off = 0; chunk_off < NVM_CACHE_SIZE;
                chunk_off += FLASHBUFFER_SIZE) {
            ret = hal_flash_write(dst_sector + off + chunk_off,
                NVM_CACHE + chunk_off, FLASHBUFFER_SIZE);
            if (ret != 0)
                return ret;
        }
#else
        ret = hal_flash_write(dst_sector + off, NVM_CACHE, NVM_CACHE_SIZE);
        if (ret != 0)
            return ret;
#endif
    }
    return 0;
}

static int RAMFUNCTION nvm_sector_copy_with_patch(uintptr_t src_sector,
    uintptr_t dst_sector, uint32_t patch_offset, const uint8_t *patch,
    uint32_t patch_len, int clear_sector)
{
    const nvm_sector_patch_t patch_desc = {
        patch_offset, patch, patch_len
    };

    return nvm_sector_copy_with_patches(src_sector, dst_sector, &patch_desc,
        1, clear_sector);
}

/**
 * @brief Write the trailer in a non-volatile memory.
 *
 * This function writes the trailer in a non-volatile memory.
 *
 * @param[in] part Partition number.
 * @param[in] addr Address of the trailer.
 * @param[in] val New value to write in the trailer.
 * @return 0 on success, -1 on failure.
 */
static int RAMFUNCTION trailer_write(uint8_t part, uintptr_t addr, uint8_t val)
{
    uintptr_t sector_base = addr - (addr % WOLFBOOT_SECTOR_SIZE);
    uint32_t patch_offset = (uint32_t)(addr - sector_base);
    uintptr_t addr_read, addr_write;
    int ret = 0;

    nvm_cached_sector = nvm_select_fresh_sector(part);
    addr_read = sector_base - (nvm_cached_sector * WOLFBOOT_SECTOR_SIZE);

    /* Calculate write address */
    addr_write = sector_base - ((!nvm_cached_sector) * WOLFBOOT_SECTOR_SIZE);

    ret = hal_flash_erase(addr_write, WOLFBOOT_SECTOR_SIZE);
    if (ret == 0) {
        ret = nvm_sector_copy_with_patch(addr_read, addr_write, patch_offset,
            &val, sizeof(val), 0);
    }
    if (ret != 0) {
        /* The staged sector may hold the firmware key/nonce (see
         * ENCRYPT_CACHE under NVM_FLASH_WRITEONCE): scrub it before
         * returning, success or not. */
        nvm_cache_scrub();
        return ret;
    }

    /* Once a copy has been written, erase the older sector */
    ret = hal_flash_erase(addr_read, WOLFBOOT_SECTOR_SIZE);
    nvm_cached_sector = !nvm_cached_sector;
    nvm_cache_scrub();
    return ret;
}

/**
 * @brief Write the partition magic in a non-volatile memory.
 *
 * This function writes the partition magic in a non-volatile memory.
 *
 * @param[in] part Partition number.
 * @param[in] addr Address of the magic trailer.
 * @return 0 on success, -1 on failure.
 */
static int RAMFUNCTION partition_magic_write(uint8_t part, uintptr_t addr)
{
    uintptr_t sector_base = addr - (addr % WOLFBOOT_SECTOR_SIZE);
    uint32_t patch_offset = (uint32_t)(addr - sector_base);
    uintptr_t addr_read, addr_write;
    uint32_t magic = wolfboot_magic_trail;
    int ret;

    nvm_cached_sector = nvm_select_fresh_sector(part);
    addr_read = sector_base - (nvm_cached_sector * WOLFBOOT_SECTOR_SIZE);
    addr_write = sector_base - (!nvm_cached_sector * WOLFBOOT_SECTOR_SIZE);
    ret = hal_flash_erase(addr_write, WOLFBOOT_SECTOR_SIZE);
    if (ret == 0) {
        ret = nvm_sector_copy_with_patch(addr_read, addr_write, patch_offset,
            (const uint8_t *)&magic, sizeof(magic), 0);
    }
    if (ret != 0) {
        /* The staged sector may hold the firmware key/nonce (see
         * ENCRYPT_CACHE under NVM_FLASH_WRITEONCE): scrub it before
         * returning, success or not. */
        nvm_cache_scrub();
        return ret;
    }
    nvm_cached_sector = !nvm_cached_sector;
    ret = hal_flash_erase(addr_read, WOLFBOOT_SECTOR_SIZE);
    nvm_cache_scrub();
    return ret;
}

#ifdef WOLFBOOT_SHARED_TRAILER
/* Copy one trailer sector to the spare copy in cache-sized chunks. */
static int RAMFUNCTION nvm_cache_move(uintptr_t last, int sel, int clear_sector,
    uint32_t patch_offset, const uint8_t *patch, uint32_t patch_len)
{
    uintptr_t addr_read = last - ((uintptr_t)sel * WOLFBOOT_SECTOR_SIZE);
    uintptr_t addr_write = last - ((uintptr_t)(!sel) * WOLFBOOT_SECTOR_SIZE);
    int ret;

    ret = hal_flash_erase(addr_write, WOLFBOOT_SECTOR_SIZE);
    if (ret == 0) {
        ret = nvm_sector_copy_with_patch(addr_read, addr_write, patch_offset,
            patch, patch_len, clear_sector);
    }
    if (ret == 0) {
        ret = hal_flash_erase(addr_read, WOLFBOOT_SECTOR_SIZE);
    }
    return ret;
}

/* Rewrite the trailer that also holds the UPDATE flags: either keep those
 * flags and clear the BOOT magic and state, or commit a BOOT state and clear
 * them. The spare copy is written before the old one is erased. */
static int RAMFUNCTION flags_home_rewrite(int commit, uint8_t boot_state)
{
    uintptr_t last = (PART_BOOT_ENDFLAGS - 1U) &
        ~((uintptr_t)WOLFBOOT_SECTOR_SIZE - 1U);
    uintptr_t off = PART_BOOT_ENDFLAGS - sizeof(uint32_t) - last;
    uint8_t patch[1 + sizeof(uint32_t)];
    uint32_t magic = wolfboot_magic_trail;
    uint32_t patch_offset = (uint32_t)(off - 1U);
    int sel;
    int pass;
    int clear_sector;
    int ret = 0;

    sel = nvm_select_fresh_sector(PART_UPDATE);
    /* A trailer without the UPDATE magic must end in the last sector, the
     * one nvm_select_fresh_sector() keeps when no magic is found */
    for (pass = (commit && (sel == 0)) ? 0 : 1; (pass < 2) && (ret == 0);
            pass++) {
        clear_sector = 0;
        if (pass == 1) {
            XMEMSET(patch, FLASH_BYTE_ERASED, sizeof(patch));
            if (commit) {
                clear_sector = 1;
                patch[0] = boot_state;
                XMEMCPY(patch + 1, &magic, sizeof(magic));
            }
        }
        ret = nvm_cache_move(last, sel, clear_sector, patch_offset,
            (pass == 1) ? patch : NULL, (pass == 1) ? sizeof(patch) : 0);
        sel = !sel;
    }
    nvm_cached_sector = sel;
    return (ret == 0) ? 0 : -1;
}

/**
 * @brief Clear the BOOT state and keep the UPDATE flags, FINAL_FLAGS included.
 *
 * With FLAGS_HOME or PARTITION_FLAGS_HOME the UPDATE state lives in the BOOT
 * trailer, so the final swap cannot erase it without losing its own resume
 * record.
 *
 * @return 0 on success, -1 on failure.
 */
int RAMFUNCTION wolfBoot_flags_home_reset_boot(void)
{
    return flags_home_rewrite(0, 0);
}

/**
 * @brief Set the BOOT state and clear the UPDATE flags in one rewrite.
 *
 * The final swap commits TESTING after an update and SUCCESS after a
 * rollback.
 *
 * @param[in] boot_state New BOOT partition state.
 * @return 0 on success, -1 on failure.
 */
int RAMFUNCTION wolfBoot_flags_home_set_boot(uint8_t boot_state)
{
    return flags_home_rewrite(1, boot_state);
}
#endif /* WOLFBOOT_SHARED_TRAILER */
#ifdef __CCRX__
#pragma section
#endif
#else
#   define trailer_write(part,addr, val) hal_flash_write(addr, (void *)&val, 1)
#   define partition_magic_write(part,addr) hal_flash_write(addr, \
                                (void*)&wolfboot_magic_trail, sizeof(uint32_t));
#endif /* NVM_FLASH_WRITEONCE */

#ifndef MOCK_PARTITION_TRAILER /* used for unit-mock-state.c */
#ifdef CUSTOM_PARTITION_TRAILER

/* Custom partition trailer
 * Function implementation externally defined
 */
uint8_t* RAMFUNCTION get_trailer_at(uint8_t part, uint32_t at);
void     RAMFUNCTION set_trailer_at(uint8_t part, uint32_t at, uint8_t val);
void     RAMFUNCTION set_partition_magic(uint8_t part);

#elif !defined(WOLFBOOT_FIXED_PARTITIONS)
#ifdef __CCRX__
#pragma section FRAM
#endif
static uint8_t* RAMFUNCTION get_trailer_at(uint8_t part, uint32_t at)
{
    (void)part;
    (void)at;
    return 0;
}
static void RAMFUNCTION set_trailer_at(uint8_t part, uint32_t at, uint8_t val)
{
    (void)part;
    (void)at;
    (void)val;
    return;
}
static void RAMFUNCTION set_partition_magic(uint8_t part)
{
    (void)part;
    return;
}
#ifdef __CCRX__
#pragma section
#endif
#elif defined(NVM_FLASH_JOURNAL)
#include <string.h>
#ifdef __CCRX__
#pragma section FRAM
#endif

/* Largest partition, in sectors */
#if WOLFBOOT_PARTITION_UPDATE_SIZE > WOLFBOOT_PARTITION_SIZE
#define JOURNAL_PART_SECTORS (WOLFBOOT_PARTITION_UPDATE_SIZE / WOLFBOOT_SECTOR_SIZE)
#else
#define JOURNAL_PART_SECTORS (WOLFBOOT_PARTITION_SIZE / WOLFBOOT_SECTOR_SIZE)
#endif

/* The magic, the state and one flag byte for each two sectors, rounded up to
 * whole words, as the RAM copy is a uint32_t array ending with the magic */
#define JOURNAL_TRAILER_SIZE \
    (((4 + 1 + (JOURNAL_PART_SECTORS + 1) / 2) + 3) & ~3)

/* One record per write unit, at least 16 bytes. Records fill the sector
 * from its start and never reach the in-place trailer area at its end. */
#if WOLFBOOT_FLASH_WRITE_UNIT > 16
#define JOURNAL_SLOT_SIZE WOLFBOOT_FLASH_WRITE_UNIT
#else
#define JOURNAL_SLOT_SIZE 16
#endif
#define JOURNAL_SLOTS ((WOLFBOOT_SECTOR_SIZE - TRAILER_SKIP - \
    JOURNAL_TRAILER_SIZE) / JOURNAL_SLOT_SIZE)

#if (WOLFBOOT_FLASH_WRITE_UNIT & (WOLFBOOT_FLASH_WRITE_UNIT - 1)) != 0
#error "WOLFBOOT_FLASH_WRITE_UNIT must be a power of two"
#endif

#ifdef NVM_FLASH_JOURNAL_DUAL
/* Two trailer sectors take turns. Slot 0 of each sector holds a header, so
 * the log starts at slot 1. */
#define JOURNAL_DUAL       1
#define JOURNAL_FIRST_SLOT 1
#define JOURNAL_LOG_SLOTS  JOURNAL_SLOTS
/* A new log holds a header, a copy of the trailer, and a commit record */
#if JOURNAL_SLOTS < (JOURNAL_TRAILER_SIZE / 4 + 4)
#error "NVM_FLASH_JOURNAL_DUAL: trailer sector can't hold a copy of the trailer"
#endif
#else
#define JOURNAL_DUAL       0
#define JOURNAL_FIRST_SLOT 0
/* Number of slots available for the journal log */
#define JOURNAL_LOG_SLOTS  (JOURNAL_SLOTS - 1)
/* The last slot is reserved for the erase marker */
#define JOURNAL_MARK_SLOT  (JOURNAL_SLOTS - 1)
/* An update logs magic, UPDATING, three flags per sector and FINAL_FLAGS.
 * The bootloader also skips one slot when it loads the log. */
#if JOURNAL_LOG_SLOTS < (3 * (JOURNAL_PART_SECTORS - 1) + 4)
#error "NVM_FLASH_JOURNAL: trailer sector can't log a full-partition update"
#endif
#endif /* NVM_FLASH_JOURNAL_DUAL */

#define JOURNAL_TAG        0x4A01U /* 'J', format version 1 */
/* Header and commit records of the dual mode hold the generation number in
 * data. The offset of a header is the number of records in the copy. */
#define JOURNAL_TAG_HEADER 0x4A02U
#define JOURNAL_TAG_COMMIT 0x4A03U

struct journal_rec {
    uint16_t tag;
    uint16_t seq;    /* record number, from 0 after each erase */
    uint16_t offset; /* first trailer byte written */
    uint16_t len;
    uint8_t  data[4];
    uint32_t crc;    /* CRC32 of the fields above */
};
#define JOURNAL_REC_CRC_LEN 12

/* Journal state values */
#define JOURNAL_UNLOADED 0
#define JOURNAL_READY    1
#define JOURNAL_ERASE    2 /* invalid log, start a new one before next write */
#define JOURNAL_COMPACT  3 /* in-place trailer, rewrite it as records */

struct journal {
    uint32_t  trailer[JOURNAL_TRAILER_SIZE / 4]; /* RAM copy of the trailer */
    uintptr_t check_addr; /* stays programmed while the RAM copy is current */
    uint32_t  gen;        /* dual mode, highest generation in a header */
    uint16_t  check_len;
    uint16_t  next_slot;
    uint16_t  next_seq;
    uint8_t   state;
    uint8_t   active;     /* dual mode, sector in use where 0 is the last one */
};
static struct journal journals[2]; /* PART_BOOT, PART_UPDATE */

static uintptr_t RAMFUNCTION journal_end(uint8_t part)
{
    return (part == PART_BOOT) ? (uintptr_t)PART_BOOT_ENDFLAGS :
        (uintptr_t)PART_UPDATE_ENDFLAGS;
}

/* Start of the sector in use. The other sector of the dual mode is the one
 * before the last sector. */
static uintptr_t RAMFUNCTION journal_base(uint8_t part,
    const struct journal *j)
{
    return (((journal_end(part) - 1) / WOLFBOOT_SECTOR_SIZE) - j->active) *
        WOLFBOOT_SECTOR_SIZE;
}

static int RAMFUNCTION journal_read(uint8_t part, uintptr_t addr, void *buf,
    int len)
{
    uint8_t *dst = (uint8_t *)buf;
#ifdef EXT_FLASH
    if (PARTN_IS_EXT(part))
        return (ext_flash_read(addr, dst, len) == len) ? 0 : -1;
#endif
    while (len > 0) {
        int n = WOLFBOOT_FLASH_WRITE_UNIT -
            (int)(addr % WOLFBOOT_FLASH_WRITE_UNIT);
        if (n > len)
            n = len;
#ifdef NVM_FLASH_ECC
        /* A read of an erased ECC unit can fault, so check it first */
        if (hal_flash_is_erased(addr, n) == 1)
            XMEMSET(dst, FLASH_BYTE_ERASED, n);
        else
#endif
            XMEMCPY(dst, (void *)addr, n);
        addr += n;
        dst += n;
        len -= n;
    }
    return 0;
}

static int RAMFUNCTION journal_flash_write(uint8_t part, uintptr_t addr,
    const uint8_t *data, int len)
{
#ifdef EXT_FLASH
    if (PARTN_IS_EXT(part))
        return ext_flash_write(addr, data, len);
#endif
    return hal_flash_write(addr, data, len);
}

static int RAMFUNCTION journal_flash_erase(uint8_t part, uintptr_t addr,
    int len)
{
#ifdef EXT_FLASH
    if (PARTN_IS_EXT(part))
        return ext_flash_erase(addr, len);
#endif
    return hal_flash_erase(addr, len);
}

static void RAMFUNCTION journal_reset(struct journal *j)
{
    XMEMSET(j->trailer, FLASH_BYTE_ERASED, JOURNAL_TRAILER_SIZE);
    j->check_len = 0;
    j->next_slot = 0;
    j->next_seq = 0;
    j->state = JOURNAL_READY;
}

/* An unloaded journal has an empty RAM copy, so the trailer reads as missing
 * until a load succeeds */
static void RAMFUNCTION journal_unload(struct journal *j)
{
    journal_reset(j);
    j->state = JOURNAL_UNLOADED;
}

static int RAMFUNCTION journal_rec_ok(const struct journal_rec *rec)
{
    return (rec->tag == JOURNAL_TAG) && (rec->len >= 1) &&
        (rec->len <= sizeof(rec->data)) &&
        (rec->offset + rec->len <= JOURNAL_TRAILER_SIZE) &&
        (rec->crc == wb_crc32(rec, JOURNAL_REC_CRC_LEN));
}

struct journal_scan {
    int last;   /* slot of the last record, or -1 */
    int junk;   /* bad slots after the last record */
    int gap;    /* a record is missing */
    int commit; /* the commit record of the generation is present */
};

/* Replay the sector in use into the RAM copy and set up the next write.
 * Return -1 if a flash check fails. */
static int RAMFUNCTION journal_scan(uint8_t part, struct journal *j,
    uint32_t gen, struct journal_scan *s)
{
    uintptr_t base = journal_base(part, j);
    struct journal_rec rec;
    int slot, erased;

    s->last = -1;
    s->junk = 0;
    s->gap = 0;
    s->commit = 0;
    for (slot = JOURNAL_FIRST_SLOT; slot < JOURNAL_LOG_SLOTS; slot++) {
        uintptr_t addr = base + (uintptr_t)slot * JOURNAL_SLOT_SIZE;
        erased = part_is_erased(part, addr, JOURNAL_SLOT_SIZE);
        if (erased < 0)
            return -1;
        if (erased) {
            /* Stop once the rest of the log is blank */
            erased = part_is_erased(part, addr,
                (JOURNAL_LOG_SLOTS - slot) * JOURNAL_SLOT_SIZE);
            if (erased < 0)
                return -1;
            if (erased)
                break;
            continue;
        }
        if (journal_read(part, addr, &rec, sizeof(rec)) != 0) {
            s->junk++;
            continue;
        }
        if (journal_rec_ok(&rec)) {
            /* A retried append can potentially repeat the previous seq number.
             * Apply the repeat, as it is either the same record, or a later
             * write that reused the number after a failed append. */
            if ((rec.seq != j->next_seq) && (rec.seq + 1 != j->next_seq)) {
                s->gap = 1;
                break;
            }
            XMEMCPY((uint8_t *)j->trailer + rec.offset, rec.data, rec.len);
            if (rec.seq == j->next_seq) {
                j->next_seq++;
            }
        }
        else if (JOURNAL_DUAL && (rec.tag == JOURNAL_TAG_COMMIT) &&
                (rec.crc == wb_crc32(&rec, JOURNAL_REC_CRC_LEN)) &&
                (XMEMCMP(rec.data, &gen, sizeof(gen)) == 0)) {
            s->commit = 1;
        }
        else {
            s->junk++;
            continue;
        }
        s->last = slot;
        s->junk = 0;
    }
    if (s->last >= 0) {
        j->check_addr = base + (uintptr_t)s->last * JOURNAL_SLOT_SIZE;
        j->check_len = JOURNAL_SLOT_SIZE;
    }
    /* A write cut by the last reset can still read as erased, so the next
     * write skips the slot after the last record */
    j->next_slot = (uint16_t)(s->last + 2);
    return 0;
}

/* A journal never writes the in-place trailer area, so a magic there means
 * the sector holds a trailer in the in-place format. Return 1 if it was read
 * and -1 if a read fails. */
static int RAMFUNCTION journal_import(uint8_t part, struct journal *j)
{
    uintptr_t addr = journal_end(part) - JOURNAL_TRAILER_SIZE;
    uint32_t magic;

    if (journal_read(part, addr + JOURNAL_TRAILER_SIZE - 4, &magic, 4) != 0)
        return -1;
    if (magic != WOLFBOOT_MAGIC_TRAIL)
        return 0;
    if (journal_read(part, addr, j->trailer, JOURNAL_TRAILER_SIZE) != 0)
        return -1;
    j->check_addr = addr + JOURNAL_TRAILER_SIZE - 4;
    j->check_len = 4;
    j->state = JOURNAL_COMPACT;
    return 1;
}

/* Program one record into the next free slot and check it reads back. A
 * slot that is not erased, or that fails, is skipped. A failed program can
 * still land, so the record can end up in the log twice. */
static int RAMFUNCTION journal_append(uint8_t part, struct journal *j,
    uint16_t tag, uint16_t offset, const uint8_t *data, uint16_t len)
{
    union {
        struct journal_rec rec;
        uint8_t raw[JOURNAL_SLOT_SIZE];
    } buf, chk;
    uintptr_t base = journal_base(part, j);
    int tries = 0;

    XMEMSET(buf.raw, FLASH_BYTE_ERASED, sizeof(buf.raw));
    buf.rec.tag = tag;
    buf.rec.seq = j->next_seq;
    buf.rec.offset = offset;
    buf.rec.len = len;
    XMEMCPY(buf.rec.data, data, len);
    buf.rec.crc = wb_crc32(&buf.rec, JOURNAL_REC_CRC_LEN);

    while ((j->next_slot < JOURNAL_LOG_SLOTS) && (tries < 3)) {
        uintptr_t addr = base + (uintptr_t)j->next_slot * JOURNAL_SLOT_SIZE;
        j->next_slot++;
        if (part_is_erased(part, addr, JOURNAL_SLOT_SIZE) != 1)
            continue;
        tries++;
        if ((journal_flash_write(part, addr, buf.raw, JOURNAL_SLOT_SIZE) != 0)
                || (journal_read(part, addr, chk.raw, JOURNAL_SLOT_SIZE) != 0)
                || (XMEMCMP(buf.raw, chk.raw, JOURNAL_SLOT_SIZE) != 0)) {
            continue;
        }
        /* Header and commit records do not change the trailer */
        if (tag == JOURNAL_TAG) {
            XMEMCPY((uint8_t *)j->trailer + offset, data, len);
            j->next_seq++;
        }
        j->check_addr = addr;
        j->check_len = JOURNAL_SLOT_SIZE;
        return 0;
    }
    return -1;
}

#ifdef NVM_FLASH_JOURNAL_DUAL
/* Read the header of the sector in use. Return 1 if it is valid, 0 if not,
 * and -1 if a flash check fails. */
static int RAMFUNCTION journal_header(uint8_t part, struct journal *j,
    uint32_t *gen, uint16_t *count)
{
    uintptr_t addr = journal_base(part, j);
    struct journal_rec rec;
    int erased = part_is_erased(part, addr, JOURNAL_SLOT_SIZE);

    if (erased != 0)
        return (erased < 0) ? -1 : 0;
    if ((journal_read(part, addr, &rec, sizeof(rec)) != 0) ||
            (rec.tag != JOURNAL_TAG_HEADER) ||
            (rec.crc != wb_crc32(&rec, JOURNAL_REC_CRC_LEN)))
        return 0;
    XMEMCPY(gen, rec.data, sizeof(*gen));
    *count = rec.offset;
    return 1;
}

/* Replay the newest sector that holds a complete log. A new log is complete
 * once its commit record, or a record after its copy, is in flash. */
static void RAMFUNCTION journal_load(uint8_t part, struct journal *j)
{
    struct journal_scan s;
    uint32_t gen[2];
    uint16_t count[2];
    int valid[2], i, sec, newer;

    journal_unload(j);
    j->gen = 0;
    for (sec = 0; sec < 2; sec++) {
        j->active = (uint8_t)sec;
        valid[sec] = journal_header(part, j, &gen[sec], &count[sec]);
        if (valid[sec] < 0)
            return;
        if ((valid[sec] == 1) && (gen[sec] > j->gen))
            j->gen = gen[sec];
    }
    newer = (valid[1] == 1) && ((valid[0] != 1) || (gen[1] > gen[0]));
    for (i = 0; i < 2; i++) {
        sec = (i == 0) ? newer : !newer;
        if (valid[sec] != 1)
            continue;
        journal_unload(j);
        j->active = (uint8_t)sec;
        if (journal_scan(part, j, gen[sec], &s) != 0) {
            /* Drop the partial replay */
            journal_unload(j);
            return;
        }
        if (!s.commit && (j->next_seq <= count[sec]))
            continue;
        if (s.gap) {
            /* A record that was valid before is now unreadable */
            journal_reset(j);
            j->state = JOURNAL_ERASE;
            return;
        }
        j->state = JOURNAL_READY;
        return;
    }
    /* No complete log. The next write starts one in the sector before the
     * last one. */
    journal_reset(j);
    j->active = 0;
    i = journal_import(part, j);
    if (i < 0)
        journal_unload(j);
    else if (i == 0)
        j->state = JOURNAL_ERASE;
}

/* Start a new log in the other sector with a header, a copy of the trailer
 * and a commit record. The old log stays valid until the commit is in flash. */
static int RAMFUNCTION journal_newgen(uint8_t part, struct journal *j)
{
    uint32_t copy[JOURNAL_TRAILER_SIZE / 4];
    uint32_t gen = j->gen + 1;
    uint16_t count = 0;
    int i, ret;

    if (j->state == JOURNAL_UNLOADED)
        return -1;
    XMEMCPY(copy, j->trailer, JOURNAL_TRAILER_SIZE);
    for (i = 0; i < JOURNAL_TRAILER_SIZE; i += 4) {
        if (copy[i / 4] != FLASH_WORD_ERASED)
            count++;
    }
    j->active = (uint8_t)!j->active;
    ret = journal_flash_erase(part, journal_base(part, j),
        WOLFBOOT_SECTOR_SIZE);
    journal_reset(j);
    if (ret == 0) {
        ret = journal_append(part, j, JOURNAL_TAG_HEADER, count,
            (const uint8_t *)&gen, sizeof(gen));
        /* The load looks for the header in slot 0 only */
        if ((ret == 0) && (j->next_slot != 1))
            ret = -1;
    }
    for (i = 0; (ret == 0) && (i < JOURNAL_TRAILER_SIZE); i += 4) {
        if (copy[i / 4] != FLASH_WORD_ERASED) {
            ret = journal_append(part, j, JOURNAL_TAG, (uint16_t)i,
                (const uint8_t *)copy + i, 4);
        }
    }
    if (ret == 0) {
        ret = journal_append(part, j, JOURNAL_TAG_COMMIT, 0,
            (const uint8_t *)&gen, sizeof(gen));
    }
    if (ret != 0) {
        journal_unload(j);
        return ret;
    }
    j->gen = gen;
    return 0;
}

/* Start an empty log in the other sector */
static int RAMFUNCTION journal_clear(uint8_t part, struct journal *j)
{
    XMEMSET(j->trailer, FLASH_BYTE_ERASED, JOURNAL_TRAILER_SIZE);
    return journal_newgen(part, j);
}

static int RAMFUNCTION journal_compact(uint8_t part, struct journal *j)
{
    return journal_newgen(part, j);
}
#else
/* Replay the trailer sector into the RAM copy. The log reads as erased if the
 * erase marker is set, if a seq number is missing, or if it holds only bad
 * slots. */
static void RAMFUNCTION journal_load(uint8_t part, struct journal *j)
{
    struct journal_scan s;
    int ret;

    journal_unload(j);
    ret = journal_import(part, j);
    if (ret > 0)
        return;
    if ((ret < 0) || (journal_scan(part, j, 0, &s) != 0)) {
        /* Drop the partial replay */
        journal_unload(j);
        return;
    }
    /* The marker is programmed only before an erase. Any data there, even a
     * cut program, means that erase did not finish, and older records may
     * still read as valid. */
    ret = part_is_erased(part, journal_base(part, j) +
        (uintptr_t)JOURNAL_MARK_SLOT * JOURNAL_SLOT_SIZE, JOURNAL_SLOT_SIZE);
    if (ret < 0) {
        journal_unload(j);
        return;
    }
    if ((ret == 0) || s.gap || ((s.last < 0) && (s.junk > 0))) {
        journal_reset(j);
        j->state = JOURNAL_ERASE;
        return;
    }
    j->state = JOURNAL_READY;
}

/* Erase the trailer sector and start an empty log. If the sector is not
 * blank, program the erase marker first, so that a cut erase reads as
 * erased. If the marker is not written, fail without erasing. */
static int RAMFUNCTION journal_clear(uint8_t part, struct journal *j)
{
    uintptr_t base = journal_base(part, j);
    uintptr_t mark = base + (uintptr_t)JOURNAL_MARK_SLOT * JOURNAL_SLOT_SIZE;
    uint32_t buf[JOURNAL_SLOT_SIZE / 4];
    int ret;

    if (part_is_erased(part, base, WOLFBOOT_SECTOR_SIZE) != 1) {
        if (part_is_erased(part, mark, JOURNAL_SLOT_SIZE) == 1) {
            XMEMSET(buf, (uint8_t)~FLASH_BYTE_ERASED, sizeof(buf));
            (void)journal_flash_write(part, mark, (const uint8_t *)buf,
                JOURNAL_SLOT_SIZE);
        }
        /* A failed write may still write the marker, so check the slot */
        if (part_is_erased(part, mark, JOURNAL_SLOT_SIZE) != 0)
            return -1;
    }
    ret = journal_flash_erase(part, base, WOLFBOOT_SECTOR_SIZE);

    journal_reset(j);
    if (ret != 0)
        j->state = JOURNAL_UNLOADED;
    return ret;
}

/* Erase the sector and log the trailer again, four bytes per record. The
 * magic is the last group, so a cut leaves no trailer instead of a partial
 * one. */
static int RAMFUNCTION journal_compact(uint8_t part, struct journal *j)
{
    uint32_t copy[JOURNAL_TRAILER_SIZE / 4];
    int i, ret;

    XMEMCPY(copy, j->trailer, JOURNAL_TRAILER_SIZE);
    ret = journal_clear(part, j);
    for (i = 0; (ret == 0) && (i < JOURNAL_TRAILER_SIZE); i += 4) {
        if (copy[i / 4] != FLASH_WORD_ERASED) {
            ret = journal_append(part, j, JOURNAL_TAG, (uint16_t)i,
                (const uint8_t *)copy + i, 4);
        }
    }
    if (ret != 0) {
        /* The log in flash can now read as erased. Keep the trailer in RAM,
         * and write the log again before the next record. */
        XMEMCPY(j->trailer, copy, JOURNAL_TRAILER_SIZE);
        j->state = JOURNAL_ERASE;
    }
    return ret;
}
#endif /* NVM_FLASH_JOURNAL_DUAL */

static struct journal* RAMFUNCTION journal_of(uint8_t part)
{
    if (part == PART_BOOT)
        return &journals[0];
    if (part == PART_UPDATE)
        return &journals[1];
    return NULL;
}

/* Return the journal of a partition, reloaded if the sector was erased */
static struct journal* RAMFUNCTION journal_get(uint8_t part)
{
    struct journal *j = journal_of(part);

    if ((j != NULL) && ((j->state == JOURNAL_UNLOADED) ||
            ((j->check_len != 0) &&
            (part_is_erased(part, j->check_addr, j->check_len) == 1)))) {
        journal_load(part, j);
    }
    return j;
}

static int RAMFUNCTION journal_set(uint8_t part, uint16_t offset,
    const uint8_t *data, uint16_t len)
{
    struct journal *j;
    int ret;

    /* Reject a write outside the trailer */
    if (offset + len > JOURNAL_TRAILER_SIZE)
        return -1;
    j = journal_get(part);
    if ((j == NULL) || (j->state == JOURNAL_UNLOADED))
        return -1;
    if (j->state == JOURNAL_READY) {
        ret = journal_append(part, j, JOURNAL_TAG, offset, data, len);
        if ((ret == 0) || (j->next_slot < JOURNAL_LOG_SLOTS))
            return ret;
    }
    /* An invalid, in-place or full log starts again in an erased sector */
    ret = journal_compact(part, j);
    if (ret == 0)
        ret = journal_append(part, j, JOURNAL_TAG, offset, data, len);
    return ret;
}

static uint8_t* RAMFUNCTION get_trailer_at(uint8_t part, uint32_t at)
{
    static uint8_t erased = FLASH_BYTE_ERASED;
    struct journal *j = journal_get(part);

    if (j == NULL)
        return NULL;
    /* A position before the start of the trailer reads as erased */
    if (at > JOURNAL_TRAILER_SIZE - sizeof(uint32_t))
        return &erased;
    return (uint8_t *)j->trailer + JOURNAL_TRAILER_SIZE -
        (sizeof(uint32_t) + at);
}

static void RAMFUNCTION set_trailer_at(uint8_t part, uint32_t at, uint8_t val)
{
    (void)journal_set(part,
        (uint16_t)(JOURNAL_TRAILER_SIZE - (sizeof(uint32_t) + at)), &val, 1);
}

static void RAMFUNCTION set_partition_magic(uint8_t part)
{
    (void)journal_set(part, JOURNAL_TRAILER_SIZE - sizeof(uint32_t),
        (const uint8_t *)&wolfboot_magic_trail, sizeof(uint32_t));
}

/* Clear the trailer of a partition, as an erase of its trailer sector does.
 * The caller unlocks the flash. */
int RAMFUNCTION wolfBoot_clear_trailer(uint8_t part)
{
    struct journal *j = journal_get(part);

    if (j == NULL)
        return -1;
    return journal_clear(part, j);
}
#ifdef __CCRX__
#pragma section
#endif
#else
#ifdef __CCRX__
#pragma section FRAM
#endif
/**
 * @brief Get the trailer at a specific address
 *
 * This function retrieves the trailer at a specific address in external or
 * internal flash
 *
 * @param[in] part Partition number.
 * @param[in] at Address offset.
 * @return Pointer to the trailer at the specified address.
 */
static uint8_t* RAMFUNCTION get_trailer_at(uint8_t part, uint32_t at)
{
    uint8_t *ret = NULL;
    uint32_t sel_sec = 0;

    if (part == PART_BOOT) {
    #ifdef EXT_FLASH
        if (FLAGS_BOOT_EXT()){
            ext_flash_check_read(PART_BOOT_ENDFLAGS - (sizeof(uint32_t) + at),
                (void *)&ext_cache, sizeof(uint32_t));
            ret = (uint8_t *)&ext_cache;
        }
        else
    #endif
        {
            /* only internal flash should be writeonce */
        #ifdef NVM_FLASH_WRITEONCE
            sel_sec = nvm_select_fresh_sector(part);
        #endif
            ret = (void *)(PART_BOOT_ENDFLAGS -
                    (WOLFBOOT_SECTOR_SIZE * sel_sec + (sizeof(uint32_t) + at)));
        }
    }
    else if (part == PART_UPDATE) {
    #ifdef EXT_FLASH
        if (FLAGS_UPDATE_EXT()) {
            ext_flash_check_read(PART_UPDATE_ENDFLAGS - (sizeof(uint32_t) + at),
                (void *)&ext_cache, sizeof(uint32_t));
            ret = (uint8_t *)&ext_cache;
        }
        else
    #endif
        {
            /* only internal flash should be writeonce */
        #ifdef NVM_FLASH_WRITEONCE
            sel_sec = nvm_select_fresh_sector(part);
        #endif
            ret = (void *)(PART_UPDATE_ENDFLAGS -
                    (WOLFBOOT_SECTOR_SIZE * sel_sec + (sizeof(uint32_t) + at)));
        }
    }
    return ret;
}

/**
 * @brief Set the trailer at a specific address
 *
 * This function sets the trailer at a specific address in external or
 * internal flash.
 *
 * @param[in] part Partition number.
 * @param[in] at Address offset.
 * @param[in] val New value to set in the trailer.
 */
static void RAMFUNCTION set_trailer_at(uint8_t part, uint32_t at, uint8_t val)
{
    if (part == PART_BOOT) {
    #ifdef EXT_FLASH
        if (FLAGS_BOOT_EXT()) {
            /* use ext_cache and 32-bit writes to avoid any underlying hardware
             * issues with 1-byte write */
            ((uint8_t *)&ext_cache)[0] = val;
            ext_flash_check_write(PART_BOOT_ENDFLAGS - (sizeof(uint32_t) + at),
                (void *)&ext_cache, sizeof(uint32_t));
        }
        else
    #endif
        {
            trailer_write(part, PART_BOOT_ENDFLAGS - (sizeof(uint32_t) + at), val);
        }
    }
    else if (part == PART_UPDATE) {
    #ifdef EXT_FLASH
        if (FLAGS_UPDATE_EXT()) {
            /* use ext_cache and 32-bit writes to avoid any underlying hardware
             * issues with 1-byte write */
            ((uint8_t *)&ext_cache)[0] = val;
            ext_flash_check_write(PART_UPDATE_ENDFLAGS - (sizeof(uint32_t) + at),
                (void *)&ext_cache, sizeof(uint32_t));
        }
        else
    #endif
        {
            trailer_write(part, PART_UPDATE_ENDFLAGS - (sizeof(uint32_t) + at), val);
        }
    }
}

/**
 * @brief Set the partition magic trailer
 *
 * This function sets the partition magic trailer in external or internal flash.
 *
 * @param[in] part Partition number.
 */
static void RAMFUNCTION set_partition_magic(uint8_t part)
{
    if (part == PART_BOOT) {
    #ifdef EXT_FLASH
        if (FLAGS_BOOT_EXT()) {
            ext_flash_check_write(PART_BOOT_ENDFLAGS - sizeof(uint32_t),
                (void *)&wolfboot_magic_trail, sizeof(uint32_t));
        }
        else
    #endif
        {
            partition_magic_write(part, PART_BOOT_ENDFLAGS - sizeof(uint32_t));
        }
    }
    else if (part == PART_UPDATE) {
    #ifdef EXT_FLASH
        if (FLAGS_UPDATE_EXT()) {
            ext_flash_check_write(PART_UPDATE_ENDFLAGS - sizeof(uint32_t),
                (void *)&wolfboot_magic_trail, sizeof(uint32_t));
        }
        else
    #endif
        {
            partition_magic_write(part, PART_UPDATE_ENDFLAGS - sizeof(uint32_t));
        }
    }
}
#ifdef __CCRX__
#pragma section
#endif
#endif
#endif /* !MOCK_PARTITION_TRAILER */



#ifdef HAVE_PARTITION_TRAILERS
#ifdef __CCRX__
#pragma section FRAM
#endif
/**
 * @brief Get the magic trailer of a partition.
 *
 * This function retrieves the magic trailer of a fixed partition.
 *
 * @param[in] part Partition number.
 * @return Pointer to the magic trailer of the partition.
 */
static uint32_t* RAMFUNCTION get_partition_magic(uint8_t part)
{
    return (uint32_t *)get_trailer_at(part, 0);
}

static uint8_t* RAMFUNCTION get_partition_state(uint8_t part)
{
    return (uint8_t *)get_trailer_at(part, 1);
}


static void RAMFUNCTION set_partition_state(uint8_t part, uint8_t val)
{
    set_trailer_at(part, 1, val);
}

/* Update-sector flag helpers and the fixed-partition APIs below need the
 * fixed partition addresses and wolfboot_magic_trail, which a
 * CUSTOM_PARTITION_TRAILER / WOLFBOOT_NO_PARTITIONS build does not define.
 * The partition state APIs above stay available to custom-trailer builds. */
#ifdef WOLFBOOT_FIXED_PARTITIONS
/**
 * @brief Set the flags of an update sector.
 *
 * This function sets the flags of an update sector in a fixed partition.
 *
 * @param[in] pos Update sector position.
 * @param[in] val New flags value to set.
 * @return 0 on success, -1 on failure.
 */
static int RAMFUNCTION set_update_sector_flags(uint32_t pos, uint8_t val)
{
#if defined(WOLFBOOT_SPLIT_FLAGS) && !defined(MOCK_PARTITION_TRAILER)
    /* Change the first byte read, regardless of the CPU byte order. */
    ((uint8_t *)&ext_cache)[0] = val;
    return ext_flash_check_write(PART_UPDATE_SECTOR_ENDFLAGS -
        (sizeof(ext_cache) + 2 + pos), (const uint8_t *)&ext_cache,
        sizeof(ext_cache)) < 0 ? -1 : 0;
#else
    set_trailer_at(PART_UPDATE, 2 + pos, val);
    return 0;
#endif
}

/**
 * @brief Get the flags of an update sector.
 *
 * This function retrieves the flags of an update sector in a fixed partition.
 *
 * @param[in] pos Update sector position.
 * @return Pointer to the flags of the update sector, or NULL if they could
 *         not be read.
 */
static uint8_t* RAMFUNCTION get_update_sector_flags(uint32_t pos)
{
#if defined(WOLFBOOT_SPLIT_FLAGS) && !defined(MOCK_PARTITION_TRAILER)
    /* A short read would reuse stale progress from a different sector. */
    if (ext_flash_check_read(PART_UPDATE_SECTOR_ENDFLAGS -
            (sizeof(ext_cache) + 2 + pos), (uint8_t *)&ext_cache,
            sizeof(ext_cache)) != (int)sizeof(ext_cache)) {
        return NULL;
    }
    return (uint8_t *)&ext_cache;
#else
    return (uint8_t *)get_trailer_at(PART_UPDATE, 2 + pos);
#endif
}
#endif /* WOLFBOOT_FIXED_PARTITIONS */

/**
 * @brief Set the state of a partition.
 *
 * This function sets the state of a fixed partition.
 *
 * @param[in] part Partition number.
 * @param[in] newst New state value to set.
 * @return 0 on success, -1 on failure.
 */
int RAMFUNCTION wolfBoot_set_partition_state(uint8_t part, uint8_t newst)
{
    uint32_t *magic;
    uint8_t *state;
    if (part != PART_BOOT && part != PART_UPDATE)
        return -1;
    magic = get_partition_magic(part);
    if (*magic != WOLFBOOT_MAGIC_TRAIL)
        set_partition_magic(part);
    state = get_partition_state(part);
    if (*state != newst)
        set_partition_state(part, newst);
    return 0;
}

#ifdef WOLFBOOT_FIXED_PARTITIONS
/**
 * @brief Set the flag for sector
 *
 * This function sets the sector flag for update partition.
 *
 * @param[in] sector Sector number.
 * @param[in] newflag Nibble (4-bits) for sector flag
 * @return 0 on success, -1 on a split sector flag read or write failure.
 */
int RAMFUNCTION wolfBoot_set_update_sector_flag(uint16_t sector,
    uint8_t newflag)
{
    uint32_t *magic;
    uint8_t *flags;
    uint8_t fl_value;
    uint32_t pos = sector >> 1;

#ifdef WOLFBOOT_SECTOR_FLAGS_CONVERT
    newflag = (uint8_t)(~newflag) & 0x0F;
#endif

    magic = get_partition_magic(PART_UPDATE);
    if (*magic != wolfboot_magic_trail)
        set_partition_magic(PART_UPDATE);

    flags = get_update_sector_flags(pos);
#ifdef WOLFBOOT_SPLIT_FLAGS
    if (flags == NULL)
        return -1;
#endif
    if (sector == (pos << 1))
        fl_value = (*flags & 0xF0) | (newflag & 0x0F);
    else
        fl_value = ((newflag & 0x0F) << 4) | (*flags & 0x0F);
    if (fl_value != *flags)
        return set_update_sector_flags(pos, fl_value);
    return 0;
}
#endif /* WOLFBOOT_FIXED_PARTITIONS */

/**
 * @brief Get the state of a partition.
 *
 * This function retrieves the state of a fixed partition.
 *
 * @param[in] part Partition number.
 * @param[out] st Pointer to store the partition state.
 * @return 0 on success, -1 on failure.
 */
int RAMFUNCTION wolfBoot_get_partition_state(uint8_t part, uint8_t *st)
{
    uint32_t *magic;
    uint8_t *state;
    if (part != PART_BOOT && part != PART_UPDATE)
        return -1;
    magic = get_partition_magic(part);
    if (*magic != WOLFBOOT_MAGIC_TRAIL)
        return -1;
    state = get_partition_state(part);
    *st = *state;
    return 0;
}

#ifdef WOLFBOOT_FIXED_PARTITIONS
/**
 * @brief Get the flag for sector
 *
 * This function retrieves the sector flag for update partition.
 *
 * To use a different flag location, build with CUSTOM_PARTITION_TRAILER and
 * provide get_trailer_at(), set_trailer_at() and set_partition_magic().
 *
 * @param[in] sector Sector number.
 * @param[out] flag Nibble (4-bits) for sector flags
 * @return 0 on success, -1 if the UPDATE partition has no trailer magic,
 *         WOLFBOOT_SECTOR_FLAG_EIO if the flags could not be read.
 */
int wolfBoot_get_update_sector_flag(uint16_t sector, uint8_t *flag)
{
    uint32_t *magic;
    uint8_t *flags;
    uint32_t pos = sector >> 1;
    magic = get_partition_magic(PART_UPDATE);
    if (*magic != WOLFBOOT_MAGIC_TRAIL)
        return -1;
    flags = get_update_sector_flags(pos);
#ifdef WOLFBOOT_SPLIT_FLAGS
    if (flags == NULL)
        return WOLFBOOT_SECTOR_FLAG_EIO;
#endif
    if (sector == (pos << 1))
        *flag = *flags & 0x0F;
    else
        *flag = (*flags & 0xF0) >> 4;
#ifdef WOLFBOOT_SECTOR_FLAGS_CONVERT
    *flag = (uint8_t)(~*flag) & 0x0F;
#endif
    return 0;
}

/**
 * @brief Erase a partition.
 *
 * This function erases a partition. It manages the flash lock internally:
 * the target flash (internal or external) is unlocked before the erase and
 * locked again before returning. Callers do not need to unlock the flash
 * beforehand, and on return the flash is left locked.
 *
 * @param[in] part Partition number.
 */
void RAMFUNCTION wolfBoot_erase_partition(uint8_t part)
{
    uintptr_t address = 0;
    int size = 0;

    switch (part) {
        case PART_BOOT:
            address = (uintptr_t)WOLFBOOT_PARTITION_BOOT_ADDRESS;
            size = WOLFBOOT_PARTITION_SIZE;
            break;
        case PART_UPDATE:
            address = (uintptr_t)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
            size = WOLFBOOT_PARTITION_UPDATE_SIZE;
            break;
        case PART_SWAP:
            address = (uintptr_t)WOLFBOOT_PARTITION_SWAP_ADDRESS;
            size = WOLFBOOT_SECTOR_SIZE;
            break;
        default:
            break;
    }

    if (size <= 0)
        return;
    if (PARTN_IS_EXT(part))
        ext_flash_unlock();
    else
        hal_flash_unlock();
#ifdef NVM_FLASH_JOURNAL
    /* The journal clears its own sectors, so a cut erase cannot leave a
     * damaged log */
    if (part != PART_SWAP) {
        size -= WOLFBOOT_TRAILER_SECTORS * WOLFBOOT_SECTOR_SIZE;
        (void)wolfBoot_clear_trailer(part);
    }
#endif
    if (PARTN_IS_EXT(part)) {
        ext_flash_erase(address, size);
        ext_flash_lock();
    } else {
        hal_flash_erase(address, size);
        hal_flash_lock();
    }
}

#if defined(EXT_ENCRYPTED) && defined(WOLFBOOT_PARTITION_FLAGS_HOME) && \
    !defined(NVM_FLASH_WRITEONCE) && !defined(CUSTOM_PARTITION_TRAILER)
static int RAMFUNCTION clear_home_update_flags(uintptr_t sector);
#endif

/**
 * @brief Update trigger function.
 *
 * This function sets the update partition state to "IMG_STATE_UPDATING".
 * Fixed trailers normally erase the sector holding the UPDATE state. When
 * it shares BOOT with the encryption key, preserve the other trailer data.
 * NVM_FLASH_WRITEONCE selects the fresh sector from the erased flags,
 * and with FLAGS_INVERT the image fill byte may differ from erased flash.
 * FLAGS_HOME moves both state and sector flags into BOOT. With
 * PARTITION_FLAGS_HOME alone, the trigger rewrites the state in BOOT and
 * leaves the sector flags in UPDATE untouched. Erase the UPDATE partition
 * before storing a new image.
 *
 * NVM_FLASH_JOURNAL clears its own log. A custom trailer shares no sector
 * with the image, so the trigger skips the erase. FLAGS_UPDATE_EXT selects
 * which flash to unlock and lock around the state update.
 */
void RAMFUNCTION wolfBoot_update_trigger(void)
{
    uint8_t st = IMG_STATE_UPDATING;
#if !defined(NVM_FLASH_JOURNAL) && !defined(CUSTOM_PARTITION_TRAILER)
    uintptr_t lastSector = ((PART_UPDATE_ENDFLAGS - 1) / WOLFBOOT_SECTOR_SIZE) * WOLFBOOT_SECTOR_SIZE;
#endif
#ifdef NVM_FLASH_WRITEONCE
    uint8_t selSec = 0;
#endif

    /* erase the sector flags */
    if (FLAGS_UPDATE_EXT()) {
        ext_flash_unlock();
    } else {
        hal_flash_unlock();
    }

#ifdef NVM_FLASH_JOURNAL
    /* The clear starts a new log without the flags of the previous update.
     * If it fails, do not set UPDATING on top of the old flags. */
    if (wolfBoot_clear_trailer(PART_UPDATE) == 0)
        wolfBoot_set_partition_state(PART_UPDATE, st);
#else
    /* NVM_FLASH_WRITEONCE needs erased flags since it selects the fresh
     * partition based on how many flags are non-erased
     * FLAGS_INVERT needs erased flags because the bin-assemble's fill byte may
     * not match what's in wolfBoot
     * A custom trailer does not share a sector with the update image, so
     * nothing is erased: it may already hold the image to be installed. */
#ifdef CUSTOM_PARTITION_TRAILER
    wolfBoot_set_partition_state(PART_UPDATE, st);
#else
    if (FLAGS_UPDATE_EXT()) {
        ext_flash_erase(lastSector, WOLFBOOT_SECTOR_SIZE);
        wolfBoot_set_partition_state(PART_UPDATE, st);
    } else {
#ifndef NVM_FLASH_WRITEONCE
#if defined(EXT_ENCRYPTED) && defined(WOLFBOOT_PARTITION_FLAGS_HOME)
        if (clear_home_update_flags(lastSector) == 0)
            wolfBoot_set_partition_state(PART_UPDATE, st);
#else
        hal_flash_erase(lastSector, WOLFBOOT_SECTOR_SIZE);
        wolfBoot_set_partition_state(PART_UPDATE, st);
#endif
#else
        uint32_t magic = WOLFBOOT_MAGIC_TRAIL;
        uint32_t offset = SECTOR_FLAGS_SIZE;
        uint8_t state_patch[1 + sizeof(uint32_t)];
        uintptr_t src_sector;
        uintptr_t dst_sector;
        int ret;
#ifdef WOLFBOOT_PARTITION_FLAGS_HOME
        offset -= (PART_BOOT_ENDFLAGS - PART_UPDATE_ENDFLAGS);
#endif
        selSec = nvm_select_fresh_sector(PART_UPDATE);
        src_sector = lastSector - WOLFBOOT_SECTOR_SIZE * selSec;
        dst_sector = lastSector - WOLFBOOT_SECTOR_SIZE * !selSec;
        /* write to the non selected sector */
        ret = hal_flash_erase(dst_sector, WOLFBOOT_SECTOR_SIZE);

        if (ret == 0) {
            state_patch[0] = IMG_STATE_UPDATING;
            memcpy(state_patch + 1, &magic, sizeof(uint32_t));
            ret = nvm_sector_copy_with_patch(src_sector, dst_sector, offset,
                state_patch, sizeof(state_patch), 0);
        }
        if (ret == 0) {
            /* erase the previously selected sector */
            (void)hal_flash_erase(src_sector, WOLFBOOT_SECTOR_SIZE);
        }
        /* The staged sector may hold the firmware key/nonce (see
         * ENCRYPT_CACHE under NVM_FLASH_WRITEONCE): scrub it, as the
         * partition-trailer helpers do, before releasing the flash
         * lock. */
        nvm_cache_scrub();
#endif
    }
#endif /* CUSTOM_PARTITION_TRAILER */
#endif /* NVM_FLASH_JOURNAL */

    if (FLAGS_UPDATE_EXT()) {
        ext_flash_lock();
    } else {
        hal_flash_lock();
    }
}

/**
 * @brief Trigger an update of the given partition.
 *
 * PART_UPDATE is the same as wolfBoot_update_trigger. A fixed-slot dual-boot
 * application running from the update partition, which wrote the new image
 * to the BOOT partition, passes PART_BOOT to set that partition to
 * "IMG_STATE_UPDATING". PART_BOOT is not supported where the BOOT partition
 * trailer holds other state (NVM_FLASH_WRITEONCE, NVM_FLASH_JOURNAL,
 * FLAGS_HOME, PARTITION_FLAGS_HOME, or an encryption key kept in flash).
 *
 * @param part PART_BOOT or PART_UPDATE.
 */
void RAMFUNCTION wolfBoot_update_trigger_part(uint8_t part)
{
    if (part == PART_UPDATE) {
        wolfBoot_update_trigger();
    }
#if !defined(NVM_FLASH_WRITEONCE) && !defined(NVM_FLASH_JOURNAL) && \
    !defined(WOLFBOOT_PARTITION_FLAGS_HOME) && (!defined(EXT_ENCRYPTED) || defined(MMU))
    else if (part == PART_BOOT) {
        uint8_t st = IMG_STATE_UPDATING;
#ifndef CUSTOM_PARTITION_TRAILER
        uintptr_t lastSector = ((PART_BOOT_ENDFLAGS - 1) /
            WOLFBOOT_SECTOR_SIZE) * WOLFBOOT_SECTOR_SIZE;
#endif

        if (FLAGS_BOOT_EXT()) {
            ext_flash_unlock();
#ifndef CUSTOM_PARTITION_TRAILER
            ext_flash_erase(lastSector, WOLFBOOT_SECTOR_SIZE);
#endif
            wolfBoot_set_partition_state(PART_BOOT, st);
            ext_flash_lock();
        } else {
            hal_flash_unlock();
#ifndef CUSTOM_PARTITION_TRAILER
            hal_flash_erase(lastSector, WOLFBOOT_SECTOR_SIZE);
#endif
            wolfBoot_set_partition_state(PART_BOOT, st);
            hal_flash_lock();
        }
    }
#endif
}

#endif /* WOLFBOOT_FIXED_PARTITIONS */

/**
 * @brief Success function for a given partition.
 *
 * This function updates the state of the BOOT or UPDATE partition to
 * "IMG_STATE_SUCCESS", using the flash unlock and lock functions that match
 * where that partition lives. A dual-boot image running from the update
 * partition confirms itself with PART_UPDATE. If the EXT_ENCRYPTED macro is
 * defined, it calls wolfBoot_erase_encrypt_key function, unless the
 * partitions stay encrypted in flash (WOLFBOOT_RAM_DECRYPT_EXT) and the key
 * is needed on every boot.
 *
 * @param part PART_BOOT or PART_UPDATE.
 */
void RAMFUNCTION wolfBoot_success_part(uint8_t part)
{
    uint8_t st = IMG_STATE_SUCCESS;

    if ((part != PART_BOOT) && (part != PART_UPDATE))
        return;
    if (((part == PART_BOOT) && FLAGS_BOOT_EXT()) ||
            ((part == PART_UPDATE) && FLAGS_UPDATE_EXT())) {
        ext_flash_unlock();
        wolfBoot_set_partition_state(part, st);
        ext_flash_lock();
    } else {
        hal_flash_unlock();
        wolfBoot_set_partition_state(part, st);
        hal_flash_lock();
    }
#if defined(EXT_ENCRYPTED) && !defined(WOLFBOOT_RAM_DECRYPT_EXT)
    wolfBoot_erase_encrypt_key();
#endif
}

/**
 * @brief Success function.
 *
 * This function updates the boot partition state to "IMG_STATE_SUCCESS".
 * See wolfBoot_success_part.
 */
void RAMFUNCTION wolfBoot_success(void)
{
    wolfBoot_success_part(PART_BOOT);
}
#ifdef __CCRX__
#pragma section
#endif
#endif /* HAVE_PARTITION_TRAILERS */

#ifdef WOLFBOOT_PERSIST_FAILURE_STATUS
/* Persistent failure diagnostics.
 *
 * Failure records are stored in a dedicated region of WOLFBOOT_DIAGNOSTICS_SECTORS
 * erase sectors, starting at WOLFBOOT_DIAGNOSTICS_ADDRESS. The region is a
 * log-structured store managed as a circular log over the sectors:
 *
 *  - Each sector begins with a 16-byte header carrying a generation counter;
 *    the sector with the highest generation is the active (newest) one.
 *  - New records are appended to the active sector.
 *  - When the active sector fills, the next sector in the ring (the oldest one)
 *    is erased and becomes active. The other sectors are retained as history
 *    until the ring wraps around to them.
 *
 *  With a single sector (WOLFBOOT_DIAGNOSTICS_SECTORS == 1), when the sector
 *  fills it is erased and restarted, discarding all previous records.
 */

#ifndef WOLFBOOT_DIAGNOSTICS_ADDRESS
#error "WOLFBOOT_PERSIST_FAILURE_STATUS requires WOLFBOOT_DIAGNOSTICS_ADDRESS"
#endif

#ifndef WOLFBOOT_DIAGNOSTICS_SECTORS
#define WOLFBOOT_DIAGNOSTICS_SECTORS 2
#endif
#if WOLFBOOT_DIAGNOSTICS_SECTORS < 1
#error "WOLFBOOT_DIAGNOSTICS_SECTORS must be >= 1"
#endif

#if defined(EXT_FLASH) && defined(WOLFBOOT_DIAGNOSTICS_EXT)
#define DIAG_IS_EXT 1
#else
#define DIAG_IS_EXT 0
#endif

#define DIAG_HDR_MAGIC      0x47414944UL /* "DIAG" */
#define DIAG_FORMAT_VERSION 1U
#define DIAG_N_SECTORS      WOLFBOOT_DIAGNOSTICS_SECTORS
#define DIAG_SECTOR_SIZE    WOLFBOOT_SECTOR_SIZE
#define DIAG_SECTOR_ADDR(i) ((haladdr_t)(WOLFBOOT_DIAGNOSTICS_ADDRESS) + \
                             (haladdr_t)(i) * DIAG_SECTOR_SIZE)

#ifndef WOLFBOOT_DIAGNOSTICS_RECORD_SIZE
#if defined(NVM_FLASH_ECC) && (WOLFBOOT_FLASH_WRITE_UNIT > 16)
/* ECC flash programs a unit once, so use one write unit per record */
#define WOLFBOOT_DIAGNOSTICS_RECORD_SIZE WOLFBOOT_FLASH_WRITE_UNIT
#else
#define WOLFBOOT_DIAGNOSTICS_RECORD_SIZE 16U
#endif
#endif
#define DIAG_HDR_SIZE       WOLFBOOT_DIAGNOSTICS_RECORD_SIZE
#define DIAG_RECORD_SIZE    WOLFBOOT_DIAGNOSTICS_RECORD_SIZE
#define DIAG_SLOTS_PER_SECTOR ((DIAG_SECTOR_SIZE - DIAG_HDR_SIZE) / DIAG_RECORD_SIZE)

struct wolfBoot_diag_header {
    uint32_t magic;
    uint32_t generation;
    uint32_t format_version;
    uint32_t crc; /* CRC32 over the preceding 12 bytes */
};

typedef char diag_record_size_check[
    (sizeof(struct wolfBoot_failure_record) <= DIAG_RECORD_SIZE) ? 1 : -1];
typedef char diag_header_size_check[
    (sizeof(struct wolfBoot_diag_header) <= DIAG_HDR_SIZE) ? 1 : -1];
typedef char diag_record_min_check[(DIAG_RECORD_SIZE >= 16U) ? 1 : -1];
typedef char diag_slots_check[(DIAG_SLOTS_PER_SECTOR >= 1) ? 1 : -1];

static int RAMFUNCTION diag_read(haladdr_t addr, void *buf, uint32_t len)
{
#if DIAG_IS_EXT
    return ext_flash_read(addr, (uint8_t *)buf, len);
#else
#ifdef NVM_FLASH_ECC
    /* A read of erased ECC flash can fault, so check it first */
    if (hal_flash_is_erased(addr, (int)len) == 1) {
        XMEMSET(buf, FLASH_BYTE_ERASED, len);
        return (int)len;
    }
#endif
    XMEMCPY(buf, (void *)(uintptr_t)addr, len);
    return (int)len;
#endif
}

static int RAMFUNCTION diag_read_header(haladdr_t sector_addr,
        struct wolfBoot_diag_header *hdr)
{
    if (diag_read(sector_addr, hdr, sizeof(*hdr)) != (int)sizeof(*hdr))
        return -1;
    if (hdr->magic != DIAG_HDR_MAGIC)
        return -1;
    if (hdr->format_version != DIAG_FORMAT_VERSION)
        return -1;
    if (wb_crc32(hdr, 12) != hdr->crc)
        return -1;
    return 0;
}

static int RAMFUNCTION diag_read_record(haladdr_t sector_addr, int slot,
        struct wolfBoot_failure_record *rec)
{
    haladdr_t addr = sector_addr + DIAG_HDR_SIZE +
        (haladdr_t)slot * DIAG_RECORD_SIZE;
    if (diag_read(addr, rec, sizeof(*rec)) != (int)sizeof(*rec))
        return -1;
    if (wb_crc32(rec, 12) != rec->crc)
        return -1;
    return 0;
}

static int RAMFUNCTION diag_sector_count(haladdr_t sector_addr)
{
    /* The number of records is the index of the first record that fails to
     * decode. */
    struct wolfBoot_failure_record rec;
    int n = 0;
    while (n < (int)DIAG_SLOTS_PER_SECTOR) {
        if (diag_read_record(sector_addr, n, &rec) != 0)
            break;
        n++;
    }
    return n;
}

static int RAMFUNCTION diag_scan(uint32_t *gen, int *count, int *active)
{
    struct wolfBoot_diag_header hdr;
    uint32_t best_gen = 0;
    int i, nvalid = 0;

    *active = -1;
    for (i = 0; i < DIAG_N_SECTORS; i++) {
        if (diag_read_header(DIAG_SECTOR_ADDR(i), &hdr) == 0) {
            gen[i] = hdr.generation;
            count[i] = diag_sector_count(DIAG_SECTOR_ADDR(i));
            if (*active < 0 || hdr.generation > best_gen) {
                best_gen = hdr.generation;
                *active = i;
            }
            nvalid++;
        }
        else {
            gen[i] = 0;
            count[i] = -1;
        }
    }
    return nvalid;
}

/* Order the valid sector indices from oldest to newest into order[]. */
static int RAMFUNCTION diag_ordered(int *order, uint32_t *gen, int *count)
{
    int active, k = 0, step;
    if (diag_scan(gen, count, &active) == 0)
        return 0;
    for (step = 1; step <= DIAG_N_SECTORS; step++) {
        int idx = (active + step) % DIAG_N_SECTORS;
        if (count[idx] >= 0)
            order[k++] = idx;
    }
    return k;
}

static void RAMFUNCTION diag_unlock(void)
{
#if DIAG_IS_EXT
    ext_flash_unlock();
#else
    hal_flash_unlock();
#endif
}

static void RAMFUNCTION diag_lock(void)
{
#if DIAG_IS_EXT
    ext_flash_lock();
#else
    hal_flash_lock();
#endif
}

static int RAMFUNCTION diag_erase(haladdr_t addr, uint32_t len)
{
    int ret;
#if DIAG_IS_EXT
    ret = ext_flash_erase(addr, len);
#else
    ret = hal_flash_erase(addr, len);
#endif
    return (ret < 0) ? -1 : 0;
}

#if defined(__WOLFBOOT) || defined(UNIT_TEST)
static int RAMFUNCTION diag_write(haladdr_t addr, const void *buf, uint32_t len)
{
    int ret;
#if DIAG_IS_EXT
    ret = ext_flash_write(addr, (const uint8_t *)buf, len);
#else
    ret = hal_flash_write(addr, (const uint8_t *)buf, len);
#endif
    return (ret < 0) ? -1 : 0;
}

static int RAMFUNCTION diag_write_header(haladdr_t sector_addr, uint32_t generation)
{
    struct wolfBoot_diag_header hdr;
    uint8_t slot[DIAG_HDR_SIZE] XALIGNED_STACK(4);
    XMEMSET(&hdr, 0, sizeof(hdr));
    hdr.magic = DIAG_HDR_MAGIC;
    hdr.generation = generation;
    hdr.format_version = DIAG_FORMAT_VERSION;
    hdr.crc = wb_crc32(&hdr, 12);
    XMEMSET(slot, 0xFF, sizeof(slot));
    XMEMCPY(slot, &hdr, sizeof(hdr));
    return diag_write(sector_addr, slot, DIAG_HDR_SIZE);
}

/* Highest sequence number present across all sectors (0 if none). */
static uint32_t RAMFUNCTION diag_max_seq(int *count)
{
    struct wolfBoot_failure_record rec;
    uint32_t maxseq = 0;
    int i;
    for (i = 0; i < DIAG_N_SECTORS; i++) {
        if (count[i] > 0 &&
                diag_read_record(DIAG_SECTOR_ADDR(i), count[i] - 1, &rec) == 0) {
            if (rec.seq > maxseq)
                maxseq = rec.seq;
        }
    }
    return maxseq;
}

static int RAMFUNCTION diag_slot_is_erased(haladdr_t sector_addr, int slot)
{
    haladdr_t addr = sector_addr + DIAG_HDR_SIZE +
        (haladdr_t)slot * DIAG_RECORD_SIZE;
#if DIAG_IS_EXT
    return ext_flash_is_erased(addr, DIAG_RECORD_SIZE) == 1;
#else
    return hal_flash_is_erased(addr, DIAG_RECORD_SIZE) == 1;
#endif
}

int RAMFUNCTION wolfBoot_record_failure(uint8_t phase, uint8_t cause,
        uint8_t partition, uint32_t fw_version)
{
    uint32_t gen[DIAG_N_SECTORS];
    int count[DIAG_N_SECTORS];
    struct wolfBoot_failure_record rec;
    uint8_t slot[DIAG_RECORD_SIZE] XALIGNED_STACK(4);
    uint32_t seq, active_gen;
    int active, active_count, ret;

    diag_unlock();

    if (diag_scan(gen, count, &active) == 0) {
        /* Region empty: initialize sector 0 at generation 1. */
        if (diag_erase(DIAG_SECTOR_ADDR(0), DIAG_SECTOR_SIZE) != 0 ||
                diag_write_header(DIAG_SECTOR_ADDR(0), 1) != 0) {
            diag_lock();
            return -1;
        }
        active = 0;
        gen[0] = 1;
        count[0] = 0;
    }

    seq = diag_max_seq(count) + 1;
    active_gen = gen[active];
    active_count = count[active];

    if (active_count >= (int)DIAG_SLOTS_PER_SECTOR ||
            !diag_slot_is_erased(DIAG_SECTOR_ADDR(active), active_count)) {
        /* Active sector full, or the next slot holds a torn write that cannot
         * be reprogrammed: rotate into the next sector. */
        int target = (active + 1) % DIAG_N_SECTORS;
        if (diag_erase(DIAG_SECTOR_ADDR(target), DIAG_SECTOR_SIZE) != 0 ||
                diag_write_header(DIAG_SECTOR_ADDR(target), active_gen + 1) != 0) {
            diag_lock();
            return -1;
        }
        active = target;
        active_count = 0;
    }

    XMEMSET(&rec, 0, sizeof(rec));
    rec.seq = seq;
    rec.phase = phase;
    rec.cause = cause;
    rec.partition = partition;
    rec.fw_version = fw_version;
    rec.crc = wb_crc32(&rec, 12);

    XMEMSET(slot, 0xFF, sizeof(slot));
    XMEMCPY(slot, &rec, sizeof(rec));
    ret = diag_write(DIAG_SECTOR_ADDR(active) + DIAG_HDR_SIZE +
            (uint32_t)active_count * DIAG_RECORD_SIZE, slot, DIAG_RECORD_SIZE);

    diag_lock();
    return ret;
}
#endif /* __WOLFBOOT || UNIT_TEST */

int wolfBoot_get_failure_count(void)
{
    uint32_t gen[DIAG_N_SECTORS];
    int count[DIAG_N_SECTORS];
    int active, i, total = 0;
    diag_scan(gen, count, &active);
    for (i = 0; i < DIAG_N_SECTORS; i++)
        if (count[i] >= 0)
            total += count[i];
    return total;
}

int wolfBoot_get_failure(int index, struct wolfBoot_failure_record *out)
{
    uint32_t gen[DIAG_N_SECTORS];
    int count[DIAG_N_SECTORS];
    int order[DIAG_N_SECTORS];
    int k, i, total = 0, fwd;

    if (out == NULL)
        return -1;

    k = diag_ordered(order, gen, count);
    for (i = 0; i < k; i++)
        total += count[order[i]];
    if (index < 0 || index >= total)
        return -1;

    fwd = total - 1 - index;
    for (i = 0; i < k; i++) {
        int c = count[order[i]];
        if (fwd < c)
            return diag_read_record(DIAG_SECTOR_ADDR(order[i]), fwd, out);
        fwd -= c;
    }
    return -1;
}

int wolfBoot_clear_failures(void)
{
    int ret = 0, i;
    diag_unlock();
    for (i = 0; i < DIAG_N_SECTORS && ret == 0; i++)
        ret = diag_erase(DIAG_SECTOR_ADDR(i), DIAG_SECTOR_SIZE);
    diag_lock();
    return ret;
}
#endif /* WOLFBOOT_PERSIST_FAILURE_STATUS */

/**
 * @brief Find header function.
 *
 * This function searches for a specific header type in the given buffer.
 * It returns the length of the header and sets the 'ptr' parameter to the
 * position of the header if found.
 * @param haystack Pointer to the buffer to search for the header.
 * @param type The type of header to search for.
 * @param ptr Pointer to store the position of the header.
 *
 * @return uint16_t The length of the header found, or 0 if not found.
 *
 */
uint16_t wolfBoot_find_header(uint8_t *haystack, uint16_t type, uint8_t **ptr)
{
    uint8_t *p;
    uint16_t len, htype;
    uintptr_t p_addr, max_addr;

    *ptr = NULL;

    if (haystack == NULL) {
        unit_dbg("Illegal address (NULL)\n");
        return 0;
    }

    p_addr = (uintptr_t)haystack;
    if (p_addr < IMAGE_HEADER_OFFSET) {
        unit_dbg("Illegal address (too low)\n");
        return 0;
    }

    max_addr = p_addr - IMAGE_HEADER_OFFSET;
    if (max_addr > (UINTPTR_MAX - IMAGE_HEADER_SIZE)) {
        unit_dbg("Illegal address (overflow)\n");
        return 0;
    }
    max_addr += IMAGE_HEADER_SIZE;

    if (p_addr > max_addr) {
        unit_dbg("Illegal address (too high)\n");
        return 0;
    }

    while (p_addr < max_addr) {
        if ((max_addr - p_addr) < 4U) {
            break;
        }
        p = (uint8_t *)p_addr;
        htype = p[0] | (p[1] << 8);
        if (htype == 0) {
            unit_dbg("Explicit end of options reached\n");
            break;
        }
        /* skip unaligned half-words and padding bytes */
        if ((p[0] == HDR_PADDING) || ((p_addr & 0x01U) != 0U)) {
            p_addr++;
            continue;
        }

        len = p[2] | (p[3] << 8);
        /* check len (compare in a 32-bit domain: a uint16_t cast of the
         * header budget wraps for headers >= 64 KiB and rejects every
         * field) */
        if ((uint32_t)(4U + len) >
            (uint32_t)(IMAGE_HEADER_SIZE - IMAGE_HEADER_OFFSET)) {
            unit_dbg("This field is too large (bigger than the space available "
                     "in the current header)\n");
            unit_dbg("%u %u %u\n", (unsigned int)len,
                     (unsigned int)IMAGE_HEADER_SIZE,
                     (unsigned int)IMAGE_HEADER_OFFSET);
            break;
        }
        /* check max pointer */
        if ((max_addr - p_addr) < (uintptr_t)(4U + len)) {
            unit_dbg("This field is too large and would overflow the image "
                     "header\n");
            break;
        }

        if (htype == type) {
            /* found, return pointer to data portion */
            *ptr = (uint8_t *)(p_addr + 4U);
            return len;
        }
        p_addr += (uintptr_t)(4U + len);
    }
    return 0;
}

#ifdef EXT_FLASH
uint8_t hdr_cpy[IMAGE_HEADER_SIZE] XALIGNED(4);
int hdr_cpy_done = 0;
#endif

/**
 * @brief Convert little-endian to native-endian (uint32_t).
 *
 * This function converts a little-endian 32-bit value to the native-endian format.
 * It is used to handle endianness differences when reading data from memory.
 *
 * @param val The value to convert.
 *
 * @return The converted value.
 */
static inline uint32_t im2n(uint32_t val)
{
#ifdef BIG_ENDIAN_ORDER
    val = (((val & 0x000000FF) << 24) |
           ((val & 0x0000FF00) <<  8) |
           ((val & 0x00FF0000) >>  8) |
           ((val & 0xFF000000) >> 24));
#endif
  return val;
}

/**
 * @brief Convert little-endian to native-endian (uint16_t).
 *
 * This function converts a little-endian 16-bit value to the native-endian format.
 * It is used to handle endianness differences when reading data from memory.
 *
 * @param val The value to convert.
 * @return uint16_t The converted value.

 */
static inline uint16_t im2ns(uint16_t val)
{
#ifdef BIG_ENDIAN_ORDER
    val = (((val & 0x000000FF) << 8) |
           ((val & 0x0000FF00) >>  8));
#endif
  return val;
}

#ifdef DELTA_UPDATES

/* forward declaration */
static uint8_t* wolfBoot_get_image_from_part(uint8_t part);

/**
 * @brief Get delta update information.
 *
 * This function retrieves the delta update information for a given partition.
 * It checks if the partition is extended, reads the image header, and returns
 * the delta image offset and size. The 'inverse' flag indicates whether to get
 * the inverse delta information or regular delta information.
 *
 * @param part The partition to check for delta update information.
 * @param inverse Flag to indicate if the delta update is inverse.
 * @param img_offset Pointer to store the delta image offset.
 * @param img_size Pointer to store the delta image size.
 *
 * @return int 0 if successful, -1 if not found or an error occurred.
 *
 */
int wolfBoot_get_delta_info(uint8_t part, int inverse, uint32_t **img_offset,
    uint32_t **img_size, uint8_t **base_hash, uint16_t *base_hash_size)
{
    uint32_t *magic = NULL;
    uint8_t *image = wolfBoot_get_image_from_part(part);

    /* Don't check image against NULL to allow using address 0x00000000 */
    magic = (uint32_t *)image;
    if (*magic != WOLFBOOT_MAGIC)
        return -1;
    if (inverse) {
        if (wolfBoot_find_header((uint8_t *)(image + IMAGE_HEADER_OFFSET),
                    HDR_IMG_DELTA_INVERSE, (uint8_t **)img_offset)
                        != sizeof(uint32_t)) {
            return -1;
        }
        if (wolfBoot_find_header((uint8_t *)(image + IMAGE_HEADER_OFFSET),
                    HDR_IMG_DELTA_INVERSE_SIZE, (uint8_t **)img_size)
                        != sizeof(uint32_t)) {
            return -1;
        }
    } else {
        *img_offset = 0x0000000;
        if (wolfBoot_find_header((uint8_t *)(image + IMAGE_HEADER_OFFSET),
                    HDR_IMG_DELTA_SIZE, (uint8_t **)img_size)
                        != sizeof(uint32_t)) {
            return -1;
        }
    }
    *base_hash_size = wolfBoot_find_header((uint8_t *)(image + IMAGE_HEADER_OFFSET),
            HDR_IMG_DELTA_BASE_HASH, base_hash);
    return 0;
}
#endif


/* Reading a field of an encrypted header means decrypting it first, which
 * only the bootloader can do: an application linking this file has neither
 * the cipher state nor the key. */
#if defined(EXT_ENCRYPTED) && defined(MMU) && \
    (defined(__WOLFBOOT) || defined(UNIT_TEST))
#define WOLFBOOT_DECRYPT_HDR
#endif

#ifdef WOLFBOOT_DECRYPT_HDR
#if defined(__WOLFBOOT) && defined(WOLFBOOT_LOAD_ADDRESS)
extern uint8_t _end[];  /* linker symbol: end of wolfBoot BSS */
#endif
static uint8_t dec_hdr[IMAGE_HEADER_SIZE] XALIGNED(4);

static int decrypt_header(uint8_t *src)
{
    int i;
    uint32_t magic;
    for (i = 0; i < IMAGE_HEADER_SIZE; i+=ENCRYPT_BLOCK_SIZE) {
        wolfBoot_crypto_set_iv(encrypt_iv_nonce, i / ENCRYPT_BLOCK_SIZE);
        crypto_decrypt(dec_hdr + i, src + i, ENCRYPT_BLOCK_SIZE);
    }
    magic = *((uint32_t*)(dec_hdr));
    if (magic != WOLFBOOT_MAGIC)
        return -1;
    /* Example for extracting the length - not used for now */
    /* len = *((uint32_t*)(dec_hdr + sizeof(uint32_t))); */
    return 0;
}

/* Scrub the decrypted manifest once the fields of interest have been
 * extracted, so no plaintext header survives in .bss through the boot
 * handoff (same treatment as disk_decrypted_header_clear in
 * update_disk.c). */
static void dec_hdr_clear(void)
{
    ForceZero(dec_hdr, IMAGE_HEADER_SIZE);
}

#endif
/**
 * @brief Get blob version.
 *
 * This function retrieves the version number from the blob.
 * It checks the magic number in the blob to ensure it is valid before reading
 * the version field.
 *
 * @param blob Pointer to the buffer containing the blob.
 *
 * @return The version number of the blob, or 0 if the blob is invalid.
 *
 */
uint32_t wolfBoot_get_blob_version(uint8_t *blob)
{
    uint32_t *volatile version_field = NULL;
    uint8_t *img_bin = blob;
    uint32_t version = 0;
    if (blob == NULL)
        return 0;
#ifdef WOLFBOOT_DECRYPT_HDR
    if (wolfBoot_initialize_encryption() < 0)
        return 0;
    decrypt_header(blob);
    img_bin = dec_hdr;
#endif
    if (WOLFBOOT_HDR_GET_U32(img_bin) != WOLFBOOT_MAGIC)
        return 0;
    if (wolfBoot_find_header(img_bin + IMAGE_HEADER_OFFSET, HDR_VERSION,
            (void *)&version_field) == WOLFBOOT_HDR_U32_SZ && version_field)
        version = im2n(WOLFBOOT_HDR_GET_U32(version_field));
#ifdef WOLFBOOT_DECRYPT_HDR
    dec_hdr_clear();
#endif
    return version;
}

/**
 * @brief Get blob type.
 *
 * This function retrieves the type of the blob.
 * It checks the magic number in the blob to ensure it is valid before reading
 * the type field.
 *
 * @param blob Pointer to the buffer containing the blob.
 *
 * @return The type of the blob, or 0 if the blob is invalid.
 */
uint16_t wolfBoot_get_blob_type(uint8_t *blob)
{
    uint16_t *volatile type_field = NULL;
    uint8_t *img_bin = blob;
    uint16_t type = 0;
#ifdef WOLFBOOT_DECRYPT_HDR
    if (wolfBoot_initialize_encryption() < 0)
        return 0;
    decrypt_header(blob);
    img_bin = dec_hdr;
#endif
    if (WOLFBOOT_HDR_GET_U32(img_bin) != WOLFBOOT_MAGIC)
        return 0;
    if (wolfBoot_find_header(img_bin + IMAGE_HEADER_OFFSET, HDR_IMG_TYPE,
            (void *)&type_field) == WOLFBOOT_HDR_U16_SZ && type_field)
        type = im2ns(WOLFBOOT_HDR_GET_U16(type_field));
#ifdef WOLFBOOT_DECRYPT_HDR
    dec_hdr_clear();
#endif
    return type;
}

/**
 * @brief Get blob difference base version.
 *
 * This function retrieves the difference base version from the blob.
 * It checks the magic number in the blob to ensure it is valid before reading
 * the difference base field.
 *
 * @param blob Pointer to the buffer containing the blob.
 *
 * @return The difference base version of the blob, or 0 if not found
 * or the blob is invalid.
 *
 */

uint32_t wolfBoot_get_blob_diffbase_version(uint8_t *blob)
{
    uint32_t *volatile delta_base = NULL;
    uint32_t *magic = NULL;
    uint8_t *img_bin = blob;
    uint32_t delta_base_ver = 0;
#ifdef WOLFBOOT_DECRYPT_HDR
    if (wolfBoot_initialize_encryption() < 0)
        return 0;
    decrypt_header(blob);
    img_bin = dec_hdr;
#endif
    magic = (uint32_t *)img_bin;
    if (*magic != WOLFBOOT_MAGIC)
        return 0;
    if (wolfBoot_find_header(img_bin + IMAGE_HEADER_OFFSET, HDR_IMG_DELTA_BASE,
            (void *)&delta_base) == sizeof(uint32_t) && delta_base)
        delta_base_ver = im2n(*delta_base);
#ifdef WOLFBOOT_DECRYPT_HDR
    dec_hdr_clear();
#endif
    return delta_base_ver;
}


#ifdef WOLFBOOT_FIXED_PARTITIONS
/**
 * @brief Get image pointer from a partition.
 *
 * This function retrieves the pointer to the image in the specified partition.
 * It handles both regular and extended partitions by reading from memory or
 * external flash if needed.
 *
 * @param part The partition to get the image pointer for.
 *
 * @return Pointer to the start of the image slot (or to the cached header
 * copy for external partitions). The partition contents are not checked;
 * an unrecognised partition yields address 0x0.
 *
 */
#ifdef NVM_FLASH_ECC
/* Used in place of an erased header. It never matches the image magic. */
static const uint32_t erased_hdr_word = FLASH_WORD_ERASED;
#endif

static uint8_t* wolfBoot_get_image_from_part(uint8_t part)
{
    uint8_t *image = (uint8_t *)0x00000000; /* default to 0x0 base */

    if (part == PART_BOOT) {
        image = (uint8_t *)WOLFBOOT_PARTITION_BOOT_ADDRESS;
    }
    else if (part == PART_UPDATE) {
        image = (uint8_t *)WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    }
#ifdef NVM_FLASH_ECC
    if (((part == PART_BOOT) || (part == PART_UPDATE)) &&
            (part_is_erased(part, (uintptr_t)image, sizeof(uint32_t)) == 1))
        return (uint8_t *)&erased_hdr_word;
#endif
#ifdef EXT_FLASH
    if (PARTN_IS_EXT(part)) {
        ext_flash_check_read((uintptr_t)image, hdr_cpy, IMAGE_HEADER_SIZE);
        hdr_cpy_done = 1;
        image = hdr_cpy;
    }
#endif

    return image;
}

#ifdef WOLFBOOT_SELF_HEADER
uint8_t* wolfBoot_get_self_header(void)
{
#if defined(EXT_FLASH) && defined(WOLFBOOT_SELF_HEADER_EXT)
    static uint8_t hdr_buf[IMAGE_HEADER_SIZE] XALIGNED(4);
    uint32_t       magic;

#ifdef NVM_FLASH_ECC
    if (ext_flash_is_erased((uintptr_t)WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS,
            sizeof(uint32_t)) == 1)
        return NULL;
#endif
    ext_flash_read((uintptr_t)WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS, hdr_buf,
                   IMAGE_HEADER_SIZE);
    magic = WOLFBOOT_HDR_GET_U32(hdr_buf);
    if (magic != WOLFBOOT_MAGIC) {
        return NULL;
    }

    return hdr_buf;
#else
    uint8_t* hdr   = (uint8_t*)WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS;
    uint32_t magic;

#ifdef NVM_FLASH_ECC
    if (hal_flash_is_erased((uintptr_t)hdr, sizeof(uint32_t)) == 1)
        return NULL;
#endif
    magic = WOLFBOOT_HDR_GET_U32(hdr);

    if (magic != WOLFBOOT_MAGIC) {
        return NULL;
    }

    return hdr;
#endif
}

uint32_t wolfBoot_get_self_version(void)
{
    uint8_t* hdr = wolfBoot_get_self_header();
    if (hdr == NULL) {
        return 0;
    }

    return wolfBoot_get_blob_version(hdr);
}

#endif

/**
 * @brief Get image version for a partition.
 *
 * This function retrieves the version number of the image in the specified
 * partition. It uses the 'wolfBoot_get_blob_version' function to extract the
 * version from the image blob.
 *
 * @param part The partition to get the image version for.
 *
 * @return The version number of the image in the partition,
 * or 0 if the partition is invalid or empty.
 *
 */

uint32_t wolfBoot_get_image_version(uint8_t part)
{
    /* Don't check image against NULL to allow using address 0x00000000 */
    return wolfBoot_get_blob_version(wolfBoot_get_image_from_part(part));
}

/**
 * @brief Get difference base version for a partition.
 *
 * This function retrieves the difference base version from the image in the
 * specified partition. It uses the 'wolfBoot_get_blob_diffbase_version'
 * function to extract the difference base version from the image blob.
 *
 * @param part The partition to get the difference base version for.
 *
 * @return The difference base version of the image in the partition, or
 * 0 if not found or the partition is invalid or empty.
 *
 */

uint32_t wolfBoot_get_diffbase_version(uint8_t part)
{
    /* Don't check image against NULL to allow using address 0x00000000 */
    return wolfBoot_get_blob_diffbase_version(
                wolfBoot_get_image_from_part(part));
}
/**
 * @brief Get image type for a partition.
 *
 * This function retrieves the image type from the image in the specified
 * partition. It uses the 'wolfBoot_get_blob_type' function to extract the image
 * type from the image blob.
 *
 * @param part The partition to get the image type for.
 *
 * @return uint16_t The image type of the image in the partition, or
 * 0 if the partition is invalid or empty.
 *
 */
uint16_t wolfBoot_get_image_type(uint8_t part)
{
    uint8_t *image = wolfBoot_get_image_from_part(part);
    if (image) {
        return wolfBoot_get_blob_type(image);
    }
    return 0;
}
#endif /* WOLFBOOT_FIXED_PARTITIONS */

#if defined(WOLFBOOT_DUALBOOT)

#if defined(WOLFBOOT_FIXED_PARTITIONS)
/**
 * @brief Find the dual-boot candidate partition.
 *
 * This function determines the dual-boot candidate partition based on the
 * current firmware versions and states. If both primary and update images
 * are present, it chooses the one with a higher version.
 * If no primary image is present, it selects the update partition.
 * It also handles the case where the current partition is in "IMG_STATE_TESTING"
 * and switches to the other partition if available.
 *
 * @return The partition number (PART_BOOT or PART_UPDATE) to be used as
 * the dual-boot candidate.
 * Returns -1 if no valid candidate is found.
 *
 */
#ifdef WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED
/* Unconfirmed slot passed over by wolfBoot_dualboot_candidate(), or -1. */
static int dualboot_rejected = -1;

/* Erase the passed-over slot. The loader calls this once the image it boots
 * instead has been verified, so a bad fallback never costs the only other
 * image. */
void wolfBoot_dualboot_erase_rejected(int active)
{
    if ((dualboot_rejected >= 0) && (dualboot_rejected != active))
        wolfBoot_erase_partition((uint8_t)dualboot_rejected);
    dualboot_rejected = -1;
}
#endif

int wolfBoot_dualboot_candidate(void)
{
    int candidate = PART_BOOT;
    int fallback_possible = 0;
    uint32_t boot_v, update_v;
    uint8_t p_state;
#ifdef WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED
    dualboot_rejected = -1;
#endif
    /* Find the candidate */
    boot_v = wolfBoot_current_firmware_version();
    update_v = wolfBoot_update_firmware_version();

    wolfBoot_printf("Versions: Boot %d, Update %d\n", boot_v, update_v);

    /* -1 means  no images available */
    if ((boot_v == 0) && (update_v == 0))
        return -1;

    if (boot_v == 0) /* No primary image */
        candidate = PART_UPDATE;
    else if ((boot_v > 0) && (update_v > 0)) {
        fallback_possible = 1;
        if (update_v > boot_v)
            candidate = PART_UPDATE;
    }
    /* Check current status for failure (still in TESTING), and fall-back
     * if an alternative is available
     */
    if (fallback_possible &&
            (wolfBoot_get_partition_state(candidate, &p_state) == 0) &&
            (p_state == IMG_STATE_TESTING))
    {
#if !defined(ALLOW_DOWNGRADE) && \
    !defined(WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED)
        uint32_t candidate_v = (candidate == PART_BOOT) ? boot_v : update_v;
        uint32_t fallback_v = (candidate == PART_BOOT) ? update_v : boot_v;

        if (fallback_v < candidate_v) {
            wolfBoot_printf("Rollback to lower version not allowed\n");
            return candidate;
        }
#endif
#ifdef WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED
        dualboot_rejected = candidate;
#else
        wolfBoot_erase_partition(candidate);
#endif
        candidate ^= 1; /* switch to other partition if available */
    }
    return candidate;
}
#else

static int wolfBoot_current_firmware_version(void)
{
    return wolfBoot_get_blob_version(hal_get_primary_address());
}
static int wolfBoot_update_firmware_version(void)
{
    return wolfBoot_get_blob_version(hal_get_update_address());
}

int wolfBoot_dualboot_candidate_addr(void** addr)
{
    uint32_t boot_v, update_v;
    int retval = 0;

    /* Find the candidate */
    boot_v = wolfBoot_current_firmware_version();
    update_v = wolfBoot_update_firmware_version();
    /* -1 means  no images available */
    if ((boot_v == 0) && (update_v == 0))
        return -1;

    *addr = hal_get_primary_address();

    if (boot_v == 0) { /* No primary image */
        retval = 1;
        *addr = hal_get_update_address();
    }
    else if ((boot_v > 0) && (update_v > 0)) {
        if (update_v > boot_v) {
            retval = 1;
            *addr = hal_get_update_address();
        }
    }

    return retval;
}
#endif /* WOLFBOOT_FIXED_PARTITIONS */
/**
 * @brief Check if fallback is possible.
 *
 * This function checks if fallback is possible, i.e., both primary and
 * update images are present.
 *
 * @return 1 if fallback is possible, 0 otherwise.
 *
 */
int wolfBoot_fallback_is_possible(void)
{
    uint32_t boot_v, update_v;
    boot_v = wolfBoot_current_firmware_version();
    update_v = wolfBoot_update_firmware_version();
    if ((boot_v == 0) || (update_v == 0))
        return 0;
    return 1;
}
#endif /* WOLFBOOT_DUALBOOT */

#ifdef EXT_ENCRYPTED
#include "encrypt.h"
#include "string.h"

#if defined(WOLFBOOT_RENESAS_TSIP)
    #include "wolfssl/wolfcrypt/port/Renesas/renesas-tsip-crypt.h"

    /* Provides wrap_enc_key_t structure generated using
     * Renesas Security Key Management Tool. See docs/Renesas.md */
    #include "enckey_data.h"
#endif

#if !defined(EXT_FLASH) && !defined(MMU) && !defined(CUSTOM_ENCRYPT_KEY)
    #error option EXT_ENCRYPTED requires EXT_FLASH, MMU, or CUSTOM_ENCRYPT_KEY
#endif

#ifndef WOLFBOOT_ENCRYPT_CACHE
    #ifdef NVM_FLASH_WRITEONCE
        #define ENCRYPT_CACHE NVM_CACHE
    #else
        #ifdef WOLFBOOT_SMALL_STACK
        static uint8_t ENCRYPT_CACHE[NVM_CACHE_SIZE] XALIGNED(32);
        #endif
    #endif
#else
    #define ENCRYPT_CACHE ((uint8_t *)(uintptr_t)(WOLFBOOT_ENCRYPT_CACHE))
#endif

#if defined(WOLFBOOT_FIXED_PARTITIONS) && \
    defined(WOLFBOOT_PARTITION_FLAGS_HOME) && !defined(NVM_FLASH_WRITEONCE) && \
    !defined(CUSTOM_PARTITION_TRAILER)
/* Clear the UPDATE record and, for FLAGS_HOME, its progress nibbles.
 * Preserve the BOOT record and any key and nonce stored in this sector.
 * The record can cross an erase boundary. Flash is unlocked by the caller. */
static int RAMFUNCTION clear_home_update_flags(uintptr_t sector)
{
    const uintptr_t unit = WOLFBOOT_FLASH_ERASE_UNIT;
    uintptr_t end = PART_UPDATE_ENDFLAGS;
    size_t len = sizeof(uint32_t) + 1;
    uintptr_t start, page;
    int ret;
#if !defined(WOLFBOOT_SMALL_STACK) && !defined(WOLFBOOT_ENCRYPT_CACHE) && \
    !defined(CUSTOM_ENCRYPT_KEY)
    uint8_t ENCRYPT_CACHE[NVM_CACHE_SIZE] XALIGNED_STACK(32);
#endif

#ifndef WOLFBOOT_SPLIT_FLAGS
    len += (WOLFBOOT_PARTITION_SIZE / WOLFBOOT_SECTOR_SIZE + 1) / 2;
#endif
    if (len > end - sector)
        return -1;
    start = end - len;
    /* set_encrypt_key already writes the magic. With fresh flags we can
     * program the state directly, without erasing the key's page. */
    if (*get_partition_magic(PART_UPDATE) == WOLFBOOT_MAGIC_TRAIL)
        end -= sizeof(uint32_t);
    ret = hal_flash_is_erased(start, (int)(end - start));
    if (ret < 0)
        return ret;
    if (ret == 1)
        return 0;

#if defined(CUSTOM_ENCRYPT_KEY) && !defined(WOLFBOOT_SMALL_STACK) && \
    !defined(WOLFBOOT_ENCRYPT_CACHE)
    /* The trailer sector contains no image data and the provider holds the
     * key. Save only the part of the last erase unit after the flags. This
     * can include a valid UPDATE magic, BOOT and the reserved trailer bytes. */
    {
        uint8_t tail[sizeof(uint32_t) + HOME_BOOT_RECORD_SIZE +
            ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE + TRAILER_SKIP];
        size_t keep = (unit - end % unit) % unit;

        if (keep > sizeof(tail))
            return -1;
        page = start - start % unit;
        if (keep != 0)
            XMEMCPY(tail, (const void *)end, keep);
        ret = hal_flash_erase(page, (int)(end - page + keep));
        if (ret == 0 && keep != 0)
            ret = hal_flash_write(end, tail, (int)keep);
    }
#else
    for (page = start - start % unit; page < end; page += unit) {
        size_t first = start > page ? start - page : 0;
        size_t limit = end - page < unit ? end - page : unit;

        XMEMCPY(ENCRYPT_CACHE, (const void *)page, unit);
        XMEMSET(ENCRYPT_CACHE + first, FLASH_BYTE_ERASED, limit - first);
        ret = hal_flash_erase(page, unit);
        if (ret != 0)
            break;
        ret = hal_flash_write(page, ENCRYPT_CACHE, unit);
        if (ret != 0)
            break;
    }
#ifndef WOLFBOOT_ENCRYPT_CACHE
    ForceZero(ENCRYPT_CACHE, NVM_CACHE_SIZE);
#endif
#endif
    return ret;
}
#endif

#if defined(EXT_ENCRYPTED) && defined(MMU) && !defined(CUSTOM_ENCRYPT_KEY)
static uint8_t ENCRYPT_KEY[ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE];
#endif

#if defined(EXT_ENCRYPTED) && (defined(__WOLFBOOT) || defined(UNIT_TEST) || defined(MMU))
int RAMFUNCTION wolfBoot_enable_fallback_iv(int enable)
{
    int prev = 0;
    if (encrypt_iv_offset != 0)
        prev = 1;

    if (enable)
        encrypt_iv_offset = FALLBACK_IV_OFFSET;
    else
        encrypt_iv_offset = 0;

    return prev;
}

int RAMFUNCTION wolfBoot_force_fallback_iv(int enable)
{
    int prev = fallback_iv_forced;
    fallback_iv_forced = enable ? 1 : 0;
    return prev;
}

void RAMFUNCTION wolfBoot_crypto_set_iv(const uint8_t *nonce, uint32_t iv_counter)
{
#if defined(ENCRYPT_WITH_CHACHA)
    crypto_set_iv((uint8_t *)nonce, iv_counter + encrypt_iv_offset);
#elif defined(ENCRYPT_WITH_AES128) || defined(ENCRYPT_WITH_AES256) || \
        defined(ENCRYPT_WITH_SM4) || defined(ENCRYPT_PKCS11)
    uint8_t local_nonce[ENCRYPT_NONCE_SIZE];
    XMEMCPY(local_nonce, nonce, ENCRYPT_NONCE_SIZE);
    crypto_set_iv(local_nonce, iv_counter + encrypt_iv_offset);
    ForceZero(local_nonce, sizeof(local_nonce));
#else
    (void)nonce;
    (void)iv_counter;
#endif

    /* Fallback IV offset is single-use; clear it once applied. */
    encrypt_iv_offset = 0;
}
#endif /* EXT_ENCRYPTED && (__WOLFBOOT || UNIT_TEST || MMU) */

#ifndef CUSTOM_ENCRYPT_KEY
/* Under CUSTOM_ENCRYPT_KEY the platform supplies the key, so the
 * partition-resident storage below (needs WOLFBOOT_PARTITION_*) is dropped. */
#if !defined(NVM_FLASH_WRITEONCE) && !defined(MMU) && \
    !defined(WOLFBOOT_RENESAS_TSIP)
static void RAMFUNCTION hal_set_key_cache_copy(uint8_t *cache,
        uintptr_t page_addr, uintptr_t field_addr, const uint8_t *data,
        size_t length)
{
    uintptr_t page_end = page_addr + WOLFBOOT_FLASH_ERASE_UNIT;
    uintptr_t field_end = field_addr + length;
    uintptr_t copy_start = field_addr > page_addr ? field_addr : page_addr;
    uintptr_t copy_end = field_end < page_end ? field_end : page_end;

    if (copy_start < copy_end) {
        XMEMCPY(cache + (copy_start - page_addr),
            data + (copy_start - field_addr), copy_end - copy_start);
    }
}
#endif

static int RAMFUNCTION hal_set_key(const uint8_t *k, const uint8_t *nonce)
{
#ifdef WOLFBOOT_RENESAS_TSIP
    /* must be flashed to RENESAS_TSIP_INSTALLEDENCKEY_ADDR */
    (void)k;
    (void)nonce;
    return 0;
#elif defined(MMU)
    XMEMCPY(ENCRYPT_KEY, k, ENCRYPT_KEY_SIZE);
    XMEMCPY(ENCRYPT_KEY + ENCRYPT_KEY_SIZE, nonce, ENCRYPT_NONCE_SIZE);
    return 0;
#else
    uintptr_t addr, addr_align;
    int ret = 0;
#ifdef NVM_FLASH_WRITEONCE
    uintptr_t addr_off;
    uintptr_t trailer_relative_off = 4;
    uintptr_t src_sector, dst_sector;
    nvm_sector_patch_t patches[4];
    size_t patch_count = 0;
    int sel_sec = 0;
#endif
#if !defined(WOLFBOOT_SMALL_STACK) && !defined(NVM_FLASH_WRITEONCE) && \
    !defined(WOLFBOOT_ENCRYPT_CACHE)
    uint8_t ENCRYPT_CACHE[NVM_CACHE_SIZE] XALIGNED_STACK(32);
#endif

#ifdef NVM_FLASH_WRITEONCE
    addr = ENCRYPT_TMP_SECRET_OFFSET + WOLFBOOT_PARTITION_BOOT_ADDRESS;
    addr_off = addr % WOLFBOOT_SECTOR_SIZE;
    addr_align = addr - addr_off;
    /* we read from the populated sector, now write to the erased sector */
    sel_sec = nvm_select_fresh_sector(PART_BOOT);
    src_sector = addr_align - (sel_sec * WOLFBOOT_SECTOR_SIZE);
    dst_sector = addr_align - (!sel_sec * WOLFBOOT_SECTOR_SIZE);
    hal_flash_unlock();
    patches[patch_count].offset = addr_off;
    patches[patch_count].data = k;
    patches[patch_count++].length = ENCRYPT_KEY_SIZE;
    patches[patch_count].offset = addr_off + ENCRYPT_KEY_SIZE;
    patches[patch_count].data = nonce;
    patches[patch_count++].length = ENCRYPT_NONCE_SIZE;

    /* Add a valid trailer */
    patches[patch_count].offset = addr_off - trailer_relative_off;
    patches[patch_count].data = (const uint8_t *)&wolfboot_magic_trail;
    patches[patch_count++].length = sizeof(wolfboot_magic_trail);
#ifdef WOLFBOOT_PARTITION_FLAGS_HOME
    trailer_relative_off += (PART_BOOT_ENDFLAGS - PART_UPDATE_ENDFLAGS);
    patches[patch_count].offset = addr_off - trailer_relative_off;
    patches[patch_count].data = (const uint8_t *)&wolfboot_magic_trail;
    patches[patch_count++].length = sizeof(wolfboot_magic_trail);
#endif

    /* Writing cache back to sector "!sel_sec" */
    ret = nvm_sector_copy_with_patches(src_sector, dst_sector, patches,
        patch_count, 0);
    if (ret != 0)
        goto exit_lock;
    /* Erasing original sector "sel_sec",
     * same one returned from by nvm_select.
     */
    ret = hal_flash_erase(src_sector, WOLFBOOT_SECTOR_SIZE);
#else
    uintptr_t boot_base = WOLFBOOT_PARTITION_BOOT_ADDRESS;
    uintptr_t boot_end, unit, first_addr, end_addr, first_unit, last_unit;
#ifdef WOLFBOOT_PARTITION_FLAGS_HOME
    uintptr_t flag_magic_off, flag_magic_addr;
#endif

    if (boot_base > UINTPTR_MAX - WOLFBOOT_PARTITION_SIZE)
        return -1;
    boot_end = boot_base + WOLFBOOT_PARTITION_SIZE;
    unit = WOLFBOOT_FLASH_ERASE_UNIT;
    if ((boot_base % unit) != 0 ||
            (WOLFBOOT_PARTITION_SIZE % unit) != 0 ||
            (uintptr_t)ENCRYPT_TMP_SECRET_OFFSET > boot_end - boot_base)
        return -1;
    addr = boot_base + ENCRYPT_TMP_SECRET_OFFSET;
    if (addr < boot_base + sizeof(uint32_t) ||
            (size_t)ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE > boot_end - addr)
        return -1;
    first_addr = addr - sizeof(uint32_t);
    end_addr = addr + ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE;

#ifdef WOLFBOOT_PARTITION_FLAGS_HOME
    if ((uintptr_t)PART_BOOT_ENDFLAGS < (uintptr_t)PART_UPDATE_ENDFLAGS)
        return -1;
    flag_magic_off = (uintptr_t)PART_BOOT_ENDFLAGS -
        (uintptr_t)PART_UPDATE_ENDFLAGS;
    if (flag_magic_off > addr - boot_base - sizeof(uint32_t))
        return -1;
    flag_magic_addr = addr - sizeof(uint32_t) - flag_magic_off;
    first_addr = flag_magic_addr;
#endif
    first_unit = first_addr - (first_addr % unit);
    last_unit = (end_addr - 1) - ((end_addr - 1) % unit);

    hal_flash_unlock();
    for (addr_align = first_unit; addr_align <= last_unit;
            addr_align += unit) {
        if (addr_align < boot_base || addr_align >= boot_end ||
                unit > boot_end - addr_align) {
            ret = -1;
            goto exit_lock;
        }
        XMEMCPY(ENCRYPT_CACHE,
            (void *)(unsigned long)addr_align, unit);
        ret = hal_flash_erase(addr_align, unit);
        if (ret != 0)
            goto exit_lock;

#ifdef WOLFBOOT_PARTITION_FLAGS_HOME
        hal_set_key_cache_copy((uint8_t *)(uintptr_t)ENCRYPT_CACHE,
            addr_align, flag_magic_addr,
            (const uint8_t *)&wolfboot_magic_trail,
            sizeof(wolfboot_magic_trail));
#endif
        hal_set_key_cache_copy((uint8_t *)(uintptr_t)ENCRYPT_CACHE,
            addr_align, addr - sizeof(uint32_t),
            (const uint8_t *)&wolfboot_magic_trail,
            sizeof(wolfboot_magic_trail));
        hal_set_key_cache_copy((uint8_t *)(uintptr_t)ENCRYPT_CACHE,
            addr_align, addr, k, ENCRYPT_KEY_SIZE);
        hal_set_key_cache_copy((uint8_t *)(uintptr_t)ENCRYPT_CACHE,
            addr_align, addr + ENCRYPT_KEY_SIZE, nonce,
            ENCRYPT_NONCE_SIZE);

        ret = hal_flash_write(addr_align, ENCRYPT_CACHE, unit);
        if (ret != 0)
            goto exit_lock;
    }
#endif
exit_lock:
    /* Scrub the staged key/nonce on every build where wolfBoot owns the
     * buffer. The static cases (NVM_FLASH_WRITEONCE aliases it to
     * NVM_CACHE, WOLFBOOT_SMALL_STACK has its own array) are exactly
     * where the plaintext would otherwise stay resident. */
#ifdef NVM_FLASH_WRITEONCE
    nvm_cache_scrub();
#elif !defined(WOLFBOOT_ENCRYPT_CACHE)
    ForceZero(ENCRYPT_CACHE, NVM_CACHE_SIZE);
#endif
    hal_flash_lock();
    return ret;
#endif
}
/**
 * @brief Set the encryption key.
 *
 * This function sets the encryption key and nonce used for encrypting the
 * firmware image. It stores the key and nonce in the designated memory location.
 *
 * @param key Pointer to the encryption key.
 * @param nonce Pointer to the encryption nonce.
 *
 * @return 0 on success, or the underlying flash error code on failure.
 *
 */
int RAMFUNCTION wolfBoot_set_encrypt_key(const uint8_t *key,
    const uint8_t *nonce)
{
    return hal_set_key(key, nonce);
}

#ifndef UNIT_TEST
/**
 * @brief Get the encryption key.
 *
 * This function gets the encryption key and nonce used for encrypting the
 * firmware image.
 *
 * @param k Pointer to the encryption key.
 * @param nonce Pointer to the encryption nonce.
 *
 * @return 0 if successful.
 *
 */
int RAMFUNCTION wolfBoot_get_encrypt_key(uint8_t *k, uint8_t *nonce)
{
#ifdef WOLFBOOT_RENESAS_TSIP
    wrap_enc_key_t* enc_key =(wrap_enc_key_t*)RENESAS_TSIP_INSTALLEDENCKEY_ADDR;
    XMEMCPY(k, enc_key->encrypted_user_key, ENCRYPT_KEY_SIZE);
    XMEMCPY(nonce, enc_key->initial_vector, ENCRYPT_NONCE_SIZE);
#elif defined(MMU)
    XMEMCPY(k, ENCRYPT_KEY, ENCRYPT_KEY_SIZE);
    XMEMCPY(nonce, ENCRYPT_KEY + ENCRYPT_KEY_SIZE, ENCRYPT_NONCE_SIZE);
#else
    uint8_t *mem = (uint8_t *)(ENCRYPT_TMP_SECRET_OFFSET +
        WOLFBOOT_PARTITION_BOOT_ADDRESS);
    #ifdef NVM_FLASH_WRITEONCE
    int sel_sec = 0;
    sel_sec = nvm_select_fresh_sector(PART_BOOT);
    mem -= (sel_sec * WOLFBOOT_SECTOR_SIZE);
    #endif
    XMEMCPY(k, mem, ENCRYPT_KEY_SIZE);
    XMEMCPY(nonce, mem + ENCRYPT_KEY_SIZE, ENCRYPT_NONCE_SIZE);
#endif
    return 0;
}
#endif /* UNIT_TEST */

/**
 * @brief Erase the encryption key.
 *
 * This function erases the encryption key and nonce. On flash-backed
 * targets the storage is reset to the flash-erased byte pattern
 * (FLASH_BYTE_ERASED, 0xFF with the default flag polarity); on MMU
 * targets the in-RAM copy is zeroized with ForceZero() (all-zero
 * bytes); on TSIP targets the key lives in the crypto hardware and
 * there is nothing to erase. Either way the plaintext key/nonce are
 * no longer recoverable from this location.
 *
 * @return 0 on success, or the underlying flash error code on failure.
 *
 */
int RAMFUNCTION wolfBoot_erase_encrypt_key(void)
{
#ifdef WOLFBOOT_RENESAS_TSIP
    /* nothing to erase */
#elif defined(MMU)
    ForceZero(ENCRYPT_KEY, ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE);
#else
    int ret = 0;
    uint8_t ff[ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE];
    uint8_t *mem = (uint8_t *)ENCRYPT_TMP_SECRET_OFFSET +
        WOLFBOOT_PARTITION_BOOT_ADDRESS;
#ifdef NVM_FLASH_WRITEONCE
    int sel_sec = nvm_select_fresh_sector(PART_BOOT);
    mem -= (sel_sec * WOLFBOOT_SECTOR_SIZE);
#endif
    XMEMSET(ff, FLASH_BYTE_ERASED, ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE);
    if (hal_flash_is_erased((uintptr_t)mem,
            ENCRYPT_KEY_SIZE + ENCRYPT_NONCE_SIZE) != 1)
        ret = hal_set_key(ff, ff + ENCRYPT_KEY_SIZE);
    return ret;
#endif
    return 0;
}
#endif /* !CUSTOM_ENCRYPT_KEY */

#if defined(__WOLFBOOT) || defined(UNIT_TEST)


/* Build the 16-byte CTR counter block: the stored nonce with the 32-bit
 * block counter added to its final four bytes (big-endian, branch-free
 * carry). Shared by the AES and SM4 backends, which both use a 128-bit CTR
 * counter. */
static void encrypt_build_ctr_iv(const uint8_t *nonce, uint32_t iv_ctr,
        uint32_t *iv)
{
    uint32_t carry, old, prev;
    int i;
    XMEMCPY(iv, nonce, ENCRYPT_NONCE_SIZE);
#ifndef BIG_ENDIAN_ORDER
    for (i = 0; i < 4; i++) {
        iv[i] = wb_reverse_word32(iv[i]);
    }
#endif
    /* Add the block counter with an unconditional, branch-free carry:
     * a conditional carry loop's trip count would depend on the nonce
     * content and leak it through timing. */
    old = iv[3];
    iv[3] = old + iv_ctr;
    carry = (uint32_t)(iv[3] < old);
    for (i = 2; i >= 0; i--) {
        prev = iv[i];
        iv[i] = prev + carry;
        carry = (uint32_t)(iv[i] < prev);
    }
#ifndef BIG_ENDIAN_ORDER
    for (i = 0; i < 4; i++) {
        iv[i] = wb_reverse_word32(iv[i]);
    }
#endif
}

#ifdef ENCRYPT_WITH_CHACHA

ChaCha chacha;

int RAMFUNCTION chacha_init(void)
{
    int ret = 0;
#ifdef CUSTOM_ENCRYPT_KEY
    uint8_t stored_nonce[ENCRYPT_NONCE_SIZE];
    uint8_t key[ENCRYPT_KEY_SIZE];
#else
    const uint8_t* stored_nonce;
    uint8_t *key;
#endif
#ifdef CUSTOM_ENCRYPT_KEY
    ret = wolfBoot_get_encrypt_key(key, stored_nonce);
    if (ret != 0)
        goto exit;
#else
    #if defined(MMU) || defined(UNIT_TEST)
        key = ENCRYPT_KEY;
    #else
        key = (uint8_t *)(WOLFBOOT_PARTITION_BOOT_ADDRESS +
            ENCRYPT_TMP_SECRET_OFFSET);
    #endif
    #ifdef NVM_FLASH_WRITEONCE
        key -= WOLFBOOT_SECTOR_SIZE * nvm_select_fresh_sector(PART_BOOT);
    #endif
    stored_nonce = key + ENCRYPT_KEY_SIZE;
#endif

    XMEMSET(&chacha, 0, sizeof(chacha));

    if (!encrypt_key_is_valid(key, ENCRYPT_KEY_SIZE)) {
        ret = -1;
        goto exit;
    }

    XMEMCPY(encrypt_iv_nonce, stored_nonce, ENCRYPT_NONCE_SIZE);

    wc_Chacha_SetKey(&chacha, key, ENCRYPT_KEY_SIZE);
    encrypt_initialized = 1;
exit:
#ifdef CUSTOM_ENCRYPT_KEY
    ForceZero(key, sizeof(key));
    ForceZero(stored_nonce, sizeof(stored_nonce));
#endif
    return ret;
}

#elif defined(ENCRYPT_WITH_AES128) || defined(ENCRYPT_WITH_AES256)

Aes aes_dec, aes_enc;

/**
 * @brief Initialize AES encryption.
 *
 * This function initializes the AES encryption by setting the encryption key
 * and encryption nonce, checking for valid keys, and copying the encryption
 * nonce from the key buffer.
 *
 * @return 0 if successful, -1 on failure.
 */
int aes_init(void)
{
    int ret = 0;
#if defined(CUSTOM_ENCRYPT_KEY) && !defined(WOLFBOOT_RENESAS_TSIP)
    uint8_t stored_nonce[ENCRYPT_NONCE_SIZE];
    uint8_t key[ENCRYPT_KEY_SIZE];
#else
    uint8_t *stored_nonce;
    uint8_t *key;
#endif
#ifdef WOLFBOOT_RENESAS_TSIP
    wrap_enc_key_t* enc_key;
    enc_key =(wrap_enc_key_t*)RENESAS_TSIP_INSTALLEDENCKEY_ADDR;
    key = enc_key->encrypted_user_key;
    stored_nonce = enc_key->initial_vector;
    wolfCrypt_Init(); /* required to setup the crypto callback defaults */
#elif defined(CUSTOM_ENCRYPT_KEY)
    ret = wolfBoot_get_encrypt_key(key, stored_nonce);
    if (ret != 0)
        goto exit;
#else
    #if defined(MMU) || defined(UNIT_TEST)
        key = ENCRYPT_KEY;
    #else
        key = (uint8_t*)(WOLFBOOT_PARTITION_BOOT_ADDRESS +
            ENCRYPT_TMP_SECRET_OFFSET);
    #endif
    #ifdef NVM_FLASH_WRITEONCE
        key -= WOLFBOOT_SECTOR_SIZE * nvm_select_fresh_sector(PART_BOOT);
    #endif
        stored_nonce = key + ENCRYPT_KEY_SIZE;
#endif /* non TSIP */

    XMEMSET(&aes_enc, 0, sizeof(aes_enc));
    XMEMSET(&aes_dec, 0, sizeof(aes_dec));
    if ((wc_AesInit(&aes_enc, NULL, WOLFBOOT_DEVID_CRYPT) != 0) ||
            (wc_AesInit(&aes_dec, NULL, WOLFBOOT_DEVID_CRYPT) != 0)) {
        ret = -1;
        goto exit;
    }

    if (!encrypt_key_is_valid(key, ENCRYPT_KEY_SIZE)) {
        ret = -1;
        goto exit;
    }

#ifdef WOLFBOOT_RENESAS_TSIP
    /* Unwrap key and get key index */
#if ENCRYPT_KEY_SIZE == 32
    ret = R_TSIP_GenerateAes256KeyIndex(enc_key->wufpk, enc_key->initial_vector,
        enc_key->encrypted_user_key, &aes_enc.ctx.tsip_keyIdx);
#else
    ret = R_TSIP_GenerateAes128KeyIndex(enc_key->wufpk, enc_key->initial_vector,
        enc_key->encrypted_user_key, &aes_enc.ctx.tsip_keyIdx);
#endif
    if (ret != TSIP_SUCCESS) {
        ret = -1;
        goto exit;
    }
    /* set encryption key size */
    aes_enc.ctx.keySize = ENCRYPT_KEY_SIZE;

    /* copy TSIP ctx to decryption key */
    XMEMCPY(&aes_dec.ctx, &aes_enc.ctx, sizeof(aes_enc.ctx));

    /* register AES crypto callback */
    wc_CryptoCb_RegisterDevice(WOLFBOOT_DEVID_CRYPT, wc_tsip_AesCipher, NULL);
#endif /* WOLFBOOT_RENESAS_TSIP */

    /* AES_ENCRYPTION is used for both directions in CTR
     * IV is set later with "wc_AesSetIV" */
    if ((wc_AesSetKeyDirect(&aes_enc, key, ENCRYPT_KEY_SIZE, NULL,
                AES_ENCRYPTION) != 0) ||
            (wc_AesSetKeyDirect(&aes_dec, key, ENCRYPT_KEY_SIZE, NULL,
                AES_ENCRYPTION) != 0)) {
        ret = -1;
        goto exit;
    }

    /* Set global IV nonce used in aes_set_iv */
    XMEMCPY(encrypt_iv_nonce, stored_nonce, ENCRYPT_NONCE_SIZE);
    encrypt_initialized = 1;

exit:
    if (ret != 0) {
        wc_AesFree(&aes_enc);
        wc_AesFree(&aes_dec);
        ForceZero(&aes_enc, sizeof(aes_enc));
        ForceZero(&aes_dec, sizeof(aes_dec));
        encrypt_initialized = 0;
    }
#if defined(CUSTOM_ENCRYPT_KEY) && !defined(WOLFBOOT_RENESAS_TSIP)
    ForceZero(key, sizeof(key));
    ForceZero(stored_nonce, sizeof(stored_nonce));
#endif
    return ret;
}

/**
 * @brief Set the AES initialization vector (IV) for CTR mode.
 *
 * This function sets the AES initialization vector (IV) for the Counter (CTR)
 * mode encryption. It takes a 16-byte nonce and a 32-bit IV counter value to
 * construct the 16-byte IV used for encryption.
 *
 * @param nonce Pointer to the 16-byte nonce (IV) buffer.
 * @param iv_ctr The IV counter value.
 *
 */
void aes_set_iv(uint8_t *nonce, uint32_t iv_ctr)
{
    uint32_t iv_buf[ENCRYPT_BLOCK_SIZE / sizeof(uint32_t)];
    encrypt_build_ctr_iv(nonce, iv_ctr, iv_buf);
    wc_AesSetIV(&aes_enc, (byte *)iv_buf);
    wc_AesSetIV(&aes_dec, (byte *)iv_buf);
    ForceZero(iv_buf, sizeof(iv_buf));
}

#elif defined(ENCRYPT_WITH_SM4)

wc_Sm4 sm4_dec, sm4_enc;

/**
 * @brief Initialize SM4 encryption.
 *
 * SM4 runs in CTR mode, mirroring the AES-CTR backend: a 128-bit key and a
 * 128-bit counter block. The key and nonce are sourced exactly as for AES.
 * (The RENESAS_TSIP hardware path is AES-only and does not apply here.)
 *
 * @return 0 if successful, -1 on failure.
 */
int sm4_init(void)
{
    int ret = 0;
#ifdef CUSTOM_ENCRYPT_KEY
    uint8_t stored_nonce[ENCRYPT_NONCE_SIZE];
    uint8_t key[ENCRYPT_KEY_SIZE];
#else
    uint8_t *stored_nonce;
    uint8_t *key;
#endif
#ifdef CUSTOM_ENCRYPT_KEY
    ret = wolfBoot_get_encrypt_key(key, stored_nonce);
    if (ret != 0)
        goto exit;
#else
    #if defined(MMU) || defined(UNIT_TEST)
        key = ENCRYPT_KEY;
    #else
        key = (uint8_t*)(WOLFBOOT_PARTITION_BOOT_ADDRESS +
            ENCRYPT_TMP_SECRET_OFFSET);
    #endif
    #ifdef NVM_FLASH_WRITEONCE
        key -= WOLFBOOT_SECTOR_SIZE * nvm_select_fresh_sector(PART_BOOT);
    #endif
        stored_nonce = key + ENCRYPT_KEY_SIZE;
#endif

    XMEMSET(&sm4_enc, 0, sizeof(sm4_enc));
    XMEMSET(&sm4_dec, 0, sizeof(sm4_dec));
    if ((wc_Sm4Init(&sm4_enc, NULL, WOLFBOOT_DEVID_CRYPT) != 0) ||
            (wc_Sm4Init(&sm4_dec, NULL, WOLFBOOT_DEVID_CRYPT) != 0)) {
        ret = -1;
        goto exit;
    }

    if (!encrypt_key_is_valid(key, ENCRYPT_KEY_SIZE)) {
        ret = -1;
        goto exit;
    }

    if ((wc_Sm4SetKey(&sm4_enc, key, ENCRYPT_KEY_SIZE) != 0) ||
            (wc_Sm4SetKey(&sm4_dec, key, ENCRYPT_KEY_SIZE) != 0)) {
        ret = -1;
        goto exit;
    }

    /* Set global IV nonce used in sm4_set_iv */
    XMEMCPY(encrypt_iv_nonce, stored_nonce, ENCRYPT_NONCE_SIZE);
    encrypt_initialized = 1;

exit:
    if (ret != 0) {
        wc_Sm4Free(&sm4_enc);
        wc_Sm4Free(&sm4_dec);
        ForceZero(&sm4_enc, sizeof(sm4_enc));
        ForceZero(&sm4_dec, sizeof(sm4_dec));
        encrypt_initialized = 0;
    }
#ifdef CUSTOM_ENCRYPT_KEY
    ForceZero(key, sizeof(key));
    ForceZero(stored_nonce, sizeof(stored_nonce));
#endif
    return ret;
}

/**
 * @brief Set the SM4 initialization vector (IV) for CTR mode.
 *
 * Mirrors aes_set_iv: builds the 128-bit CTR counter block from the nonce
 * and the 32-bit block counter, then loads it into both SM4 contexts.
 *
 * @param nonce Pointer to the 16-byte nonce (IV) buffer.
 * @param iv_ctr The IV counter value.
 *
 * @return 0 if successful, a wolfCrypt error code on failure.
 */
int sm4_set_iv(uint8_t *nonce, uint32_t iv_ctr)
{
    int ret;
    uint32_t iv_buf[ENCRYPT_BLOCK_SIZE / sizeof(uint32_t)];
    encrypt_build_ctr_iv(nonce, iv_ctr, iv_buf);
    ret = wc_Sm4SetIV(&sm4_enc, (byte *)iv_buf);
    if (ret == 0)
        ret = wc_Sm4SetIV(&sm4_dec, (byte *)iv_buf);
    ForceZero(iv_buf, sizeof(iv_buf));
    return ret;
}

#elif defined(ENCRYPT_PKCS11)

static CK_FUNCTION_LIST *pkcs11_function_list;
static CK_SESSION_HANDLE pkcs11_session;
static uint8_t pkcs11_pin[] = ENCRYPT_PKCS11_PIN;
static CK_OBJECT_HANDLE pkcs11_key_handle;
static int pkcs11_enc_initialized = 0, pkcs11_dec_initialized = 0;
#if ENCRYPT_PKCS11_MECHANISM == CKM_AES_CTR
static CK_AES_CTR_PARAMS pkcs11_params;
#endif

static void pkcs11_pin_wipe(void);

int pkcs11_crypto_init(void)
{
    CK_RV ret = 0;
    uint8_t *key_id;
    uint8_t *stored_nonce;
    CK_OBJECT_CLASS class = CKO_SECRET_KEY;
    CK_ATTRIBUTE search_attr[] = {
        { CKA_CLASS, &class, sizeof(class) },
        { CKA_ID, NULL, 0 },
    };
    CK_ULONG search_attr_count = sizeof(search_attr) / sizeof(*search_attr);
    CK_ULONG obj_count = 0;
    int pkcs11_initialized = 0, session_opened = 0, logged_in = 0;

    if (encrypt_initialized)
        return 0;

    ret = C_GetFunctionList(&pkcs11_function_list);

    if (ret == CKR_OK) {

#if defined(MMU) || defined(UNIT_TEST)
        key_id = ENCRYPT_KEY;
#else
        key_id = (uint8_t*)(WOLFBOOT_PARTITION_BOOT_ADDRESS +
            ENCRYPT_TMP_SECRET_OFFSET);
#endif

#ifdef NVM_FLASH_WRITEONCE
        key_id -= WOLFBOOT_SECTOR_SIZE * nvm_select_fresh_sector(PART_BOOT);
#endif
        stored_nonce = key_id + ENCRYPT_KEY_SIZE;

        search_attr[1].pValue = key_id;
        search_attr[1].ulValueLen = ENCRYPT_PKCS11_KEY_ID_SIZE;

        /* Ensure TRNG is initialized, in case we're being called early */
        hal_trng_init();

        ret = pkcs11_function_list->C_Initialize(NULL);
    }

    if (ret == CKR_OK) {
        pkcs11_initialized = 1;

        ret = pkcs11_function_list->C_OpenSession(1,
                CKF_SERIAL_SESSION | CKF_RW_SESSION, NULL, NULL,
                &pkcs11_session);
    }

    if (ret == CKR_OK) {
        session_opened = 1;

        ret = pkcs11_function_list->C_Login(pkcs11_session, CKU_USER,
                pkcs11_pin, sizeof(pkcs11_pin) - 1);
    }

    if (ret == CKR_OK) {
        logged_in = 1;

        /* Retrieve AES key by CKA_ID */
        ret = pkcs11_function_list->C_FindObjectsInit(pkcs11_session,
                search_attr, search_attr_count);
    }

    if (ret == CKR_OK) {
        ret = pkcs11_function_list->C_FindObjects(pkcs11_session,
                &pkcs11_key_handle, 1, &obj_count);
    }

    if (ret == CKR_OK && obj_count != 1) {
        ret = CKR_KEY_HANDLE_INVALID;
    }

    if (ret == CKR_OK) {
        ret = pkcs11_function_list->C_FindObjectsFinal(pkcs11_session);
    }

    if (ret == CKR_OK) {
        XMEMCPY(encrypt_iv_nonce, stored_nonce, ENCRYPT_PKCS11_NONCE_SIZE);
        encrypt_initialized = 1;
    }

    if (ret != CKR_OK) {
        if (logged_in) {
            pkcs11_function_list->C_Logout(pkcs11_session);
        }
        if (session_opened) {
            pkcs11_function_list->C_CloseSession(pkcs11_session);
        }
        if (pkcs11_initialized) {
            pkcs11_function_list->C_Finalize(NULL);
        }
        /* terminal failure: the credential must not survive in retained
         * memory (same reason as the deinit wipe) */
        pkcs11_pin_wipe();
    }

    return ret;
}

void pkcs11_crypto_set_iv(uint8_t *nonce, uint32_t iv_ctr)
{
    uint8_t buf[ENCRYPT_BLOCK_SIZE];
    CK_ULONG buf_len = sizeof(buf);

    /* Finalize the previous operation, then always fall through to rebuild
     * the CTR counter block below.  Returning early on a failed final would
     * leave the prior counter in pkcs11_params.cb and reuse its keystream
     * for data at a different flash offset. */
    if (pkcs11_enc_initialized) {
        (void)pkcs11_function_list->C_EncryptFinal(pkcs11_session, buf,
                &buf_len);
        pkcs11_enc_initialized = 0;
    }
    else if (pkcs11_dec_initialized) {
        (void)pkcs11_function_list->C_DecryptFinal(pkcs11_session, buf,
                &buf_len);
        pkcs11_dec_initialized = 0;
    }

#if ENCRYPT_PKCS11_MECHANISM == CKM_AES_CTR
    {
        uint32_t *cb_words = (uint32_t *)pkcs11_params.cb;
        uint32_t carry, old, prev;
        int i;
        XMEMCPY(cb_words, nonce, ENCRYPT_NONCE_SIZE);
#ifndef BIG_ENDIAN_ORDER
        for (i = 0; i < 4; i++) {
            cb_words[i] = wb_reverse_word32(cb_words[i]);
        }
#endif
        /* Unconditional, branch-free carry (see aes_set_iv) */
        old = cb_words[3];
        cb_words[3] = old + iv_ctr;
        carry = (uint32_t)(cb_words[3] < old);
        for (i = 2; i >= 0; i--) {
            prev = cb_words[i];
            cb_words[i] = prev + carry;
            carry = (uint32_t)(cb_words[i] < prev);
        }
#ifndef BIG_ENDIAN_ORDER
        for (i = 0; i < 4; i++) {
            cb_words[i] = wb_reverse_word32(cb_words[i]);
        }
#endif

        pkcs11_params.ulCounterBits = 32;
    }
#endif /* ENCRYPT_PKCS11_MECHANISM */
}

int pkcs11_crypto_encrypt(uint8_t *out, uint8_t *in, size_t size)
{
    CK_RV ret;
    CK_ULONG encrypted_len;

    if (pkcs11_dec_initialized)
        return -1;

    if (!pkcs11_enc_initialized) {
        CK_MECHANISM mech;

        mech.mechanism = ENCRYPT_PKCS11_MECHANISM;
        mech.pParameter = &pkcs11_params;
        mech.ulParameterLen = sizeof(pkcs11_params);

        ret = pkcs11_function_list->C_EncryptInit(pkcs11_session, &mech,
                pkcs11_key_handle);
        if (ret != CKR_OK) {
            return -1;
        }

        pkcs11_enc_initialized = 1;
    }

    encrypted_len = size;
    ret = pkcs11_function_list->C_EncryptUpdate(pkcs11_session, in, size, out,
            &encrypted_len);
    if (ret != CKR_OK) {
        return -1;
    }

    return 0;
}

int pkcs11_crypto_decrypt(uint8_t *out, uint8_t *in, size_t size)
{
    CK_RV ret;
    CK_ULONG decrypted_len;

    if (pkcs11_enc_initialized)
        return -1;

    if (!pkcs11_dec_initialized) {
        CK_MECHANISM mech;

        mech.mechanism = ENCRYPT_PKCS11_MECHANISM;
        mech.pParameter = &pkcs11_params;
        mech.ulParameterLen = sizeof(pkcs11_params);

        ret = pkcs11_function_list->C_DecryptInit(pkcs11_session, &mech,
                pkcs11_key_handle);
        if (ret != CKR_OK) {
            return -1;
        }

        pkcs11_dec_initialized = 1;
    }

    decrypted_len = size;
    ret = pkcs11_function_list->C_DecryptUpdate(pkcs11_session, in, size, out,
            &decrypted_len);
    if (ret != CKR_OK) {
        return -1;
    }

    return 0;
}

/* Erase the live copy of the login credential: bootloader memory is
 * retained after the handoff, and the credential must not survive in
 * it.  The volatile store keeps the zeroize from being optimized
 * away. */
static void pkcs11_pin_wipe(void)
{
    volatile uint8_t *pin;
    size_t i;

    pin = (volatile uint8_t *)pkcs11_pin;
    for (i = 0; i < sizeof(pkcs11_pin); i++) {
        pin[i] = 0;
    }
}

void pkcs11_crypto_deinit(void)
{
    if (encrypt_initialized) {
        pkcs11_function_list->C_CloseSession(pkcs11_session);
        encrypt_initialized = 0;
    }
    /* pkcs11_pin is pre-populated from the compile-time credential,
     * so wipe it even when no session was ever established: the
     * pre-handoff paths must not leave it in retained memory. */
    pkcs11_pin_wipe();
}

#endif

#if defined(EXT_ENCRYPTED) && (defined(__WOLFBOOT) || defined(UNIT_TEST) || defined(MMU))
/* Wipe the expanded firmware encryption key material out of the global
 * cipher contexts and the key buffer.  The RAM-boot handoff gives the
 * booted OS ownership of all of DDR, including wolfBoot's .bss: an
 * expanded AES schedule or ChaCha state is key-equivalent, so it must
 * not survive into the OS.  Call once after the last decryption and
 * before hal_prepare_boot()/do_boot(). */
void wolfBoot_encrypt_deinit(void)
{
#if defined(ENCRYPT_WITH_CHACHA)
    ForceZero(&chacha, sizeof(chacha));
#elif defined(ENCRYPT_WITH_SM4)
    wc_Sm4Free(&sm4_enc);
    wc_Sm4Free(&sm4_dec);
    ForceZero(&sm4_enc, sizeof(sm4_enc));
    ForceZero(&sm4_dec, sizeof(sm4_dec));
#elif defined(ENCRYPT_WITH_AES128) || defined(ENCRYPT_WITH_AES256)
    wc_AesFree(&aes_enc);
    wc_AesFree(&aes_dec);
    ForceZero(&aes_enc, sizeof(aes_enc));
    ForceZero(&aes_dec, sizeof(aes_dec));
#endif
    ForceZero(encrypt_iv_nonce, sizeof(encrypt_iv_nonce));
#if defined(MMU) && !defined(CUSTOM_ENCRYPT_KEY)
    ForceZero(ENCRYPT_KEY, sizeof(ENCRYPT_KEY));
#endif
    encrypt_initialized = 0;
}
#endif /* EXT_ENCRYPTED && (__WOLFBOOT || UNIT_TEST || MMU) */

/**
 * @brief Determine the partition address type.
 *
 * This function determines the partition type based on the provided address.
 * If the address belongs to the update partition or swap partition (if defined),
 * the corresponding partition type is returned.
 * Otherwise, PART_NONE is returned.
 *
 * @param a The address to check for its partition type.
 *
 * @return The partition type (PART_UPDATE, PART_SWAP, or PART_NONE).

 */
static uint8_t RAMFUNCTION part_address(uintptr_t a)
{
#ifdef WOLFBOOT_FIXED_PARTITIONS
    if ( 1 &&
#if !defined(WOLFBOOT_PART_USE_ARCH_OFFSET) && !defined(PULL_LINKER_DEFINES)
    #if WOLFBOOT_PARTITION_UPDATE_ADDRESS != 0
        (a >= WOLFBOOT_PARTITION_UPDATE_ADDRESS) &&
    #endif
#endif
        (a < WOLFBOOT_PARTITION_UPDATE_ADDRESS + WOLFBOOT_PARTITION_UPDATE_SIZE))
        return PART_UPDATE;
    if ( 1 &&
#if !defined(WOLFBOOT_PART_USE_ARCH_OFFSET) && !defined(PULL_LINKER_DEFINES)
    #if WOLFBOOT_PARTITION_SWAP_ADDRESS != 0
        (a >= WOLFBOOT_PARTITION_SWAP_ADDRESS) &&
    #endif
#endif
        (a < WOLFBOOT_PARTITION_SWAP_ADDRESS + WOLFBOOT_SECTOR_SIZE))
        return PART_SWAP;
#endif
    return PART_NONE;
}

#ifdef EXT_FLASH

/* ENCRYPT_CACHE is staged one whole encryption block at a time, so the amount
 * written per pass must be a block multiple: a partial block at the end of a
 * pass would be written as stale cache content and would leave the address
 * unaligned, desynchronising the keystream from ext_flash_decrypt_read().
 * NVM_CACHE_SIZE defaults to the erase unit in non-write-once builds and to
 * WOLFBOOT_SECTOR_SIZE in write-once builds. */
#define ENCRYPT_STAGE_SIZE \
    ((NVM_CACHE_SIZE) - ((NVM_CACHE_SIZE) % ENCRYPT_BLOCK_SIZE))
typedef char wolfBoot_encrypt_stage_size_check[
    (ENCRYPT_STAGE_SIZE >= ENCRYPT_BLOCK_SIZE) ? 1 : -1];

/**
 * @brief Write encrypted data to an external flash.
 *
 * This function encrypts the provided data using the configured external-flash
 * encryption cipher (ChaCha20, AES-CTR, or a PKCS#11-backed cipher, per build
 * configuration) and writes it to the external flash.
 *
 * @param address The address in the external flash to write the data to.
 * @param data Pointer to the data buffer to be written.
 * @param len The length of the data to be written.
 *
 *  @return int 0 if successful, -1 on failure.
 */
int RAMFUNCTION ext_flash_encrypt_write(uintptr_t address, const uint8_t *data,
    int len)
{
    uint8_t block[ENCRYPT_BLOCK_SIZE];
    uint8_t enc_block[ENCRYPT_BLOCK_SIZE];
    uint32_t row_address = address, row_offset;
    int sz = len, i, step, ret;
    uint8_t part;
    uint32_t iv_counter = 0;
    /* The one-shot IV offset (fallback IV) is consumed by the set_iv below;
     * the partial-block re-syncs further down must re-apply the same offset
     * or they would re-anchor the stream at the standard-IV position. */
    uint32_t iv_offset_at_entry = 0;
#if defined(EXT_ENCRYPTED) && !defined(WOLFBOOT_SMALL_STACK) && \
    !defined(NVM_FLASH_WRITEONCE) && !defined(WOLFBOOT_ENCRYPT_CACHE)
    uint8_t ENCRYPT_CACHE[NVM_CACHE_SIZE] XALIGNED_STACK(32);
#endif

    /* A zero-length request must not turn into a read-modify-write of the
     * containing block. */
    if (len < 0)
        return -1;
    if (len == 0)
        return 0;

    row_offset = address & (ENCRYPT_BLOCK_SIZE - 1);
    if (row_offset != 0) {
        row_address = address & ~(ENCRYPT_BLOCK_SIZE - 1);
        sz += ENCRYPT_BLOCK_SIZE - row_offset;
    }
    if (sz < ENCRYPT_BLOCK_SIZE) {
        sz = ENCRYPT_BLOCK_SIZE;
    }
    part = part_address(address);
    switch (part) {
        case PART_UPDATE:
            iv_counter = (address - WOLFBOOT_PARTITION_UPDATE_ADDRESS) /
                ENCRYPT_BLOCK_SIZE;
            /* Do not encrypt last sector */
            if (iv_counter >= (START_FLAGS_OFFSET_UPDATE -
                    ENCRYPT_BLOCK_SIZE) / ENCRYPT_BLOCK_SIZE) {
                return ext_flash_write(address, data, len);
            }
            if (wolfBoot_initialize_encryption() < 0)
                return -1;
            iv_offset_at_entry = encrypt_iv_offset;
            wolfBoot_crypto_set_iv(encrypt_iv_nonce, iv_counter);
            break;
        case PART_SWAP:
            /* data is coming from update and is already encrypted */
            return ext_flash_write(address, data, len);
        default:
            return -1;
    }

    /* encrypt blocks */
    if (sz > len) {
        step = ENCRYPT_BLOCK_SIZE - row_offset;
        /* Never consume more than the caller provided */
        if (step > len)
            step = len;
        if (ext_flash_read(row_address, block, ENCRYPT_BLOCK_SIZE)
                != ENCRYPT_BLOCK_SIZE) {
            ret = -1;
            goto exit;
        }
        /* The stored block is ciphertext: decrypt it so the untouched bytes
         * can be patched as plaintext and re-encrypted. Re-encrypting the
         * ciphertext as-is would double-XOR the untouched bytes and store
         * them in plaintext. */
        ret = crypto_decrypt(enc_block, block, ENCRYPT_BLOCK_SIZE);
        if (ret < 0)
            goto exit;
        XMEMCPY(block, enc_block, ENCRYPT_BLOCK_SIZE);
        XMEMCPY(block + row_offset, data, step);
        /* The decrypt above consumed keystream on backends that share one
         * stream state between encrypt and decrypt; re-sync the stream to
         * this block before re-encrypting. */
        encrypt_iv_offset = iv_offset_at_entry;
        wolfBoot_crypto_set_iv(encrypt_iv_nonce, iv_counter);
        ret = crypto_encrypt(enc_block, block, ENCRYPT_BLOCK_SIZE);
        if (ret < 0)
            goto exit;
        ret = ext_flash_write(row_address, enc_block, ENCRYPT_BLOCK_SIZE);
        if (ret < 0)
            goto exit;
        /* The request fits entirely within this block: nothing left to do */
        if (step == len)
            goto exit;
        address += step;
        data += step;
        sz = len - step;
    }

    /* encrypt remainder, staging at most one cache worth at a time */
    ret = 0;
    step = sz & ~(ENCRYPT_BLOCK_SIZE - 1);
    while (step > 0) {
        int chunk = step;
        if (chunk > (int)ENCRYPT_STAGE_SIZE)
            chunk = (int)ENCRYPT_STAGE_SIZE;
        for (i = 0; i < chunk / ENCRYPT_BLOCK_SIZE; i++) {
            XMEMCPY(block, data + (ENCRYPT_BLOCK_SIZE * i), ENCRYPT_BLOCK_SIZE);
            ret = crypto_encrypt(ENCRYPT_CACHE + (ENCRYPT_BLOCK_SIZE * i),
                block, ENCRYPT_BLOCK_SIZE);
            if (ret < 0)
                goto exit;
        }
        ret = ext_flash_write(address, ENCRYPT_CACHE, chunk);
        if (ret < 0)
            goto exit;
        address += chunk;
        data += chunk;
        step -= chunk;
    }

    /* Trailing bytes that do not fill a whole block. "address" is block
     * aligned here, so merge them into the block that already backs them,
     * the same way the unaligned head above is handled. */
    step = sz & (ENCRYPT_BLOCK_SIZE - 1);
    if (step > 0) {
        /* "address" is block-aligned here; index of the block being patched */
        uint32_t tail_iv_counter = (address - WOLFBOOT_PARTITION_UPDATE_ADDRESS) /
            ENCRYPT_BLOCK_SIZE;
        if (ext_flash_read(address, block, ENCRYPT_BLOCK_SIZE)
                != ENCRYPT_BLOCK_SIZE) {
            ret = -1;
            goto exit;
        }
        /* Sync the decrypt context to this block (on backends with separate
         * encrypt/decrypt contexts it did not advance with the full-block
         * writes above), then decrypt the stored ciphertext so the untouched
         * tail bytes survive the re-encryption. */
        encrypt_iv_offset = iv_offset_at_entry;
        wolfBoot_crypto_set_iv(encrypt_iv_nonce, tail_iv_counter);
        ret = crypto_decrypt(enc_block, block, ENCRYPT_BLOCK_SIZE);
        if (ret < 0)
            goto exit;
        XMEMCPY(block, enc_block, ENCRYPT_BLOCK_SIZE);
        XMEMCPY(block, data, step);
        encrypt_iv_offset = iv_offset_at_entry;
        wolfBoot_crypto_set_iv(encrypt_iv_nonce, tail_iv_counter);
        ret = crypto_encrypt(enc_block, block, ENCRYPT_BLOCK_SIZE);
        if (ret < 0)
            goto exit;
        ret = ext_flash_write(address, enc_block, ENCRYPT_BLOCK_SIZE);
    }

exit:
    /* The head/tail RMW paths above decrypted the stored neighbour blocks
     * into block/enc_block; scrub the plaintext (and any stale copies)
     * on every exit so it does not outlive the write on the stack. */
    ForceZero(block, sizeof(block));
    ForceZero(enc_block, sizeof(enc_block));
    return ret;
}

/**
 * @brief Read and decrypt data from an external flash.
 *
 * This function reads the encrypted data from the external flash,
 * decrypts it using the configured decryption algorithm (ChaCha20, AES-CTR,
 * or PKCS#11), and stores the decrypted data in the provided buffer.

 * @param address The address in the external flash to read the encrypted data from.
 * @param data Pointer to the buffer to store the decrypted data.
 * @param len The length of the data to be read and decrypted.
 *
 * @return The number of decrypted bytes read, or -1 on failure.
 *
 */
int RAMFUNCTION ext_flash_decrypt_read(uintptr_t address, uint8_t *data, int len)
{
    uint8_t  block[ENCRYPT_BLOCK_SIZE] XALIGNED_STACK(4);
    uint8_t  dec_block[ENCRYPT_BLOCK_SIZE] XALIGNED_STACK(4);
    uint32_t row_address = address, row_offset, iv_counter = 0;
    int i;
    int flash_read_size;
    int read_remaining = len;
    int unaligned_head_size, unaligned_trailer_size;
    uint8_t part;
    uintptr_t base_address;

    (void)base_address;
    (void)part;

    row_offset = address & (ENCRYPT_BLOCK_SIZE - 1);
    if (row_offset != 0) {
        row_address = address & ~(ENCRYPT_BLOCK_SIZE - 1);
    }
    part = part_address(row_address);
    switch (part) {
        case PART_UPDATE:
            iv_counter = (address - WOLFBOOT_PARTITION_UPDATE_ADDRESS) /
                ENCRYPT_BLOCK_SIZE;
            /* Do not decrypt last sector */
            if (iv_counter >= (START_FLAGS_OFFSET_UPDATE -
                    ENCRYPT_BLOCK_SIZE) / ENCRYPT_BLOCK_SIZE) {
                return ext_flash_read(address, data, len);
            }
            if (!encrypt_initialized) {
                if (crypto_init() < 0) {
                    return -1;
                }
            }
            if (fallback_iv_forced)
                encrypt_iv_offset = FALLBACK_IV_OFFSET;
            wolfBoot_crypto_set_iv(encrypt_iv_nonce, iv_counter);
            break;
        case PART_SWAP:
            break;

        default:
            return -1;
    }
    /* Decrypt block. If the address does not align with the encryption block,
     * decrypt then copy only the bytes from the requested address.
     */
    if (row_offset != 0) {
        unaligned_head_size = ENCRYPT_BLOCK_SIZE - row_offset;
        /* Never copy more than the caller asked for */
        if (unaligned_head_size > read_remaining)
            unaligned_head_size = read_remaining;
        if (ext_flash_read(row_address, block, ENCRYPT_BLOCK_SIZE)
                != ENCRYPT_BLOCK_SIZE) {
            return -1;
        }
        crypto_decrypt(dec_block, block, ENCRYPT_BLOCK_SIZE);
        XMEMCPY(data, dec_block + row_offset, unaligned_head_size);
        address += unaligned_head_size;
        data += unaligned_head_size;
        read_remaining -= unaligned_head_size;
        iv_counter++;
    }
    /* Trim the read size to align with the Encryption Blocks. Read the
     * remaining unaligned trailer bytes after, since the `data` buffer won't
     * have enough space to handle the extra bytes.
     */
    flash_read_size = read_remaining & ~(ENCRYPT_BLOCK_SIZE - 1);
    if (ext_flash_read(address, data, flash_read_size) != flash_read_size)
        return -1;
    for (i = 0; i < flash_read_size / ENCRYPT_BLOCK_SIZE; i++)
    {
        XMEMCPY(block, data + (ENCRYPT_BLOCK_SIZE * i), ENCRYPT_BLOCK_SIZE);
        crypto_decrypt(data + (ENCRYPT_BLOCK_SIZE * i), block,
                ENCRYPT_BLOCK_SIZE);
        iv_counter++;
    }

    address += flash_read_size;
    data += flash_read_size;
    read_remaining -= flash_read_size;

    /* Read the unaligned trailer bytes. */
    unaligned_trailer_size = read_remaining;
    if (unaligned_trailer_size > 0)
    {
        if (ext_flash_read(address, block, ENCRYPT_BLOCK_SIZE)
                != ENCRYPT_BLOCK_SIZE)
            return -1;
        crypto_decrypt(dec_block, block, ENCRYPT_BLOCK_SIZE);
        XMEMCPY(data, dec_block, unaligned_trailer_size);
        read_remaining -= unaligned_trailer_size;
    }
    return (len - read_remaining);
}
#endif /* EXT_FLASH */
#endif /* __WOLFBOOT */

#ifdef WOLFBOOT_DECRYPT_HDR
/* The decrypt loop in wolfBoot_ram_decrypt() copies in ENCRYPT_BLOCK_SIZE
 * granules, rounding the final write up to a block boundary. The size bound is
 * only safe if the RAM load region is itself block-aligned; assert that where
 * the region size is a compile-time constant (a macro in every such config). */
#if defined(WOLFBOOT_FIXED_PARTITIONS) && defined(WOLFBOOT_PARTITION_SIZE)
typedef char wolfBoot_ramboot_blockalign_check[
    ((WOLFBOOT_PARTITION_SIZE) % ENCRYPT_BLOCK_SIZE == 0) ? 1 : -1];
#elif defined(WOLFBOOT_RAMBOOT_MAX_SIZE)
typedef char wolfBoot_ramboot_blockalign_check[
    ((WOLFBOOT_RAMBOOT_MAX_SIZE) % ENCRYPT_BLOCK_SIZE == 0) ? 1 : -1];
#endif
/**
 * @brief Decrypt data from RAM.
 *
 * This function decrypts data from the RAM using the configured decryption
 * algorithm (ChaCha20, AES-CTR, or PKCS#11).
 *
 * @param src Pointer to the source buffer containing the encrypted data.
 * @param dst Pointer to the destination buffer to store the decrypted data.
 *
 *  @return int 0 if successful, -1 on failure.
 *
 */
int wolfBoot_ram_decrypt(uint8_t *src, uint8_t *dst)
{
    uint8_t dec_block[ENCRYPT_BLOCK_SIZE];
    uint8_t *row_address = src;
    uint32_t dst_offset = 0, iv_counter = 0;
    uint32_t len;
#ifdef WOLFBOOT_RAM_DECRYPT_EXT
    uint32_t stage_len;
#endif
#if defined(__WOLFBOOT) && defined(WOLFBOOT_LOAD_ADDRESS)
    uintptr_t wb_hi  = (uintptr_t)_end;
    uintptr_t img_lo = (uintptr_t)dst;
    uintptr_t img_hi;
#if defined(WOLFBOOT_ORIGIN)
    /* wolfBoot spans [WOLFBOOT_ORIGIN, _end]; range-intersect so it holds
     * whether wolfBoot is below or above the image -- e.g. ZynqMP FSBL
     * runs from high OCM while the image loads to low DDR, where the
     * plain "dst < _end" test gave a false positive. */
    uintptr_t wb_lo = (uintptr_t)(WOLFBOOT_ORIGIN);
#else
    /* Without WOLFBOOT_ORIGIN, wb_lo=0 keeps the original low-addr guard. */
    uintptr_t wb_lo = 0;
#endif
#endif

    if (!encrypt_initialized) {
        if (crypto_init() < 0) {
            wolfBoot_printf("Error initializing crypto!\n");
            return -1;
        }
    }

#ifdef WOLFBOOT_RAM_DECRYPT_EXT
    /* The flash is not memory mapped: stage the ciphertext at the load
     * address and decrypt it in place. */
#if defined(__WOLFBOOT) && defined(WOLFBOOT_LOAD_ADDRESS)
    if (ramboot_region_overlap(img_lo, img_lo + IMAGE_HEADER_SIZE, wb_lo,
            wb_hi)) {
        wolfBoot_printf("Error: image header at %p overlaps wolfBoot\n",
            (void*)img_lo);
        return -1;
    }
#endif
    if (ext_flash_read((uintptr_t)src, dst, IMAGE_HEADER_SIZE) !=
            IMAGE_HEADER_SIZE) {
        wolfBoot_printf("Error reading header at %p!\n", src);
        return -1;
    }
    row_address = dst;
#endif

    /* Attempt to decrypt firmware header */
    if (decrypt_header(row_address) != 0) {
        wolfBoot_printf("Error decrypting header at %p!\n", src);
        return -1;
    }
    /* dec_hdr is a byte buffer: copy the little-endian length field without an
     * unaligned cast, then convert to native byte order. */
    XMEMCPY(&len, dec_hdr + sizeof(uint32_t), sizeof(len));
    len = im2n(len);
    /* The length is the only field taken from the decrypted manifest;
     * scrub it before it can outlive this function in .bss. */
    dec_hdr_clear();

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
    if (len > WOLFBOOT_RAMBOOT_MAX_SIZE) {
        wolfBoot_printf("Invalid encrypted image size %u at %p\n", len, src);
        return -1;
    }
#elif defined(WOLFBOOT_FIXED_PARTITIONS)
    if (WOLFBOOT_PARTITION_SIZE <= IMAGE_HEADER_SIZE ||
            len > (uint32_t)(WOLFBOOT_PARTITION_SIZE - IMAGE_HEADER_SIZE)) {
        wolfBoot_printf("Invalid encrypted image size %u at %p\n", len, src);
        return -1;
    }
#endif

    /* decrypt content */
#if defined(__WOLFBOOT) && defined(WOLFBOOT_LOAD_ADDRESS)
    /* Overlap check: the image destination must not overwrite wolfBoot's own
     * code/data/bss (ends at _end), mirroring the ramboot loader guard. The
     * length comes from the unauthenticated header, so a bit-flipped size
     * field must not reach the decrypt loop. The image occupies
     * [dst, dst+header+len]. */
    /* The decrypt loop writes whole ENCRYPT_BLOCK_SIZE blocks, so the last
     * block can land up to a block past the nominal end: round the image
     * size up before the overlap test. */
    img_hi = img_lo + (((uintptr_t)IMAGE_HEADER_SIZE + (uintptr_t)len +
                        (uintptr_t)ENCRYPT_BLOCK_SIZE - 1) &
                       ~((uintptr_t)ENCRYPT_BLOCK_SIZE - 1));
    if (ramboot_region_overlap(img_lo, img_hi, wb_lo, wb_hi)) {
        wolfBoot_printf("Error: image %p-%p overlaps wolfBoot %p-%p\n",
            (void*)img_lo, (void*)img_hi, (void*)wb_lo, (void*)wb_hi);
        return -1;
    }
#endif
#ifdef WOLFBOOT_RAM_DECRYPT_EXT
    stage_len = (len + ENCRYPT_BLOCK_SIZE - 1) & ~(ENCRYPT_BLOCK_SIZE - 1);
    if (ext_flash_read((uintptr_t)src + IMAGE_HEADER_SIZE,
            dst + IMAGE_HEADER_SIZE, (int)stage_len) != (int)stage_len) {
        wolfBoot_printf("Error reading image at %p!\n", src);
        return -1;
    }
#endif
    while (dst_offset < (len + IMAGE_HEADER_SIZE)) {
        wolfBoot_crypto_set_iv(encrypt_iv_nonce, iv_counter);
        crypto_decrypt(dec_block, row_address, ENCRYPT_BLOCK_SIZE);
        XMEMCPY(dst + dst_offset, dec_block, ENCRYPT_BLOCK_SIZE);
        row_address += ENCRYPT_BLOCK_SIZE;
        dst_offset += ENCRYPT_BLOCK_SIZE;
        iv_counter++;
    }
    return 0;
}
#endif /* WOLFBOOT_DECRYPT_HDR */
#endif /* EXT_ENCRYPTED */

/* A secure application without wolfCrypt TZ is entered Secure and exports no
 * NSC entries, so Non-secure code cannot reach the update partition. */
#if defined(__WOLFBOOT) && defined(TZEN) && \
    (!defined(WOLFBOOT_SECURE_APP) || defined(WOLFCRYPT_SECURE_MODE))

/* The wolfBoot_nsc_* functions are cmse_nonsecure_entry veneers callable by any
 * non-secure code. Pointer arguments arrive directly from the NS caller and are
 * used as the write target of the secure callee. Validate the whole range lives
 * in the non-secure world before writing, otherwise an NS caller could aim the
 * write at Secure SRAM (a confused-deputy write primitive). The check verifies
 * only the Secure/Non-secure attribution (CMSE_NONSECURE); the MPU read/write
 * permission bits are deliberately not required, as they read back as 0 when the
 * NS MPU is disabled (NO_MPU) and do not constrain Secure accesses to NS memory
 * anyway. Outside a CMSE secure build there is no security boundary, so the check
 * collapses to a non-NULL pass-through. Same fix pattern as earlier reports. */
#if defined(__ARM_FEATURE_CMSE) && (__ARM_FEATURE_CMSE == 3U)
#include <arm_cmse.h>
#define WOLFBOOT_NSC_NS_RW(p, sz) \
    cmse_check_address_range((void*)(p), (size_t)(sz), CMSE_NONSECURE)
#else
#define WOLFBOOT_NSC_NS_RW(p, sz) ((void*)(p))
#endif

CSME_NSE_API
void wolfBoot_nsc_success(void)
{
    wolfBoot_success();
}

CSME_NSE_API
void wolfBoot_nsc_update_trigger(void)
{
    wolfBoot_update_trigger();
}

CSME_NSE_API
uint32_t wolfBoot_nsc_get_image_version(uint8_t part)
{
    return wolfBoot_get_image_version(part);
}

CSME_NSE_API
int wolfBoot_nsc_get_partition_state(uint8_t part, uint8_t *st)
{
    if (WOLFBOOT_NSC_NS_RW(st, sizeof(uint8_t)) == NULL)
        return -1;
    return wolfBoot_get_partition_state(part, st);
}

CSME_NSE_API
int wolfBoot_nsc_erase_update(uint32_t address, uint32_t len)
{
    int ret;

    if (address > WOLFBOOT_PARTITION_UPDATE_SIZE)
        return -1;
    if (len > WOLFBOOT_PARTITION_UPDATE_SIZE - address)
        return -1;

#ifdef PART_UPDATE_EXT
    ext_flash_unlock();
    ret = ext_flash_erase(address + WOLFBOOT_PARTITION_UPDATE_ADDRESS, len);
    ext_flash_lock();
#else
    hal_flash_unlock();
    ret = hal_flash_erase(address + WOLFBOOT_PARTITION_UPDATE_ADDRESS, len);
    hal_flash_lock();
#endif
    return ret;
}

CSME_NSE_API
int wolfBoot_nsc_write_update(uint32_t address, const uint8_t *buf, uint32_t len)
{
    int ret;

    if (address > WOLFBOOT_PARTITION_UPDATE_SIZE)
        return -1;
    if (len > WOLFBOOT_PARTITION_UPDATE_SIZE - address)
        return -1;
    if (len > 0 && WOLFBOOT_NSC_NS_RW(buf, len) == NULL)
        return -1;

#ifdef PART_UPDATE_EXT
    ext_flash_unlock();
    ret = ext_flash_check_write(address + WOLFBOOT_PARTITION_UPDATE_ADDRESS,
            buf, len);
    ext_flash_lock();
#else
    hal_flash_unlock();
    ret = hal_flash_write(address + WOLFBOOT_PARTITION_UPDATE_ADDRESS, buf, len);
    hal_flash_lock();
#endif
    return ret;
}

#endif /* __WOLFBOOT && TZEN && (!WOLFBOOT_SECURE_APP || WOLFCRYPT_SECURE_MODE) */
