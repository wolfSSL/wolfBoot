/* unit-s32g2-mkimage.c
 *
 * Unit tests for the HSE options of tools/scripts/s32g2/s32g2_mkimage.py:
 * the image it writes is read back the way the Boot ROM, HSE and
 * s32g2_hse_setup() in hal/s32g2.c read it, and the option combinations it
 * must refuse are refused. The signature is replaced by a fixed block of the
 * same layout, so the test does not need the Python cryptography package.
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

#include <check.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* The same values as hal/s32g2.c and the script */
#define SD_IVT_OFFSET   0x1000U
#define APP_OFF         0x2200U
#define QSPI_DCD_OFF    0x0400U
#define SD_DCD_OFF      0x0200U
#define ENTRY           0x340A0000U
#define SRAM_BASE       0x34000000U
#define SRAM_SIZE       0x00800000U
#define HSE_FW_MAX      0x80000U
#define HSE_SIG_SIZE    136U
#define SECTOR          0x1000U
#define NOR_SIZE        0x4000000U

#define CODE_LEN        0x9000
#define FW_LEN          0x3000

static const char run_py[] =
    "import struct, sys\n"
    "sys.path.insert(0, '../scripts/s32g2')\n"
    "import s32g2_mkimage as m\n"
    "m.hse_sign = lambda key, data: b'HSES' + struct.pack('<I', len(data))"
    " + bytes(128)\n"
    "sys.exit(m.main(sys.argv))\n";

static char code_path[] = "/tmp/unit-s32g2-mkimage-code-XXXXXX";
static char fw_path[] = "/tmp/unit-s32g2-mkimage-fw-XXXXXX";
static char bad_fw_path[] = "/tmp/unit-s32g2-mkimage-badfw-XXXXXX";
static char big_fw_path[] = "/tmp/unit-s32g2-mkimage-bigfw-XXXXXX";
static char out_path[] = "/tmp/unit-s32g2-mkimage-out-XXXXXX";

static uint8_t code[CODE_LEN];
static uint8_t fw[FW_LEN];
static uint8_t *img;
static long img_len;

static uint32_t le32(uint32_t off)
{
    ck_assert_int_le((long)off + 4, img_len);
    return (uint32_t)img[off] | ((uint32_t)img[off + 1] << 8) |
        ((uint32_t)img[off + 2] << 16) | ((uint32_t)img[off + 3] << 24);
}

static void write_file(char *path, const uint8_t *data, size_t len)
{
    int fd = mkstemp(path);

    ck_assert_int_ge(fd, 0);
    ck_assert_int_eq(write(fd, data, len), (ssize_t)len);
    close(fd);
}

/* Runs the script on code_path -> out_path with the given options, NULL
 * terminated; returns its exit code and loads the image when it is 0. */
static int mkimage(const char *opt, ...)
{
    const char *argv[24];
    const char *a;
    va_list ap;
    int n = 0, st = 0, fd;
    pid_t pid;
    struct stat sb;

    argv[n++] = "python3";
    argv[n++] = "-I";
    argv[n++] = "-c";
    argv[n++] = run_py;
    argv[n++] = code_path;
    argv[n++] = out_path;
    va_start(ap, opt);
    for (a = opt; a != NULL && n < 23; a = va_arg(ap, const char *))
        argv[n++] = a;
    va_end(ap);
    argv[n] = NULL;

    unlink(out_path);
    fflush(stdout);
    fflush(stderr);
    pid = fork();
    ck_assert_int_ge(pid, 0);
    if (pid == 0) {
        fd = open("/dev/null", O_WRONLY);
        if (fd >= 0) {
            dup2(fd, 1);
            dup2(fd, 2);
        }
        execvp("python3", (char * const *)argv);
        _exit(127);
    }
    waitpid(pid, &st, 0);
    ck_assert(WIFEXITED(st));
    free(img);
    img = NULL;
    img_len = 0;
    if (WEXITSTATUS(st) == 0) {
        fd = open(out_path, O_RDONLY);
        ck_assert_int_ge(fd, 0);
        ck_assert_int_eq(fstat(fd, &sb), 0);
        img_len = (long)sb.st_size;
        img = malloc((size_t)img_len);
        ck_assert_ptr_nonnull(img);
        ck_assert_int_eq(read(fd, img, (size_t)img_len), img_len);
        close(fd);
    }
    return WEXITSTATUS(st);
}

/* What s32g2_hse_setup() derives from the application header */
struct layout {
    uint32_t base, app, src, size, ram_start, entry, tag, fw;
};

static void read_layout(uint32_t base, struct layout *l)
{
    ck_assert_ptr_nonnull(img);
    ck_assert_uint_eq(img[0], 0xD1);
    l->base = base;
    l->app = le32(0x20);
    l->fw = le32(0x18);
    ck_assert_uint_eq(l->app, base + APP_OFF);
    ck_assert_uint_eq(img[l->app - base], 0xD5);
    l->ram_start = le32(l->app - base + 4);
    l->entry = le32(l->app - base + 8);
    l->size = le32(l->app - base + 12);
    l->src = l->app + 0x40;
    l->tag = (l->src + l->size + 15U) & ~15U;
}

static void setup(void)
{
    uint8_t bad[FW_LEN];
    uint8_t *big;
    int i, fd;

    for (i = 0; i < CODE_LEN; i++)
        code[i] = (uint8_t)(i * 7 + 1);
    for (i = 0; i < FW_LEN; i++)
        fw[i] = (uint8_t)(i * 13 + 5);
    fw[0] = 0xD4;
    memcpy(bad, fw, sizeof(bad));
    bad[0] = 0x00;
    big = calloc(1, HSE_FW_MAX + 1);
    ck_assert_ptr_nonnull(big);
    big[0] = 0xD4;
    write_file(code_path, code, sizeof(code));
    write_file(fw_path, fw, sizeof(fw));
    write_file(bad_fw_path, bad, sizeof(bad));
    write_file(big_fw_path, big, HSE_FW_MAX + 1);
    free(big);
    fd = mkstemp(out_path);
    ck_assert_int_ge(fd, 0);
    close(fd);
}

static void teardown(void)
{
    unlink(code_path);
    unlink(fw_path);
    unlink(bad_fw_path);
    unlink(big_fw_path);
    unlink(out_path);
    free(img);
    img = NULL;
    strcpy(code_path, "/tmp/unit-s32g2-mkimage-code-XXXXXX");
    strcpy(fw_path, "/tmp/unit-s32g2-mkimage-fw-XXXXXX");
    strcpy(bad_fw_path, "/tmp/unit-s32g2-mkimage-badfw-XXXXXX");
    strcpy(big_fw_path, "/tmp/unit-s32g2-mkimage-bigfw-XXXXXX");
    strcpy(out_path, "/tmp/unit-s32g2-mkimage-out-XXXXXX");
}

/* A NOR image for secure boot: everything HSE and the provisioning step
 * read is where they look for it. */
START_TEST(test_qspi_secure_boot_layout)
{
    struct layout l;
    static const uint8_t gpdo25[4] = { 0x40, 0x09, 0xD3, 0x1A };
    uint32_t dcd, i;
    int found = 0;

    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sign",
        "unused.pem", "--hse-sysimg", "0xC0000", "--hse-efuse",
        "--hse-boot-seq", NULL), 0);
    read_layout(0, &l);

    /* code: in SRAM, entry inside it, where the ROM copies from */
    ck_assert_uint_eq(l.entry, ENTRY);
    ck_assert_uint_ge(l.ram_start, SRAM_BASE);
    ck_assert_uint_le(l.ram_start + l.size, SRAM_BASE + SRAM_SIZE);
    ck_assert_uint_lt(l.entry - l.ram_start, l.size);
    ck_assert_mem_eq(img + l.src + (l.entry - l.ram_start), code, CODE_LEN);

    /* signature block where s32g2_hse_setup() looks, over the copied bytes */
    ck_assert_mem_eq(img + l.tag, "HSES", 4);
    ck_assert_uint_eq(le32(l.tag + 4), l.size);

    /* HSE firmware: 4 KB aligned behind the signature block, the last thing */
    ck_assert_uint_eq(l.fw % SECTOR, 0);
    ck_assert_uint_ge(l.fw, l.tag + HSE_SIG_SIZE);
    ck_assert_mem_eq(img + l.fw, fw, FW_LEN);
    ck_assert_int_eq(img_len, (long)(l.fw + FW_LEN));

    /* secure boot bit, system image on the NOR at 0xC0000 */
    ck_assert_uint_eq(le32(0x28), 1 | 8);
    ck_assert_uint_eq(le32(0x34), 0xC0000);
    ck_assert_uint_eq(le32(0x3C), 0);
    ck_assert_uint_eq(le32(0x40), 0x1000);

    /* DCD switches the fuse supply on through GPDO25 */
    dcd = le32(0x10);
    ck_assert_uint_eq(dcd, QSPI_DCD_OFF);
    ck_assert_uint_eq(img[dcd], 0xD2);
    for (i = dcd; i + 4 <= dcd + 0x1C; i++) {
        if (memcmp(img + i, gpdo25, 4) == 0)
            found = 1;
    }
    ck_assert_int_eq(found, 1);
}
END_TEST

/* Without the HSE options nothing points at HSE. */
START_TEST(test_qspi_plain)
{
    struct layout l;

    ck_assert_int_eq(mkimage("--qspi", NULL), 0);
    read_layout(0, &l);
    ck_assert_uint_eq(l.fw, 0);
    ck_assert_uint_eq(le32(0x28), 1);
    ck_assert_uint_eq(le32(0x34), 0);
    ck_assert_uint_eq(img[le32(0x10)], 0xD2);
}
END_TEST

/* The builder takes exactly the system image offsets the firmware will store
 * at: 4 KB aligned, past the signature block and the largest HSE firmware,
 * inside the NOR. */
START_TEST(test_sysimg_lowest_offset)
{
    struct layout l;
    uint32_t low, lowest;
    char arg[32];

    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sign",
        "unused.pem", NULL), 0);
    read_layout(0, &l);
    /* the rule in s32g2_hse_setup() */
    low = l.tag + HSE_SIG_SIZE;
    if (l.fw + HSE_FW_MAX > low)
        low = l.fw + HSE_FW_MAX;
    lowest = (low + SECTOR - 1) & ~(SECTOR - 1);

    snprintf(arg, sizeof(arg), "%#x", (unsigned int)lowest);
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sign",
        "unused.pem", "--hse-sysimg", arg, NULL), 0);
    ck_assert_uint_eq(le32(0x34), lowest);
    snprintf(arg, sizeof(arg), "%#x", (unsigned int)(lowest - SECTOR));
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sign",
        "unused.pem", "--hse-sysimg", arg, NULL), 1);
    snprintf(arg, sizeof(arg), "%#x", (unsigned int)(lowest + 0x800));
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sign",
        "unused.pem", "--hse-sysimg", arg, NULL), 1);
    snprintf(arg, sizeof(arg), "%#x", (unsigned int)(NOR_SIZE - SECTOR));
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sign",
        "unused.pem", "--hse-sysimg", arg, NULL), 0);
    snprintf(arg, sizeof(arg), "%#x", (unsigned int)NOR_SIZE);
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sign",
        "unused.pem", "--hse-sysimg", arg, NULL), 1);
}
END_TEST

/* On the SD card the IVT pointers count from the card, the file starts at
 * 0x1000. */
START_TEST(test_sd_layout)
{
    struct layout l;

    ck_assert_int_eq(mkimage("--hse-fw", fw_path, "--hse-sign", "unused.pem",
        NULL), 0);
    read_layout(SD_IVT_OFFSET, &l);
    ck_assert_uint_eq(le32(0x10), SD_IVT_OFFSET + SD_DCD_OFF);
    ck_assert_mem_eq(img + (l.tag - SD_IVT_OFFSET), "HSES", 4);
    ck_assert_uint_eq((l.fw - SD_IVT_OFFSET) % SECTOR, 0);
    ck_assert_mem_eq(img + (l.fw - SD_IVT_OFFSET), fw, FW_LEN);
    ck_assert_uint_eq(le32(0x34), 0);
}
END_TEST

START_TEST(test_refused)
{
    /* usage errors */
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", NULL), 2);
    ck_assert_int_eq(mkimage("--qspi", "--hse-sign", "unused.pem", NULL), 2);
    ck_assert_int_eq(mkimage("--qspi", "--hse-sysimg", "0xC0000", NULL), 2);
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-efuse",
        NULL), 2);
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sysimg",
        "0xC0000", "--hse-boot-seq", NULL), 2);
    ck_assert_int_eq(mkimage("--hse-fw", fw_path, "--hse-sysimg", "0xC0000",
        NULL), 2);
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sysimg",
        "0", NULL), 2);
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sysimg",
        "-0x1000", NULL), 2);
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", fw_path, "--hse-sysimg",
        "zero", NULL), 2);
    /* not an HSE firmware image */
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", bad_fw_path, NULL), 1);
    ck_assert_int_eq(mkimage("--qspi", "--hse-fw", big_fw_path, NULL), 1);
}
END_TEST

Suite *wolfboot_suite(void)
{
    Suite *s = suite_create("wolfBoot-s32g2-mkimage");
    TCase *tc = tcase_create("mkimage");

    tcase_add_checked_fixture(tc, setup, teardown);
    tcase_set_timeout(tc, 60);
    tcase_add_test(tc, test_qspi_secure_boot_layout);
    tcase_add_test(tc, test_qspi_plain);
    tcase_add_test(tc, test_sysimg_lowest_offset);
    tcase_add_test(tc, test_sd_layout);
    tcase_add_test(tc, test_refused);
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
