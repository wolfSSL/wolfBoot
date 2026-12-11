/* unit-string.c
 *
 * Unit tests for string.c.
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

#define FAST_MEMCPY

#include <check.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>
#ifdef __linux__
#include <sys/mman.h>
#endif

#include "string.c"

/* the unaligned build must test the unaligned word copy */
#if defined(UNIT_STRING_UNALIGNED) && !defined(WOLFBOOT_MEMCPY_UNALIGNED)
#error "unit-string-unaligned: WOLFBOOT_MEMCPY_UNALIGNED is not defined"
#endif

static char uart_buf[256];
static size_t uart_len;

void uart_write(const char* buf, unsigned int sz)
{
    size_t i;
    for (i = 0; i < sz && uart_len + 1 < sizeof(uart_buf); i++) {
        uart_buf[uart_len++] = buf[i];
    }
    uart_buf[uart_len] = '\0';
}

static void reset_uart_buf(void)
{
    memset(uart_buf, 0, sizeof(uart_buf));
    uart_len = 0;
}

START_TEST(test_strncasecmp_n_zero)
{
    ck_assert_int_eq(strncasecmp("ABC", "abc", 0), 0);
    ck_assert_int_eq(strncasecmp("A", "B", 0), 0);
}
END_TEST

START_TEST(test_strncasecmp_n_one)
{
    ck_assert_int_eq(strncasecmp("A", "a", 1), 0);
    ck_assert_int_lt(strncasecmp("A", "b", 1), 0);
    ck_assert_int_gt(strncasecmp("b", "A", 1), 0);
}
END_TEST

START_TEST(test_strncasecmp_n_exact)
{
    ck_assert_int_eq(strncasecmp("AbC", "aBc", 3), 0);
    ck_assert_int_eq(strncasecmp("AbCd", "aBcE", 3), 0);
}
END_TEST

START_TEST(test_strncasecmp_diff_before_n)
{
    ck_assert_int_lt(strncasecmp("abc", "abd", 3), 0);
    ck_assert_int_gt(strncasecmp("abd", "abc", 3), 0);
    ck_assert_int_lt(strncasecmp("", "a", 1), 0);
    ck_assert_int_eq(strncasecmp("", "a", 0), 0);
}
END_TEST

START_TEST(test_case_insensitive_alpha_only)
{
    ck_assert_int_ne(strcasecmp("@", "`"), 0);
    ck_assert_int_ne(strcasecmp("[", "{"), 0);
    ck_assert_int_ne(strcasecmp("]", "}"), 0);
    ck_assert_int_ne(strcasecmp("!", "A"), 0);
    ck_assert_int_ne(strncasecmp("@", "`", 1), 0);
    ck_assert_int_ne(strncasecmp("!", "A", 1), 0);
    ck_assert_int_ne(strcasecmp("a@", "A`"), 0);
    ck_assert_int_ne(strncasecmp("a@", "A`", 2), 0);
}
END_TEST

START_TEST(test_strcasecmp_mixed_alnum_punct)
{
    ck_assert_int_eq(strcasecmp("Boot-123_OK!", "bOot-123_ok!"), 0);
    ck_assert_int_eq(strcasecmp("v1.2.3-rc1", "V1.2.3-RC1"), 0);
    ck_assert_int_eq(strcasecmp("A_B-C.D", "a_b-c.d"), 0);
}
END_TEST

START_TEST(test_strcasecmp_non_alpha_ordering)
{
    ck_assert_int_lt(strcasecmp("abc-1", "abc_1"), 0);
    ck_assert_int_gt(strcasecmp("abc_1", "abc-1"), 0);
    ck_assert_int_lt(strcasecmp("abc1", "abc2"), 0);
    ck_assert_int_gt(strcasecmp("abc2", "abc1"), 0);
}
END_TEST

START_TEST(test_strncasecmp_non_alpha_n_boundaries)
{
    ck_assert_int_eq(strncasecmp("Boot-123_OK!", "bOot-123_ok?", 11), 0);
    ck_assert_int_lt(strncasecmp("Boot-123_OK!", "bOot-123_ok?", 12), 0);
    ck_assert_int_gt(strncasecmp("bOot-123_ok?", "Boot-123_OK!", 12), 0);
    ck_assert_int_eq(strncasecmp("A1.B2-C3", "a1.b2-c3", 8), 0);
}
END_TEST

START_TEST(test_strcasecmp_prefix_regression)
{
    ck_assert_int_lt(strcasecmp("a", "ab"), 0);
    ck_assert_int_gt(strcasecmp("ab", "a"), 0);
    ck_assert_int_lt(strcasecmp("", "a"), 0);
    ck_assert_int_gt(strcasecmp("a", ""), 0);
}
END_TEST

START_TEST(test_strncasecmp_n_limit_regression)
{
    ck_assert_int_eq(strncasecmp("ABC", "abc", 0), 0);
    ck_assert_int_eq(strncasecmp("", "a", 0), 0);
    ck_assert_int_eq(strncasecmp("AbCd", "aBcE", 3), 0);
    ck_assert_int_lt(strncasecmp("AbCd", "aBcE", 4), 0);
}
END_TEST

START_TEST(test_strncasecmp_stop_at_null_regression)
{
    const char s1[] = { 'A', '\0', 'x', '\0' };
    const char s2[] = { 'a', '\0', 'Y', '\0' };

    ck_assert_int_eq(strncasecmp(s1, s2, 2), 0);
    ck_assert_int_eq(strncasecmp(s1, s2, 3), 0);
    ck_assert_int_eq(strncasecmp(s1, s2, 8), 0);
}
END_TEST

START_TEST(test_strncasecmp_prefix_large_n_regression)
{
    ck_assert_int_lt(strncasecmp("a", "ab", 8), 0);
    ck_assert_int_gt(strncasecmp("ab", "a", 8), 0);
    ck_assert_int_lt(strncasecmp("A", "aB", 8), 0);
}
END_TEST

START_TEST(test_strncasecmp_no_read_past_null_when_n_remaining)
{
    const char s1[] = { '\0' };
    const char s2[] = { '\0' };

    /*
     * Regression target: if implementation does not stop on '\0' when n > 1,
     * the next loop iteration reads past both 1-byte buffers.
     */
    ck_assert_int_eq(strncasecmp(s1, s2, 2), 0);
    ck_assert_int_eq(strncasecmp(s1, s2, 8), 0);
}
END_TEST

START_TEST(test_isalpha_helpers)
{
    ck_assert_int_eq(islower('a'), 1);
    ck_assert_int_eq(islower('Z'), 0);
    ck_assert_int_eq(isupper('Z'), 1);
    ck_assert_int_eq(isupper('a'), 0);
    ck_assert_int_eq(isalpha('Q'), 1);
    ck_assert_int_eq(isalpha('q'), 1);
    ck_assert_int_eq(isalpha('1'), 0);
    ck_assert_int_eq(tolower('A'), 'a');
    ck_assert_int_eq(tolower('a'), 'a');
    ck_assert_int_eq(toupper('a'), 'A');
    ck_assert_int_eq(toupper('A'), 'A');
    ck_assert_int_eq(tolower('1'), '1');
    ck_assert_int_eq(toupper('1'), '1');
}
END_TEST

START_TEST(test_memset_memcmp_memchr)
{
    uint8_t buf[8];
    uint8_t other[8];

    memset(buf, 0xAA, sizeof(buf));
    memset(other, 0xAA, sizeof(other));
    ck_assert_int_eq(memcmp(buf, other, sizeof(buf)), 0);

    other[3] = 0xAB;
    ck_assert_int_lt(memcmp(buf, other, sizeof(buf)), 0);
    ck_assert_int_eq(memcmp(buf, other, 0), 0);

    ck_assert_ptr_eq(memchr(buf, 0xAA, sizeof(buf)), &buf[0]);
    ck_assert_ptr_eq(memchr(buf, 0xAB, sizeof(buf)), NULL);
    buf[6] = 0xAA;
    ck_assert_ptr_eq(memchr(buf, 0xAA, 8), &buf[0]);
    ck_assert_ptr_eq(memchr(buf, 0xAA, 1), &buf[0]);
    ck_assert_ptr_eq(memchr(buf, 0xAA, 0), NULL);
    ck_assert_ptr_eq(memchr(buf, 0xAA, 7), &buf[0]);
}
END_TEST

START_TEST(test_strlen_strcmp)
{
    ck_assert_uint_eq(strlen(""), 0);
    ck_assert_uint_eq(strlen("abc"), 3);
    ck_assert_int_eq(strcmp("abc", "abc"), 0);
    ck_assert_int_lt(strcmp("abc", "abd"), 0);
    ck_assert_int_gt(strcmp("abe", "abd"), 0);
    ck_assert_int_lt(strcmp("", "a"), 0);
    ck_assert_int_gt(strcmp("a", ""), 0);
}
END_TEST

START_TEST(test_strcmp_prefix_termination)
{
    ck_assert_int_lt(strcmp("a", "abc"), 0);
    ck_assert_int_lt(strcmp("ab", "abc"), 0);
    ck_assert_int_gt(strcmp("abc", "ab"), 0);
    ck_assert_int_gt(strcmp("abc", "a"), 0);
    ck_assert_int_eq(strcmp("", ""), 0);
}
END_TEST

START_TEST(test_strcpy_strncpy_strcat_strncat)
{
    char buf[8];
    char dest[8];
    char short_dest[4];
    char padded[8];

    strcpy(buf, "hi");
    ck_assert_str_eq(buf, "hi");

    memset(dest, 0, sizeof(dest));
    strncpy(dest, "abc", 4);
    ck_assert_str_eq(dest, "abc");

    memset(padded, 'X', sizeof(padded));
    strncpy(padded, "abc", sizeof(padded));
    ck_assert_int_eq(padded[0], 'a');
    ck_assert_int_eq(padded[1], 'b');
    ck_assert_int_eq(padded[2], 'c');
    ck_assert_int_eq(padded[3], '\0');
    ck_assert_int_eq(padded[4], '\0');
    ck_assert_int_eq(padded[5], '\0');
    ck_assert_int_eq(padded[6], '\0');
    ck_assert_int_eq(padded[7], '\0');

    memset(short_dest, 'X', sizeof(short_dest));
    strncpy(short_dest, "abcdef", 3);
    ck_assert_int_eq(short_dest[0], 'a');
    ck_assert_int_eq(short_dest[1], 'b');
    ck_assert_int_eq(short_dest[2], 'c');
    ck_assert_int_eq(short_dest[3], 'X');

    strcpy(dest, "a");
    strcat(dest, "b");
    ck_assert_str_eq(dest, "ab");

    strcpy(dest, "a");
    strncat(dest, "bc", 3);
    ck_assert_str_eq(dest, "abc");

    strcpy(dest, "a");
    strncat(dest, "bc", 1);
    ck_assert_str_eq(dest, "ab");

    strcpy(dest, "");
    strncat(dest, "x", 2);
    ck_assert_str_eq(dest, "x");
}
END_TEST

START_TEST(test_strncmp)
{
    ck_assert_int_eq(strncmp("abc", "abc", 3), 0);
    ck_assert_int_lt(strncmp("abc", "abd", 3), 0);
    ck_assert_int_eq(strncmp("abc", "abd", 2), 0);
    ck_assert_int_eq(strncmp("abc", "abc", 0), 0);
    ck_assert_int_lt(strncmp("", "a", 1), 0);
    ck_assert_int_gt(strncmp("a", "", 1), 0);
}
END_TEST

START_TEST(test_memcpy_memmove)
{
    union {
        unsigned long align;
        unsigned char buf[32];
    } storage;
    unsigned char src[16];
    unsigned char dst[16];
    unsigned char *p = (unsigned char *)&storage.align;
    int i;

    for (i = 0; i < 16; i++) {
        src[i] = (unsigned char)i;
        dst[i] = 0;
        p[i] = (unsigned char)i;
    }

    memcpy(dst, src, 16);
    ck_assert_int_eq(memcmp(src, dst, 16), 0);

    memmove(p + 2, p, 8);
    ck_assert_int_eq(p[2], 0);
    ck_assert_int_eq(p[3], 1);

    memmove(p, p + 2, 8);
    ck_assert_int_eq(p[0], 0);
    ck_assert_int_eq(p[1], 1);

    for (i = 0; i < 24; i++) {
        p[i] = (unsigned char)i;
    }
    memmove(p + sizeof(unsigned long), p, sizeof(unsigned long) + 2);
    for (i = 0; i < (int)(sizeof(unsigned long) + 2); i++) {
        ck_assert_int_eq(p[sizeof(unsigned long) + i], i);
    }

    ck_assert_ptr_eq(memmove(p, p, 4), p);
}
END_TEST

#if defined(__linux__) && (SIZE_MAX > INT_MAX) && !defined(UNIT_TEST_COVERAGE)
START_TEST(test_memmove_large_overlap_length)
{
    size_t n = (size_t)INT_MAX + 2U;
    size_t len = n + 1U;
    unsigned char *region = mmap(NULL, len, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    ck_assert_ptr_ne(region, MAP_FAILED);

    region[0] = 0x11;
    region[1] = 0x22;
    region[n - 1] = 0x33;
    region[n] = 0x44;

    memmove(region + 1, region, n);

    ck_assert_uint_eq(region[1], 0x11);
    ck_assert_uint_eq(region[n], 0x33);

    ck_assert_int_eq(munmap(region, len), 0);
}
END_TEST
#endif

START_TEST(test_memcpy_aligned_buffers)
{
    union {
        unsigned long align;
        unsigned char buf[64];
    } storage;
    unsigned char *src = (unsigned char *)&storage.align;
    unsigned char *dst = src + 16;
    int i;

    for (i = 0; i < 32; i++) {
        src[i] = (unsigned char)(i + 1);
        dst[i] = 0;
    }

    memcpy(dst, src, 32);
    ck_assert_int_eq(memcmp(src, dst, 32), 0);
}
END_TEST

/* Every source and destination offset 0-3 against an aligned base, for
 * lengths around the 4-byte word and 16-byte block sizes, with guard bytes
 * on both sides of the destination and a source left untouched. Covers the
 * byte prologue, the 16-byte loop, the word remainder and the byte tail of
 * the FAST_MEMCPY paths (the unaligned one in unit-string-unaligned). */
#define MEMCPY_GUARD     8
#define MEMCPY_MAX_LEN   72
START_TEST(test_memcpy_offsets_lengths)
{
    union {
        unsigned long align;
        unsigned char buf[MEMCPY_MAX_LEN + 2 * MEMCPY_GUARD + 4];
    } src_mem, dst_mem;
    unsigned char ref[sizeof(src_mem.buf)];
    unsigned char *src;
    unsigned char *dst;
    unsigned char expect;
    size_t so, doff, len, i;
    void *ret;

    for (i = 0; i < sizeof(src_mem.buf); i++) {
        src_mem.buf[i] = (unsigned char)(0x5A ^ (i * 7U));
        ref[i] = src_mem.buf[i];     /* not memcpy: it is under test */
    }
    for (so = 0; so < 4; so++) {
        for (doff = 0; doff < 4; doff++) {
            for (len = 0; len <= MEMCPY_MAX_LEN; len++) {
                src = src_mem.buf + MEMCPY_GUARD + so;
                dst = dst_mem.buf + MEMCPY_GUARD + doff;
                for (i = 0; i < sizeof(dst_mem.buf); i++)
                    dst_mem.buf[i] = 0xEE;
                ret = memcpy(dst, src, len);
                ck_assert_ptr_eq(ret, dst);
                /* one assert per copy: a passing ck_assert costs a write */
                for (i = 0; i < sizeof(dst_mem.buf); i++) {
                    if (&dst_mem.buf[i] >= dst && &dst_mem.buf[i] < dst + len)
                        expect = src[&dst_mem.buf[i] - dst];
                    else
                        expect = 0xEE;
                    if (dst_mem.buf[i] != expect)
                        break;
                }
                ck_assert_msg(i == sizeof(dst_mem.buf),
                    "so %zu doff %zu len %zu: byte %zu wrong", so, doff, len,
                    i);
                ck_assert_int_eq(memcmp(src_mem.buf, ref, sizeof(ref)), 0);
            }
        }
    }
}
END_TEST

/* Overlapping moves both ways, gaps 1-17 (inside and past one 16-byte
 * block), destination offsets 0-3: a forward move (source above the
 * destination) goes through memcpy and its word loops. The whole buffer is
 * compared, so bytes outside the destination must not change. */
#define MEMMOVE_MAX_GAP  17
START_TEST(test_memmove_overlap_offsets)
{
    union {
        unsigned long align;
        unsigned char buf[MEMCPY_MAX_LEN + MEMMOVE_MAX_GAP +
            2 * MEMCPY_GUARD + 4];
    } mem;
    unsigned char ref[sizeof(mem.buf)];
    unsigned char tmp[MEMCPY_MAX_LEN];
    unsigned char *src;
    unsigned char *dst;
    size_t fwd, gap, doff, len, i, so, dof;
    void *ret;

    for (fwd = 0; fwd < 2; fwd++) {
        for (gap = 1; gap <= MEMMOVE_MAX_GAP; gap++) {
            for (doff = 0; doff < 4; doff++) {
                for (len = 0; len <= MEMCPY_MAX_LEN; len++) {
                    so = MEMCPY_GUARD + doff + ((fwd != 0) ? gap : 0);
                    dof = MEMCPY_GUARD + doff + ((fwd != 0) ? 0 : gap);
                    for (i = 0; i < sizeof(mem.buf); i++) {
                        mem.buf[i] = (unsigned char)(0x3C ^ (i * 13U));
                        ref[i] = mem.buf[i];
                    }
                    /* reference move through a separate buffer */
                    for (i = 0; i < len; i++)
                        tmp[i] = ref[so + i];
                    for (i = 0; i < len; i++)
                        ref[dof + i] = tmp[i];
                    src = mem.buf + so;
                    dst = mem.buf + dof;
                    ret = memmove(dst, src, len);
                    ck_assert_ptr_eq(ret, dst);
                    /* one assert per move: a passing ck_assert costs a
                     * write */
                    i = 0;
                    while (i < sizeof(mem.buf) && mem.buf[i] == ref[i])
                        i++;
                    ck_assert_msg(i == sizeof(mem.buf),
                        "fwd %zu gap %zu doff %zu len %zu: byte %zu wrong",
                        fwd, gap, doff, len, i);
                }
            }
        }
    }
}
END_TEST

START_TEST(test_write_num_basic)
{
    reset_uart_buf();
    write_num(0, 10, 0, 0, 1);
    ck_assert_str_eq(uart_buf, "0");

    reset_uart_buf();
    write_num(255, 16, 0, 0, 0);
    ck_assert_str_eq(uart_buf, "FF");

    reset_uart_buf();
    write_num(-5, 10, 0, 0, 1);
    ck_assert_str_eq(uart_buf, "-5");

    reset_uart_buf();
    write_num(7, 10, 1, 4, 1);
    ck_assert_str_eq(uart_buf, "0007");

    reset_uart_buf();
    write_num(1, 10, 1, 2, 1);
    ck_assert_str_eq(uart_buf, "01");

    reset_uart_buf();
    write_num(0x1234, 16, 1, 6, 0);
    ck_assert_str_eq(uart_buf, "001234");

    reset_uart_buf();
    write_num(1, 10, 1, 64, 1);
    ck_assert_int_eq(uart_buf[0], '0');
}
END_TEST

START_TEST(test_log_printf_formats)
{
    reset_uart_buf();
    log_printf("X=%u Y=%d Z=%x W=%X %% %s %c", 5U, -3, 0x2a, 0x2a, "ok", '!');
    ck_assert_str_eq(uart_buf, "X=5 Y=-3 Z=2A W=2A % ok !");

    reset_uart_buf();
    log_printf("%04u", 12U);
    ck_assert_str_eq(uart_buf, "0012");

    reset_uart_buf();
    log_printf("%p", (void*)(uintptr_t)0x10);
    ck_assert_str_eq(uart_buf, "0x10");

    reset_uart_buf();
    log_printf("A%08uB", 12U);
    ck_assert_str_eq(uart_buf, "A00000012B");

    reset_uart_buf();
    log_printf("%12u", 3U);
    ck_assert_str_eq(uart_buf, "3");

    reset_uart_buf();
    log_printf("%lu", (unsigned long)7);
    ck_assert_str_eq(uart_buf, "7");

    reset_uart_buf();
    log_printf("%zu", (size_t)9);
    ck_assert_str_eq(uart_buf, "9");

    reset_uart_buf();
    log_printf("bad%qend");
    ck_assert_str_eq(uart_buf, "badend");

    reset_uart_buf();
    log_printf("%i", -1);
    ck_assert_str_eq(uart_buf, "-1");

    /* %u must print the full unsigned range, not the signed interpretation:
     * values >= 2^31 used to come out negative. */
    reset_uart_buf();
    log_printf("%u", 0x80000000u);
    ck_assert_str_eq(uart_buf, "2147483648");

    reset_uart_buf();
    log_printf("%u", 0xFFFFFFFFu);
    ck_assert_str_eq(uart_buf, "4294967295");

    reset_uart_buf();
    log_printf("%010u", 0xFFFFFFFFu);
    ck_assert_str_eq(uart_buf, "4294967295");
}
END_TEST

/* F-11030: %ld/%lu/%zd/%zu/%lx/%p must consume the full-width
 * argument, not int (truncation on 64-bit hosts). */
START_TEST(test_log_printf_64bit_args)
{
    reset_uart_buf();
    log_printf("%ld", (long)1234567890123LL);
    ck_assert_str_eq(uart_buf, "1234567890123");

    reset_uart_buf();
    log_printf("%lu", (unsigned long)18446744073709551615ULL);
    ck_assert_str_eq(uart_buf, "18446744073709551615");

    reset_uart_buf();
    log_printf("%zu", (size_t)4294967296ULL);
    ck_assert_str_eq(uart_buf, "4294967296");

    reset_uart_buf();
    log_printf("%p", (void*)(uintptr_t)0x1234567890ULL);
    ck_assert_str_eq(uart_buf, "0x1234567890");

    reset_uart_buf();
    log_printf("%lx", (unsigned long)0xABCDEF0123ULL);
    ck_assert_str_eq(uart_buf, "ABCDEF0123");

    reset_uart_buf();
    log_printf("%ld", (long)-1234567890123LL);
    ck_assert_str_eq(uart_buf, "-1234567890123");

    reset_uart_buf();
    log_printf("%lld", (long long)-1234567890123LL);
    ck_assert_str_eq(uart_buf, "-1234567890123");

    reset_uart_buf();
    log_printf("%d", 42);
    ck_assert_str_eq(uart_buf, "42");
}
END_TEST

/* F-11048: a negative '*' width must not reach the zero-pad memset
 * as a huge size_t. */
START_TEST(test_log_printf_negative_star_width)
{
    reset_uart_buf();
    log_printf("%0*x", -3, 0x2a);
    /* clamped to 0 -> default 8-digit zero pad */
    ck_assert_str_eq(uart_buf, "0000002A");

    reset_uart_buf();
    log_printf("%0*llu", -1, 0x123ULL);
    ck_assert_str_eq(uart_buf, "00000291");
}
END_TEST

START_TEST(test_log_snprintf)
{
    char buf[32];
    int ret;

    ret = log_snprintf(buf, sizeof(buf), "wolfCrypt v%d.%d.%d%s", 7, 0, 0,
        "-x86");
    ck_assert_str_eq(buf, "wolfCrypt v7.0.0-x86");
    ck_assert_int_eq(ret, 20);

    ret = log_snprintf(buf, sizeof(buf), "%u %d %x %c %% %04u", 5U, -3, 0x2a,
        '!', 12U);
    ck_assert_str_eq(buf, "5 -3 2A ! % 0012");
    ck_assert_int_eq(ret, 16);

    /* truncation keeps the NUL and returns the untruncated length */
    memset(buf, 'Z', sizeof(buf));
    ret = log_snprintf(buf, 6, "%s", "truncated");
    ck_assert_str_eq(buf, "trunc");
    ck_assert_int_eq(ret, 9);
    ck_assert_int_eq(buf[6], 'Z');

    memset(buf, 'Z', sizeof(buf));
    ret = log_snprintf(buf, 1, "%d", 123);
    ck_assert_int_eq(buf[0], '\0');
    ck_assert_int_eq(buf[1], 'Z');
    ck_assert_int_eq(ret, 3);

    /* a zero length writes nothing */
    ret = log_snprintf(NULL, 0, "%s", "abc");
    ck_assert_int_eq(ret, 3);

    /* nothing reaches the console */
    reset_uart_buf();
    log_snprintf(buf, sizeof(buf), "quiet");
    ck_assert_str_eq(uart_buf, "");
}
END_TEST

Suite *string_suite(void)
{
    Suite *s = suite_create("String");
    TCase *tcase_strncasecmp = tcase_create("strncasecmp");
    TCase *tcase_misc = tcase_create("misc");

    tcase_add_test(tcase_strncasecmp, test_strncasecmp_n_zero);
    tcase_add_test(tcase_strncasecmp, test_strncasecmp_n_one);
    tcase_add_test(tcase_strncasecmp, test_strncasecmp_n_exact);
    tcase_add_test(tcase_strncasecmp, test_strncasecmp_diff_before_n);
    tcase_add_test(tcase_strncasecmp, test_case_insensitive_alpha_only);
    tcase_add_test(tcase_strncasecmp, test_strcasecmp_mixed_alnum_punct);
    tcase_add_test(tcase_strncasecmp, test_strcasecmp_non_alpha_ordering);
    tcase_add_test(tcase_strncasecmp, test_strncasecmp_non_alpha_n_boundaries);
    tcase_add_test(tcase_strncasecmp, test_strcasecmp_prefix_regression);
    tcase_add_test(tcase_strncasecmp, test_strncasecmp_n_limit_regression);
    tcase_add_test(tcase_strncasecmp, test_strncasecmp_stop_at_null_regression);
    tcase_add_test(tcase_strncasecmp, test_strncasecmp_prefix_large_n_regression);
    tcase_add_test(tcase_strncasecmp, test_strncasecmp_no_read_past_null_when_n_remaining);
    tcase_add_test(tcase_misc, test_isalpha_helpers);
    tcase_add_test(tcase_misc, test_memset_memcmp_memchr);
    tcase_add_test(tcase_misc, test_strlen_strcmp);
    tcase_add_test(tcase_misc, test_strcmp_prefix_termination);
    tcase_add_test(tcase_misc, test_strcpy_strncpy_strcat_strncat);
    tcase_add_test(tcase_misc, test_strncmp);
    tcase_add_test(tcase_misc, test_memcpy_memmove);
#if defined(__linux__) && (SIZE_MAX > INT_MAX)
#if !defined(UNIT_TEST_COVERAGE)
    tcase_add_test(tcase_misc, test_memmove_large_overlap_length);
#endif
#endif
    tcase_add_test(tcase_misc, test_memcpy_aligned_buffers);
    tcase_add_test(tcase_misc, test_memcpy_offsets_lengths);
    tcase_add_test(tcase_misc, test_memmove_overlap_offsets);
    tcase_add_test(tcase_misc, test_write_num_basic);
    tcase_add_test(tcase_misc, test_log_printf_formats);
    tcase_add_test(tcase_misc, test_log_printf_64bit_args);
    tcase_add_test(tcase_misc, test_log_printf_negative_star_width);
    tcase_add_test(tcase_misc, test_log_snprintf);

    suite_add_tcase(s, tcase_strncasecmp);
    suite_add_tcase(s, tcase_misc);

    return s;
}

int main(void)
{
    int fails;
    Suite *s = string_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);

    return fails;
}
