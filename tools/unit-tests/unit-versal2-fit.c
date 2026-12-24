/* unit-versal2-fit.c
 *
 * Exercise the VEK385 EL3 loader with real FIT images.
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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
 */

#include <check.h>
#include <stdint.h>
#include <string.h>
#include "target.h"

#include "gzip.h"
#include "../../hal/versal2_el3.h"

uintptr_t kernel_override;
uint32_t dtb_stage[WOLFBOOT_DTS_MAX_SIZE / 4];
uint8_t ramdisk_stage[WOLFBOOT_FIT_MAX_RAMDISK] __attribute__((aligned(4)));

static struct {
    uint8_t before[VERSAL2_BL31_SIZE];
    uint8_t header[IMAGE_HEADER_SIZE];
    uint32_t blob[256];
    uint8_t after[VERSAL2_BL31_SIZE];
} staged;
static uint8_t output[32] __attribute__((aligned(4)));

/* gzip.compress(payload, mtime=0) for "kernel data" and "BL31". */
static const uint8_t kernel_gz[] = {
    0x1f,0x8b,0x08,0x00,0x00,0x00,0x00,0x00,0x02,0xff,0xcb,0x4e,
    0x2d,0xca,0x4b,0xcd,0x51,0x48,0x49,0x2c,0x49,0x04,0x00,0x66,
    0x99,0x46,0xdf,0x0b,0x00,0x00,0x00
};
static const uint8_t atf_gz[] = {
    0x1f,0x8b,0x08,0x00,0x00,0x00,0x00,0x00,0x02,0xff,0x73,0xf2,
    0x31,0x36,0x04,0x00,0x04,0x5e,0x6c,0xcc,0x04,0x00,0x00,0x00
};

static void add_image(fdt_ctx *fit, int images, const char *name,
    const void *data, int len, uint8_t *dst, const char *compression)
{
    uint64_t address = cpu_to_fdt64((uintptr_t)dst);
    int node = fdt_add_subnode(fit, images, name);

    ck_assert_int_ge(node, 0);
    ck_assert_int_eq(fdt_setprop(fit, node, "data", data, len), 0);
    ck_assert_int_eq(fdt_setprop(fit, node, "compression", compression, 5), 0);
    if (dst != NULL) {
        ck_assert_int_eq(fdt_setprop(fit, node, "load", &address, 8), 0);
        ck_assert_int_eq(fdt_setprop(fit, node, "entry", &address, 8), 0);
    }
}

enum fixture {
    PLAIN, GZIP, BAD_APP_CRC, BAD_ATF_CRC, TOO_CLOSE, BAD_ENTRY,
    ATF_TOO_BIG, ATF_GZIP_TOO_BIG, FIXTURE_COUNT
};

static void empty_tree(uint32_t *blob)
{
    /* Empty v17 tree with a terminated reservation list and root node. */
    const uint32_t empty[] = {
        FDT_MAGIC, 72, 56, 72, 40, 17, 16, 0, 0, 16,
        0, 0, 0, 0, FDT_BEGIN_NODE, 0, FDT_END_NODE, FDT_END
    };
    unsigned i;

    for (i = 0; i < sizeof(empty) / sizeof(empty[0]); i++) {
        blob[i] = cpu_to_fdt32(empty[i]);
    }
}

static void build_fit(fdt_ctx *fit, enum fixture variant, uint8_t *bl31,
    uint8_t *app)
{
    uint8_t kernel[sizeof(kernel_gz)], firmware[sizeof(atf_gz)];
    int images, configs, conf;

    memset(output, 0xa5, sizeof(output));
    empty_tree(staged.blob);
    ck_assert_int_eq(fdt_open(fit, staged.blob, sizeof(staged.blob)), 0);
    images = fdt_add_subnode(fit, 0, "images");
    ck_assert_int_ge(images, 0);
    if (variant == PLAIN || variant == ATF_TOO_BIG) {
        add_image(fit, images, "kernel-1", "kernel data", 11, app, "none");
        if (variant == ATF_TOO_BIG) {
            add_image(fit, images, "atf", "123456789", 9, bl31, "none");
        }
        else {
            add_image(fit, images, "atf", "BL31", 4, bl31, "none");
        }
    }
    else {
        memcpy(kernel, kernel_gz, sizeof(kernel));
        memcpy(firmware, atf_gz, sizeof(firmware));
        if (variant == BAD_APP_CRC) {
            kernel[sizeof(kernel) - GZIP_TRAILER_SIZE] ^= 1;
        }
        if (variant == BAD_ATF_CRC) {
            firmware[sizeof(firmware) - GZIP_TRAILER_SIZE] ^= 1;
        }
        if (variant == TOO_CLOSE) {
            bl31 = output + 8;
        }
        add_image(fit, images, "kernel-1", kernel, sizeof(kernel),
            app, "gzip");
        if (variant == ATF_GZIP_TOO_BIG) {
            add_image(fit, images, "atf", kernel, sizeof(kernel),
                bl31, "gzip");
        }
        else {
            add_image(fit, images, "atf", firmware, sizeof(firmware),
                bl31, "gzip");
        }
    }
    if (variant == BAD_ENTRY) {
        int node = fdt_path_offset(fit, "/images/atf");
        uint64_t entry = cpu_to_fdt64((uintptr_t)bl31 + 4);

        ck_assert_int_ge(node, 0);
        ck_assert_int_eq(fdt_setprop(fit, node, "entry", &entry, 8), 0);
    }
    configs = fdt_add_subnode(fit, 0, "configurations");
    ck_assert_int_ge(configs, 0);
    ck_assert_int_eq(fdt_setprop(fit, configs, "default", "conf1", 6), 0);
    conf = fdt_add_subnode(fit, configs, "conf1");
    ck_assert_int_ge(conf, 0);
    ck_assert_int_eq(fdt_setprop(fit, conf, "kernel", "kernel-1", 9), 0);
    ck_assert_int_eq(fdt_setprop(fit, conf, "loadables", "atf", 4), 0);
}

#ifndef WOLFBOOT_FIT_RAMDISK_REQUIRED
START_TEST(test_el3_fit)
{
    struct versal2_fit selected;
    fdt_ctx fit;
    uint8_t *bl31 = output + 16;
    unsigned i;
    int ret;

    build_fit(&fit, _i, bl31, output);
    ck_assert_int_eq(fdt_open(&fit, staged.blob, sizeof(staged.blob)), 0);
    ret = versal2_el3_load(&fit, WOLFBOOT_ORIGIN + 0x54000, &selected);
    if (_i == PLAIN || _i == GZIP) {
        ck_assert_int_eq(ret, 0);
        if (_i == GZIP) {
            ck_assert_uint_eq(selected.app.limit, 11);
            ck_assert_uint_eq(selected.atf.limit, 4);
        }
        ck_assert_int_eq(memcmp(output, "kernel data", 11), 0);
        ck_assert_int_eq(memcmp(bl31, "BL31", 4), 0);
        ck_assert_uint_eq(output[11], 0xa5);
        ck_assert_uint_eq(bl31[4], 0xa5);
    }
    else {
        ck_assert_int_ne(ret, 0);
        if (_i == TOO_CLOSE || _i == BAD_ENTRY ||
                _i == ATF_TOO_BIG || _i == ATF_GZIP_TOO_BIG) {
            for (i = 0; i < sizeof(output); i++) {
                ck_assert_uint_eq(output[i], 0xa5);
            }
        }
        if (_i == BAD_APP_CRC) {
            ck_assert_uint_eq(bl31[0], 0xa5);
        }
        if (_i == BAD_ATF_CRC) {
            ck_assert_int_eq(memcmp(output, "kernel data", 11), 0);
        }
    }
}
END_TEST

START_TEST(test_invalid_fit)
{
    struct versal2_fit selected;
    fdt_ctx fit;
    uint8_t *bl31 = output + 16;
    uint8_t *kernel = output;
    int conf, node;

    if (_i == 0) {
        bl31 = NULL;
    }
    if (_i == 1) {
        kernel = NULL;
    }
    build_fit(&fit, PLAIN, bl31, kernel);
    conf = fdt_path_offset(&fit, "/configurations/conf1");
    ck_assert_int_ge(conf, 0);
    if (_i == 2) {
        ck_assert_int_eq(fdt_setprop(&fit, conf, "kernel", "other", 6), 0);
    }
    if (_i == 3) {
        ck_assert_int_eq(fdt_setprop(&fit, conf, "fpga", "fpga-1", 7), 0);
    }
    if (_i == 4) {
        node = fdt_path_offset(&fit, "/images/kernel-1");
        ck_assert_int_ge(node, 0);
        ck_assert_int_eq(fdt_setprop(&fit, node, "compression", "lzma", 5), 0);
    }
    ck_assert_int_ne(versal2_el3_load(&fit, WOLFBOOT_ORIGIN + 0x54000,
        &selected), 0);
    ck_assert_uint_eq(output[0], 0xa5);
    ck_assert_uint_eq(output[16], 0xa5);
}
END_TEST

START_TEST(test_multiple_gzip_members)
{
    /* Check both equal and unequal uncompressed member lengths. */
    static const uint8_t hello_gz[] = {
        0x1f,0x8b,0x08,0x00,0x00,0x00,0x00,0x00,0x02,0xff,0xcb,0x48,
        0xcd,0xc9,0xc9,0x07,0x00,0x86,0xa6,0x10,0x36,0x05,0x00,0x00,0x00
    };
    uint8_t members[sizeof(atf_gz) + sizeof(hello_gz)];
    const char *paths[] = { "/images/atf", "/images/kernel-1" };
    struct versal2_fit selected;
    fdt_ctx fit;
    int node, len = sizeof(atf_gz);

    build_fit(&fit, GZIP, output + 16, output);
    memcpy(members, atf_gz, len);
    if (_i < 2) {
        memcpy(members + len, hello_gz, sizeof(hello_gz));
        len += sizeof(hello_gz);
    }
    else {
        memcpy(members + len, atf_gz, sizeof(atf_gz));
        len += sizeof(atf_gz);
    }
    node = fdt_path_offset(&fit, paths[_i % 2]);
    ck_assert_int_ge(node, 0);
    ck_assert_int_eq(fdt_setprop(&fit, node, "data", members, len), 0);
    ck_assert_int_ne(versal2_el3_load(&fit, WOLFBOOT_ORIGIN + 0x54000,
        &selected), 0);
}
END_TEST

START_TEST(test_ramdisk_gzip_members)
{
    uint8_t members[2 * sizeof(atf_gz)];
    fdt_ctx fit;
    int images, loaded = 0;
    void *ptr;

    build_fit(&fit, PLAIN, output + 16, output);
    images = fdt_path_offset(&fit, "/images");
    ck_assert_int_ge(images, 0);
    memcpy(members, atf_gz, sizeof(atf_gz));
    memcpy(members + sizeof(atf_gz), atf_gz, sizeof(atf_gz));
    add_image(&fit, images, "ramdisk-1", members,
        (_i + 1) * sizeof(atf_gz), NULL, "gzip");
    ptr = fit_load_image_to(&fit, "ramdisk-1", output, sizeof(output),
        &loaded);
    if (_i == 0) {
        ck_assert_ptr_eq(ptr, output);
        ck_assert_int_eq(loaded, 4);
        ck_assert_int_eq(memcmp(output, "BL31", 4), 0);
    }
    else {
        ck_assert_ptr_null(ptr);
    }
}
END_TEST

START_TEST(test_short_executable)
{
    /* gzip.compress(b"app", mtime=0) */
    static const uint8_t short_gz[] = {
        0x1f,0x8b,0x08,0x00,0x00,0x00,0x00,0x00,0x02,0xff,0x4b,0x2c,
        0x28,0x00,0x00,0xcf,0x70,0x6e,0xc9,0x03,0x00,0x00,0x00
    };
    const char *paths[] = { "/images/atf", "/images/kernel-1" };
    struct versal2_fit selected;
    fdt_ctx fit;
    int node, ret;
    unsigned i;

    /* Test each image with 1, 2 or 3 raw bytes and 3 inflated bytes. */
    if (_i % 4 == 3) {
        build_fit(&fit, GZIP, output + 16, output);
    }
    else {
        build_fit(&fit, PLAIN, output + 16, output);
    }
    node = fdt_path_offset(&fit, paths[_i / 4]);
    ck_assert_int_ge(node, 0);
    if (_i % 4 == 3) {
        ck_assert_int_eq(fdt_setprop(&fit, node, "data", short_gz,
            sizeof(short_gz)), 0);
    }
    else {
        ck_assert_int_eq(fdt_setprop(&fit, node, "data", "app",
            _i % 4 + 1), 0);
    }
    ret = versal2_el3_load(&fit, WOLFBOOT_ORIGIN + 0x54000, &selected);
    ck_assert_int_ne(ret, 0);
    for (i = 0; i < sizeof(output); i++) {
        ck_assert_uint_eq(output[i], 0xa5);
    }
}
END_TEST

#endif

enum linux_fixture {
    LINUX_OK, RD_GZIP, RD_BAD_GZIP, RD_TOO_BIG,
    DT_LOAD, DT_ENTRY, DT_GZIP, DT_BAD_HEADER, DT_TOO_BIG,
    RD_OVER_APP, RD_OVER_ATF, RD_OVER_RUNTIME,
    RD_KERNEL, RD_BL31, RD_DTB, RD_WRONG_TYPE, RD_NO_TYPE, RD_MISSING,
    RD_NO_FDT, LINUX_COUNT
};

START_TEST(test_linux_layout)
{
    uint32_t tree[WOLFBOOT_DTS_MAX_SIZE / 4 + 1] = { 0 };
    uint32_t addr = cpu_to_fdt32(WOLFBOOT_LOAD_DTS_ADDRESS);
    const char *ramdisk = "ramdisk-1";
    uintptr_t rd = WOLFBOOT_LOAD_RAMDISK_ADDRESS;
    uint8_t *bl31 = output + 16;
    uint8_t *kernel = output;
    struct versal2_fit selected;
    fdt_ctx fit;
    int images, node, conf, len, ret;
    unsigned i;

    if (_i == RD_OVER_APP) {
        kernel = (uint8_t *)rd;
    }
    if (_i == RD_OVER_ATF) {
        bl31 = (uint8_t *)rd;
    }
    if (_i == RD_OVER_RUNTIME) {
        bl31 = (uint8_t *)(rd - 4);
    }
    build_fit(&fit, PLAIN, bl31, kernel);
    empty_tree(tree);
    len = fdt32_to_cpu(tree[1]);
    if (_i == DT_BAD_HEADER) {
        tree[0] = 0;
    }
    if (_i == DT_TOO_BIG) {
        len = sizeof(tree);
        tree[1] = cpu_to_fdt32(len);
    }
    images = fdt_path_offset(&fit, "/images");
    ck_assert_int_ge(images, 0);
    if (_i == RD_GZIP || _i == RD_BAD_GZIP) {
        add_image(&fit, images, "ramdisk-1", kernel_gz,
            sizeof(kernel_gz) - (_i == RD_BAD_GZIP), NULL, "gzip");
    }
    else if (_i == RD_TOO_BIG) {
        static const uint8_t oversized[WOLFBOOT_FIT_MAX_RAMDISK + 1] = { 0 };
        add_image(&fit, images, "ramdisk-1", oversized, sizeof(oversized),
            NULL, "none");
    }
    else if (_i != RD_MISSING) {
        add_image(&fit, images, "ramdisk-1", "initrd", 6, NULL, "none");
    }
    add_image(&fit, images, "fdt-1", tree, len, NULL, "none");
    node = fdt_path_offset(&fit, "/images/fdt-1");
    ck_assert_int_ge(node, 0);
    if (_i == DT_LOAD) {
        ck_assert_int_eq(fdt_setprop(&fit, node, "load", &addr, 4), 0);
    }
    if (_i == DT_ENTRY) {
        ck_assert_int_eq(fdt_setprop(&fit, node, "entry", &addr, 4), 0);
    }
    if (_i == DT_GZIP) {
        ck_assert_int_eq(fdt_setprop(&fit, node, "compression", "gzip", 5), 0);
    }
    if (_i == RD_KERNEL) {
        ramdisk = "kernel-1";
    }
    if (_i == RD_BL31) {
        ramdisk = "atf";
    }
    if (_i == RD_DTB) {
        ramdisk = "fdt-1";
    }
    if (_i != RD_NO_TYPE && _i != RD_MISSING) {
        const char *type = "ramdisk";

        if (_i == RD_WRONG_TYPE) {
            type = "kernel";
        }
        /* Give aliases a valid type to exercise the identity check. */
        node = fdt_subnode_offset(&fit, images, ramdisk);
        ck_assert_int_ge(node, 0);
        ck_assert_int_eq(fdt_setprop(&fit, node, "type", type,
            strlen(type) + 1), 0);
    }
    conf = fdt_path_offset(&fit, "/configurations/conf1");
    ck_assert_int_ge(conf, 0);
    if (_i != RD_NO_FDT) {
        ck_assert_int_eq(fdt_setprop(&fit, conf, "fdt", "fdt-1", 6), 0);
    }
    ck_assert_int_eq(fdt_setprop(&fit, conf, "ramdisk", ramdisk,
        strlen(ramdisk) + 1), 0);
    ck_assert_int_eq(fdt_open(&fit, staged.blob, sizeof(staged.blob)), 0);
    ret = versal2_el3_load(&fit, WOLFBOOT_ORIGIN + 0x54000, &selected);
    if (_i == LINUX_OK || _i == RD_GZIP) {
        fdt_ctx staged_dtb;
        int size = _i == RD_GZIP ? 11 : 6;
        ck_assert_int_eq(ret, 0);
        ck_assert_ptr_eq(selected.dtb, dtb_stage);
        ck_assert_int_eq(selected.ramdisk_size, size);
        ck_assert_int_eq(memcmp(ramdisk_stage,
            _i == RD_GZIP ? "kernel data" : "initrd", size), 0);
        ck_assert_int_eq(fdt_open(&staged_dtb, selected.dtb,
            WOLFBOOT_DTS_MAX_SIZE), 0);
        node = fdt_path_offset(&staged_dtb, "/chosen");
        ck_assert_int_ge(node, 0);
        ck_assert_uint_eq((uintptr_t)fdt_getprop_address(&staged_dtb,
            node, "linux,initrd-start"), rd);
        ck_assert_uint_eq((uintptr_t)fdt_getprop_address(&staged_dtb,
            node, "linux,initrd-end"), rd + size);
        ck_assert_int_eq(memcmp(output, "kernel data", 11), 0);
        ck_assert_int_eq(memcmp(bl31, "BL31", 4), 0);
    }
    else {
        ck_assert_int_ne(ret, 0);
        /* The executable images were staged before ramdisk decoding. */
        if (_i != RD_BAD_GZIP && _i != RD_TOO_BIG) {
            for (i = 0; i < sizeof(output); i++) {
                ck_assert_uint_eq(output[i], 0xa5);
            }
        }
    }
}
END_TEST

#ifndef WOLFBOOT_FIT_RAMDISK_REQUIRED
START_TEST(test_kernel_override)
{
    static uint8_t relocated[16] __attribute__((aligned(4)));
    struct versal2_fit selected;
    fdt_ctx fit;
    uint8_t *declared = output;
    int ret;

    if (_i >= 2) {
        declared = NULL;
    }
    build_fit(&fit, _i % 2, output + 16, declared);
    memset(relocated, 0xa5, sizeof(relocated));
    kernel_override = (uintptr_t)relocated;
    ret = versal2_el3_load(&fit, WOLFBOOT_ORIGIN + 0x54000, &selected);
    kernel_override = 0;
    ck_assert_int_eq(ret, 0);
    ck_assert_uint_eq(selected.app.load, (uintptr_t)relocated);
    ck_assert_int_eq(memcmp(relocated, "kernel data", 11), 0);
    ck_assert_uint_eq(output[0], 0xa5);
    ck_assert_int_eq(memcmp(output + 16, "BL31", 4), 0);
}
END_TEST

START_TEST(test_override_preserves_checks)
{
    struct versal2_fit selected;
    fdt_ctx fit;
    int ret;

    build_fit(&fit, GZIP, output + 16, output);
    kernel_override = (uintptr_t)output + 2;
    if (_i == 1) {
        kernel_override = (uintptr_t)output + 8;
    }
    if (_i == 2) {
        build_fit(&fit, BAD_ENTRY, output + 16, output);
        kernel_override = (uintptr_t)output;
    }
    ret = versal2_el3_load(&fit, WOLFBOOT_ORIGIN + 0x54000, &selected);
    kernel_override = 0;
    ck_assert_int_ne(ret, 0);
    ck_assert_uint_eq(output[0], 0xa5);
    ck_assert_uint_eq(output[16], 0xa5);
}
END_TEST

START_TEST(test_staged_image_bounds)
{
    struct versal2_fit selected;
    fdt_ctx fit;
    uint8_t *dest[] = {
        staged.before, staged.after, staged.header,
        staged.header + IMAGE_HEADER_SIZE - 4,
        (uint8_t *)staged.blob + sizeof(staged.blob) - 4
    };
    int ret;

    build_fit(&fit, PLAIN, dest[_i], output);
    ck_assert_int_eq(fdt_open(&fit, staged.blob, sizeof(staged.blob)), 0);
    ret = versal2_el3_load(&fit, WOLFBOOT_ORIGIN + 0x54000, &selected);
    if (_i < 2) {
        ck_assert_int_eq(ret, 0);
        ck_assert_int_eq(memcmp(dest[_i], "BL31", 4), 0);
    }
    else {
        ck_assert_int_ne(ret, 0);
        ck_assert_uint_eq(output[0], 0xa5);
    }
}
END_TEST

#endif

int main(void)
{
    Suite *s = suite_create("versal2-fit");
    TCase *tc = tcase_create("load");
    SRunner *sr;
    int failed;

#ifdef WOLFBOOT_FIT_RAMDISK_REQUIRED
    tcase_add_loop_test(tc, test_linux_layout, LINUX_OK, LINUX_COUNT);
#else
    tcase_add_loop_test(tc, test_linux_layout, LINUX_OK, RD_KERNEL);
    tcase_add_loop_test(tc, test_el3_fit, PLAIN, FIXTURE_COUNT);
    tcase_add_loop_test(tc, test_invalid_fit, 0, 5);
    tcase_add_loop_test(tc, test_multiple_gzip_members, 0, 4);
    tcase_add_loop_test(tc, test_ramdisk_gzip_members, 0, 2);
    tcase_add_loop_test(tc, test_short_executable, 0, 8);
    tcase_add_loop_test(tc, test_kernel_override, 0, 4);
    tcase_add_loop_test(tc, test_override_preserves_checks, 0, 3);
    tcase_add_loop_test(tc, test_staged_image_bounds, 0, 5);
#endif
    suite_add_tcase(s, tc);
    sr = srunner_create(s);
    srunner_run_all(sr, CK_NORMAL);
    failed = srunner_ntests_failed(sr);
    srunner_free(sr);
    return failed != 0;
}
