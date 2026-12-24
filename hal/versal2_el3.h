/* versal2_el3.h
 *
 * Versal Gen 2 EL3 FIT layout. See hal/versal2.h for the TF-A handoff.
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

#ifndef WOLFBOOT_VERSAL2_EL3_H
#define WOLFBOOT_VERSAL2_EL3_H

#include "target.h"
#include "wolfboot/wolfboot.h"
#include "versal2.h"
#include "fdt.h"

/* TF-A MEM_SIZE covers the loaded image and its runtime storage. */
#ifndef VERSAL2_BL31_SIZE
    #define VERSAL2_BL31_SIZE 0x200000U
#endif

struct versal2_image {
    uintptr_t load;
    /* Available capacity during validation, actual bytes on success. */
    uint32_t limit;
};

struct versal2_fit {
    struct versal2_image atf, app;
    void *dtb;
    int ramdisk_size;
};

/* wb_end is the exclusive end of wolfBoot. Return zero with all requested
 * images staged, or -1 to let the RAM loader try the other slot. */
int versal2_el3_load(fdt_ctx *fit, uintptr_t wb_end,
    struct versal2_fit *selected);

#endif
