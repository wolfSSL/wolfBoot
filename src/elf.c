/* elf.c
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
 *
 * Simple elf32 or elf64 loader support
 */

#ifdef WOLFBOOT_ELF

#include "wolfboot/wolfboot.h"
#include "printf.h"
#include "string.h"
#include "elf.h"
#include "hal.h"

#ifdef __riscv
#include "hal/riscv.h"
#endif

#ifdef ARCH_PPC
#include "hal/nxp_ppc.h"
#endif

/* support for elf parsing debug printf */
#if defined(DEBUG) || defined(ELF_PARSER)
#if defined(DEBUG_ELF) && DEBUG_ELF == 0
#undef DEBUG_ELF
#else
#undef  DEBUG_ELF
#define DEBUG_ELF
#endif
#endif


#ifdef WOLFBOOT_ELF_FLASH_SCATTER
static int check_scatter_format(const unsigned char* ehdr, int is_elf32);
#endif



#if defined(MMU) || defined(WOLFBOOT_FSP) || defined(WOLFBOOT_ELF)
/* Loader for elf32 or elf64 format program headers.
 * Returns 0 on success and stores the entry point in *pentry; returns a
 * negative value on error (*pentry is left untouched).
 */
int elf_load_image_mmu(uint8_t *image, uint32_t image_sz, uintptr_t *pentry,
    elf_mmu_map_cb mmu_cb)
{
    elf32_header* h32 = (elf32_header*)image;
    elf64_header* h64 = (elf64_header*)image;
    uint16_t entry_count, entry_size;
    uint8_t *entry_off;
    uint32_t ph_offset;
    uintptr_t entry_point;
    int is_elf32, is_le, i;
    /* Cache for program headers: 
     * Allows safe in-place ELF loading (e.g. RAM boot) where segment 
     * copies via memmove could overwrite unread headers */
    uint8_t ph_cache[ELF_MAX_PH * sizeof(elf64_program_header)];
    uint32_t ph_table_sz;

#ifdef DEBUG_ELF
    wolfBoot_printf("Loading elf at %p\r\n", (void*)image);
#endif

    /* Verify image is large enough for the smallest ELF header */
    if (image_sz < sizeof(elf32_header)) {
        return -1; /* image too small */
    }

    /* Verify ELF header */
    if (memcmp(h32->ident, ELF_IDENT_STR, 4) != 0) {
        return -1; /* not valid header identifier */
    }

    /* Load class and endianess */
    is_elf32 = (h32->ident[4] == ELF_CLASS_32);
    is_le = (h32->ident[5] == ELF_ENDIAN_LITTLE);
    (void)is_le;

    /* Verify image is large enough for the actual ELF header type */
    if (!is_elf32 && image_sz < sizeof(elf64_header)) {
        return -1; /* image too small for elf64 header */
    }

    /* Verify this is an executable */
    if (GET_H16(type) != ELF_HET_EXEC) {
        return -2; /* not executable */
    }

#ifdef DEBUG_ELF
    wolfBoot_printf("Found valid elf%d (%s endian)\r\n",
        is_elf32 ? 32 : 64, is_le ? "little" : "big");
#endif

    /* Read the entry point before any segment is copied. On an in-place
     * load the first PT_LOAD segment's destination is the image buffer
     * itself, so the memmove below overwrites this header -- reading
     * e_entry afterwards yields whatever segment data landed on it. The
     * program headers are already cached for the same reason. */
    entry_point = GET_H64(entry);

    /* programs */
    ph_offset = GET_H32(ph_offset);
    entry_size = GET_H16(ph_entry_size);
    entry_count = GET_H16(ph_entry_count);

    /* Validate program header table is within image bounds and that
     * each entry is big enough to hold one program header: a smaller
     * e_phentsize would make the last loop iteration read past the
     * validated table. */
    if (ph_offset >= image_sz ||
        entry_size == 0 ||
        entry_size < (is_elf32 ? (uint16_t)sizeof(elf32_program_header) :
                            (uint16_t)sizeof(elf64_program_header)) ||
        entry_count > (image_sz / entry_size) ||
        ((uint32_t)entry_count * entry_size) > (image_sz - ph_offset)) {
        return -3; /* program header table out of bounds */
    }
    entry_off = image + ph_offset;

    /* Cache program headers on the stack so that in-place segment copies
     * (memmove) cannot corrupt headers that have not been read yet.
     * This is critical for RAM-boot where the ELF buffer address equals
     * the target virtual address of the first LOAD segment. */
    ph_table_sz = (uint32_t)entry_count * entry_size;
    if (entry_count <= ELF_MAX_PH && ph_table_sz <= sizeof(ph_cache)) {
        memcpy(ph_cache, entry_off, ph_table_sz);
        entry_off = ph_cache;
    }

#ifdef DEBUG_ELF
    wolfBoot_printf("Program Headers %d (size %d)\r\n", entry_count, entry_size);
#endif
    for (i = 0; i < entry_count; i++) {
        uint8_t *ptr = ((uint8_t*)entry_off) + (i * entry_size);
        elf32_program_header* e32 = (elf32_program_header*)ptr;
        elf64_program_header* e64 = (elf64_program_header*)ptr;
        uint32_t type = GET_E32(type);
        uintptr_t paddr = GET_E64(paddr);
        uintptr_t vaddr = GET_E64(vaddr);
        uintptr_t mem_size = GET_E64(mem_size);
        uintptr_t offset = GET_E64(offset);
        uintptr_t file_size = GET_E64(file_size);

        if (type != ELF_PT_LOAD || mem_size == 0) {
            continue;
        }

        /* Validate segment data is within image bounds and fits the
         * segment: the copy below writes file_size bytes at vaddr. */
        if (file_size > mem_size || (file_size > 0 &&
            (offset >= image_sz || file_size > image_sz - offset))) {
            return -4; /* segment offset/size out of bounds */
        }

        if (GET_E64(vaddr) > (uint64_t)UINTPTR_MAX - GET_E64(mem_size)) {
            return -5; /* segment destination out of range */
        }

#ifdef DEBUG_ELF
        if (file_size > 0) {
            wolfBoot_printf(
                "Load %u bytes (offset %p) to %p (p %p)\r\n",
                (uint32_t)mem_size, (void*)offset, (void*)vaddr, (void*)paddr);
        }
        if (mem_size > file_size) {
            wolfBoot_printf(
                "Clear %u bytes at %p (p %p)\r\n",
                (uint32_t)(mem_size - file_size), (void*)vaddr, (void*)paddr);
        }
#endif

#ifndef ELF_PARSER
        if (mmu_cb != NULL) {
            int map_ret = -1;
            /* The callback takes a 32-bit size; a larger segment would be
             * mapped and checked shorter than it is written. */
#if UINTPTR_MAX > 0xFFFFFFFFUL
            if (mem_size <= 0xFFFFFFFFUL)
#endif
                map_ret = mmu_cb(vaddr, paddr, (uint32_t)mem_size);
            if (map_ret != 0) {
                /* Never silently drop a PT_LOAD segment: a failed mapping
                 * leaves a hole in the image, and publishing the entry
                 * point for a partially loaded ELF is worse than failing
                 * the load. */
                wolfBoot_printf("ELF: failed to map %u bytes to %p "
                    "(p %p) -- aborting ELF load\r\n",
                    (uint32_t)mem_size, (void*)vaddr, (void*)paddr);
                return -6;
            }
        }

        /* Confirm the entry won't clobber remaining unread program headers.
         * Only protect headers [i+1, entry_count) not yet parsed.
         * Use memmove for safe in-place ELF loading (e.g., RAM boot). */
        if (i + 1 >= entry_count || /* last header, nothing left to protect */
            (uint8_t*)vaddr + mem_size <= (entry_off + ((i + 1) * entry_size)) ||
            (uint8_t*)vaddr > (entry_off + entry_count * entry_size))
        {
            memmove((void*)vaddr, image + offset, file_size);
            if (mem_size > file_size) {
                memset((void*)(uintptr_t)(vaddr + file_size), 0,
                    mem_size - file_size);
            }
        #ifdef ARCH_PPC
            flush_cache(paddr, mem_size);
        #endif
        #ifdef __riscv
            riscv_icache_sync();
        #endif
        }
        else {
            /* The destination overlaps program headers we still need to
             * read -- i.e. the staging buffer (image) overlaps the ELF's
             * own load region. Never silently drop a PT_LOAD segment:
             * doing so leaves a hole in .text/.data and the OS executes
             * garbage (observed as a spurious early trap). Fail loudly so
             * the staging address (WOLFBOOT_LOAD_ADDRESS) can be moved
             * above the segment span. */
            wolfBoot_printf("ELF: segment vaddr %p (sz %u) would clobber "
                "program headers -- staging buffer overlaps load region; "
                "aborting ELF load\n", (void*)vaddr, (uint32_t)file_size);
            return -5;
        }
#endif /* !ELF_PARSER */
    }

    /* Publish the entry point only once every check above has passed: callers
     * fall back to the raw binary on failure and must not be left with a
     * partially validated ELF's declared entry. */
    *pentry = entry_point;

#ifdef DEBUG_ELF
    wolfBoot_printf("Entry point %p\r\n", (void*)*pentry);
#endif

    return 0;
}
#endif /* MMU || WOLFBOOT_FSP || WOLFBOOT_ELF */

int elf_open(const unsigned char *ehdr, int *is_elf32)
{
    const unsigned char *ident = ehdr;
    /* Verify ELF header */
    if (memcmp(ident, ELF_IDENT_STR, 4) != 0) {
        return -1; /* not valid header identifier */
    }
#ifdef DEBUG_ELF
    wolfBoot_printf("ELF image found\n");
#endif /* DEBUG_ELF */
    *is_elf32 = !!(ident[ELF_CLASS_OFF] == ELF_CLASS_32);

#ifdef WOLFBOOT_ELF_FLASH_SCATTER
    return check_scatter_format(ehdr, *is_elf32);
#else
    return 0;
#endif
}

#ifdef WOLFBOOT_ELF_FLASH_SCATTER
/* Check that the program header table immediately follows the ELF header, as
 * scattered loading requires. Returns 0 if it does, -1 otherwise. The
 * identification bytes must already have been validated (see elf_open()). */
static int check_scatter_format(const unsigned char* ehdr, int is_elf32)
{
    /* Check that the program header table immediately follows the elf header */
    if (is_elf32) {
        const elf32_header* elf32_hdr = (const elf32_header*)ehdr;
        /* For 32-bit ELF, program header table should start at offset equal to
         * sizeof(elf32_header) */
        if (elf32_hdr->ph_offset != sizeof(elf32_header)) {
            wolfBoot_printf("ELF32: Program header table not immediately after "
                            "ELF header\n");
            return -1;
        }
    }
    else {
        const elf64_header* elf64_hdr = (const elf64_header*)ehdr;
        /* For 64-bit ELF, program header table should start at offset equal to
         * sizeof(elf64_header) */
        if (elf64_hdr->ph_offset != sizeof(elf64_header)) {
            wolfBoot_printf("ELF64: Program header table not immediately after "
                            "ELF header\n");
            return -1;
        }
    }

    return 0;
}

/* Returns the combined size of the elf header and program header table. This
 * assumes the program header table immediately follows the elf header. */
int64_t elf_hdr_pht_combined_size(const unsigned char* ehdr)
{
    int sz = 0;
    int is_elf32;
    if (elf_open(ehdr, &is_elf32) != 0)
        return -1;
    if (is_elf32) {
        const elf32_header* elf32_hdr = (const elf32_header*)ehdr;
        sz                            = sizeof(elf32_header);
        sz += elf32_hdr->ph_entry_count * sizeof(elf32_program_header);
    }
    else {
        const elf64_header* elf64_hdr = (const elf64_header*)ehdr;
        sz                            = sizeof(elf64_header);
        sz += elf64_hdr->ph_entry_count * sizeof(elf64_program_header);
    }
    return sz;
}
#endif /* WOLFBOOT_ELF_FLASH_SCATTER */


#endif /* WOLFBOOT_ELF */
