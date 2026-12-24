/* versal2_el3.c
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

#include "versal2_el3.h"
#include "printf.h"
#ifdef WOLFBOOT_GZIP
#include "gzip.h"
#endif
#include <string.h>

struct versal2_region {
    uintptr_t start;
    uintptr_t end;
};

/* Each end is exclusive. A window may end exactly at the next region. */
static int versal2_fit_window(struct versal2_image *image,
    uintptr_t other, const struct versal2_region *regions, unsigned count)
{
    uintptr_t start = image->load;
    uintptr_t end = VERSAL2_DDR_0_HIGH + 1;
    unsigned i;

    if (start == 0 || start >= end || start == other) {
        return -1;
    }
    for (i = 0; i < count; i++) {
        if (start >= regions[i].start && start < regions[i].end) {
            return -1;
        }
        if (start < regions[i].start && regions[i].start < end) {
            end = regions[i].start;
        }
    }
    if (start < other && other < end) {
        end = other;
    }
    if (end - start < image->limit) {
        image->limit = end - start;
    }
    return 0;
}

static int versal2_stage_region(struct versal2_region *regions,
    unsigned count, uintptr_t start, uintptr_t size)
{
    unsigned i;

    if (start == 0 || start > VERSAL2_DDR_0_HIGH || size == 0 ||
            size > VERSAL2_DDR_0_HIGH + 1 - start) {
        return -1;
    }
    for (i = 0; i < count; i++) {
        if (start < regions[i].end && start + size > regions[i].start) {
            return -1;
        }
    }
    regions[count].start = start;
    regions[count].end = start + size;
    return 0;
}

/* For FIT-selected destinations, the entry must match the load address. */
static uintptr_t versal2_fit_entry(const fdt_ctx *fit, int node)
{
    uintptr_t load = (uintptr_t)fdt_getprop_address(fit, node, "load");
    int len;

    if (fdt_getprop(fit, node, "entry", &len) != NULL &&
            (uintptr_t)fdt_getprop_address(fit, node, "entry") != load) {
        return 0;
    }
    return load;
}

static int versal2_fit_image(fdt_ctx *fit, int node,
    struct versal2_image *image)
{
    int len, comp_len;
    const char *comp;
    const uint8_t *data;

    data = fdt_getprop(fit, node, "data", &len);
    /* BL31 and the application need at least one AArch64 instruction. */
    if (data == NULL || len < 4) {
        return -1;
    }
    comp = fdt_getprop(fit, node, "compression", &comp_len);
#ifdef WOLFBOOT_GZIP
    if (comp != NULL && comp_len == 5 && memcmp(comp, "gzip", 5) == 0) {
        uint32_t size;
        if (len < GZIP_HEADER_MIN_SIZE + GZIP_TRAILER_SIZE) {
            return -1;
        }
        /* Read the little-endian ISIZE as in gz_parse_trailer(). */
        data += len - sizeof(size);
        size = (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
               ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
        if (size < 4 || size > image->limit) {
            return -1;
        }
        image->limit = size;
        return 0;
    }
#endif
    if (comp != NULL && (comp_len != 5 || memcmp(comp, "none", 5) != 0)) {
        return -1;
    }
    if ((uint32_t)len > image->limit) {
        return -1;
    }
    image->limit = len;
    return 0;
}

#ifdef VERSAL2_EL2_RESUME
/* A FIT tree is copied from inline data to the fixed DTB window. */
static int versal2_fit_dtb(fdt_ctx *fit, const char *name, fdt_ctx *tree)
{
    int len, node;
    const char *comp;
    const void *data;

    if (strcmp(name, "fdt-1") != 0) {
        return -1;
    }
    node = fdt_path_offset(fit, "/images/fdt-1");
    if (node < 0 || fdt_getprop(fit, node, "load", &len) != NULL ||
            fdt_getprop(fit, node, "entry", &len) != NULL) {
        return -1;
    }
    comp = fdt_getprop(fit, node, "compression", &len);
    if (comp != NULL && (len != 5 || memcmp(comp, "none", 5) != 0)) {
        return -1;
    }
    data = fdt_getprop(fit, node, "data", &len);
    if (data == NULL || len <= 0 || (uint32_t)len > WOLFBOOT_DTS_MAX_SIZE) {
        return -1;
    }
    return fdt_open(tree, (void *)data, (uint32_t)len);
}

#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
static int versal2_fit_ramdisk(fdt_ctx *fit, const char *name,
    int bl31, int bl33)
{
    int images = fdt_path_offset(fit, "/images");
    int node, len;
    const char *type;

    if (name == NULL || images < 0) {
        return -1;
    }
    node = fdt_subnode_offset(fit, images, name);
    if (node < 0 || node == bl31 || node == bl33 ||
            node == fdt_path_offset(fit, "/images/fdt-1")) {
        return -1;
    }
    type = fdt_getprop(fit, node, "type", &len);
    if (type == NULL || len != sizeof("ramdisk") ||
            memcmp(type, "ramdisk", sizeof("ramdisk")) != 0) {
        return -1;
    }
    return 0;
}
#endif

#endif /* VERSAL2_EL2_RESUME */

int versal2_el3_load(fdt_ctx *fit, uintptr_t wb_end,
    struct versal2_fit *selected)
{
    struct versal2_image *atf = &selected->atf, *app = &selected->app;
    const char *kernel = NULL, *dt = NULL, *rd = NULL, *fpga = NULL;
    uintptr_t payload = (uintptr_t)fit->blob;
    uintptr_t end = payload + fit->capacity;
    struct versal2_region regions[4] = {
        { WOLFBOOT_ORIGIN, wb_end }
    };
#ifdef VERSAL2_EL2_RESUME
    fdt_ctx tree;
#endif
    unsigned count = 2;
    int loaded = 0;
    int bl31 = fdt_path_offset(fit, "/images/atf");
    int bl33 = fdt_path_offset(fit, "/images/kernel-1");

    if (bl31 < 0) {
        wolfBoot_printf("EL3: no BL31 (atf) in the boot image\n");
        return -1;
    }
    fit_find_images(fit, &kernel, &dt, &rd, &fpga);
    if (bl33 < 0 || kernel == NULL || strcmp(kernel, "kernel-1") != 0 ||
            fpga != NULL) {
        wolfBoot_printf("EL3: expected a kernel-1 and atf FIT\n");
        return -1;
    }
    /* The RAM loader still needs the header for the device-tree digest.
     * fdt_open() received the full signed payload size as its capacity. */
    if (payload < IMAGE_HEADER_SIZE || end <= payload) {
        wolfBoot_printf("EL3: invalid staged image range\n");
        return -1;
    }
    regions[1].start = payload - IMAGE_HEADER_SIZE;
    regions[1].end = end;
    if (versal2_stage_region(regions, count, WOLFBOOT_LOAD_DTS_ADDRESS,
            WOLFBOOT_DTS_MAX_SIZE) != 0) {
        wolfBoot_printf("EL3: invalid DTB window\n");
        return -1;
    }
    count++;
#ifndef VERSAL2_EL2_RESUME
    if (dt != NULL || rd != NULL) {
        wolfBoot_printf("EL3: direct BL33 cannot receive a FIT tree\n");
        return -1;
    }
#else
    if (dt != NULL && versal2_fit_dtb(fit, dt, &tree) != 0) {
        wolfBoot_printf("EL3: expected inline fdt-1\n");
        return -1;
    }
#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
    if (dt == NULL || versal2_fit_ramdisk(fit, rd, bl31, bl33) != 0) {
        wolfBoot_printf("EL3: missing required ramdisk or DTB\n");
        return -1;
    }
#endif
    if (rd != NULL) {
#ifdef WOLFBOOT_FIT_RAMDISK
        if (fit_ramdisk_address() == 0) {
            wolfBoot_printf("EL3: ramdisk needs a configured load address\n");
            return -1;
        }
        if (dt == NULL || versal2_stage_region(regions, count,
                fit_ramdisk_address(), WOLFBOOT_FIT_MAX_RAMDISK) != 0) {
            wolfBoot_printf("EL3: invalid ramdisk layout\n");
            return -1;
        }
        count++;
#else
        wolfBoot_printf("EL3: FIT ramdisk support disabled\n");
        return -1;
#endif
    }
#endif
    atf->load = versal2_fit_entry(fit, bl31);
    atf->limit = VERSAL2_BL31_SIZE;
    app->limit = WOLFBOOT_FIT_MAX_DECOMP;
    /* Match fit_load_kernel(): a fixed destination replaces load and entry. */
    app->load = fit_kernel_address();
    if (app->load == 0) {
        app->load = versal2_fit_entry(fit, bl33);
    }
    else {
        app->limit = WOLFBOOT_FIT_MAX_KERNEL;
    }
    if (!versal2_el3_handoff_ok(atf->load, app->load, VERSAL2_BL33_BASE,
            WOLFBOOT_ORIGIN, wb_end) ||
            versal2_fit_window(atf, app->load, regions, count) != 0 ||
            atf->limit != VERSAL2_BL31_SIZE ||
            versal2_fit_window(app, atf->load, regions, count) != 0) {
        wolfBoot_printf("EL3: refused BL31 / BL33 load layout\n");
        return -1;
    }
    if (atf->limit > WOLFBOOT_FIT_MAX_DECOMP) {
        atf->limit = WOLFBOOT_FIT_MAX_DECOMP;
    }
    if (versal2_fit_image(fit, bl31, atf) != 0 ||
            versal2_fit_image(fit, bl33, app) != 0) {
        wolfBoot_printf("EL3: invalid BL31 or application image\n");
        return -1;
    }
    /* The bytes loaded must match the size checked above, even when
     * the inflater stops before the end of the FIT data property. */
    if (fit_load_image_to(fit, kernel, (void*)app->load, app->limit,
            &loaded) == NULL || loaded < 4 || (uint32_t)loaded != app->limit) {
        wolfBoot_printf("EL3: failed to load kernel-1\n");
        return -1;
    }
    loaded = 0;
    if (fit_load_image_to(fit, "atf", (void*)atf->load, atf->limit,
            &loaded) == NULL || loaded < 4 || (uint32_t)loaded != atf->limit) {
        wolfBoot_printf("EL3: failed to load BL31 (atf)\n");
        return -1;
    }
    selected->dtb = NULL;
    selected->ramdisk_size = 0;
#ifdef VERSAL2_EL2_RESUME
    if (dt != NULL) {
        /* Patch only the staged copy, leaving the signed FIT intact. */
        void *dst = (void *)WOLFBOOT_LOAD_DTS_ADDRESS;
        memcpy(dst, tree.blob, fdt_size(&tree));
#ifdef WOLFBOOT_FIT_RAMDISK
        if (rd != NULL &&
                (fdt_open(&tree, dst, WOLFBOOT_DTS_MAX_SIZE) != 0 ||
                 fit_load_ramdisk_ex(fit, rd, &tree,
                     &selected->ramdisk_size) != 0)) {
            wolfBoot_printf("EL3: failed to load ramdisk or fix up DTB\n");
            return -1;
        }
#endif
        selected->dtb = dst;
    }
#endif
    return 0;
}
