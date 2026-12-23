/* string.h
 *
 * Implementations of standard library functions to eliminate external dependencies.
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

#ifdef __APPLE__
#define _FORTIFY_SOURCE 0
#endif

/* Enable %llu/%llx support only on platforms where the 64-bit divide
 * is either native (64-bit CPUs) or backed by linked libgcc helpers
 * (PPC32 toolchain). The auto-enable deliberately excludes 32-bit
 * bare-metal targets (Cortex-M, x86 stage1) -- those would link-fail
 * on __aeabi_uldivmod / __udivmoddi4 because they don't pull in libgcc.
 * Such targets can still opt-in by defining PRINTF_LONG_LONG manually. */
#if !defined(PRINTF_LONG_LONG) && ( \
    defined(__alpha__) || defined(__ia64__) || defined(_ARCH_PPC64) || \
    defined(__x86_64__) || defined(_M_X64) || \
    defined(__aarch64__) || defined(_M_ARM64) || \
    defined(__sparc64__) || defined(__s390x__) || \
    defined(__ppc64__) || defined(__powerpc64__) || defined(__PPC__) || \
    (defined(__riscv_xlen) && (__riscv_xlen == 64)))
    #define PRINTF_LONG_LONG
#endif

#include <stddef.h>
#include <stdint.h>
#if !defined(TARGET_library) && defined(__STDC_HOSTED__) && __STDC_HOSTED__ \
    && !defined(__CCRX__)
#include <string.h>
#else
size_t strlen(const char *s); /* forward declaration */
#endif

#if defined(DEBUG_UART) || defined(DEBUG_RTT)
    #include "printf.h"
    #ifdef PRINTF_ENABLED
    #include <stdarg.h>
    #endif
#endif
#ifdef WOLFBOOT_SNPRINTF
    #include <stdarg.h>
#endif

#if !defined(__IAR_SYSTEMS_ICC__) && !defined(TARGET_X86_64_EFI) && \
    !defined(__CCRX__) && !defined(_RENESAS_RA_)
/* for RAMFUNCTION */
#include "image.h"
#endif

/* allow using built-in libc if WOLFBOOT_USE_STDLIBC is defined */
#ifndef WOLFBOOT_USE_STDLIBC
#if !(defined(BUILD_LOADER_STAGE1) && defined(ARCH_PPC)) || \
    (defined(PRINTF_ENABLED) && (defined(DEBUG_UART) || defined(DEBUG_RTT))) \
    || defined(TARGET_same51)

int islower(int c)
{
    return (c >= 'a' && c <= 'z');
}

int isupper(int c)
{
    return (c >= 'A' && c <= 'Z');
}

int tolower(int c)
{
    return isupper(c) ? c - 'A' + 'a' : c;
}

int toupper(int c)
{
    return islower(c) ? c - 'a' + 'A' : c;
}

int isalpha(int c)
{
    return (isupper(c) || islower(c));
}

#if !defined(__IAR_SYSTEMS_ICC__) && !defined(TARGET_X86_64_EFI)
void *memset(void *s, int c, size_t n)
{
    unsigned char *d = (unsigned char *)s;
    unsigned char uc = (unsigned char)c;

#ifdef FAST_MEMCPY
    /* Write bytes until the pointer is 4-byte aligned */
    while (n > 0 && ((uintptr_t)d & 3U)) {
        *d++ = uc;
        n--;
    }

    if (n >= 4) {
        uint32_t w = ((uint32_t)uc) | ((uint32_t)uc << 8) |
                     ((uint32_t)uc << 16) | ((uint32_t)uc << 24);
        volatile uint32_t *dw = (volatile uint32_t *)d;
        while (n >= 4) {
            *dw++ = w;
            n -= 4;
        }
        d = (unsigned char *)dw;
    }
#endif /* FAST_MEMCPY */

    while (n--) {
        *d++ = uc;
    }

    return s;
}
#endif /* IAR */

char *strcat(char *dest, const char *src)
{
    size_t i = 0;
    size_t j = strlen(dest);
    size_t src_len = strlen(src);

    for (i = 0; i < src_len; i++) {
        dest[j++] = src[i];
    }
    dest[j] = '\0';

    return dest;
}

int strcmp(const char *s1, const char *s2)
{
    while (*s1 && *s2) {
        int c1 = ((unsigned char)*s1++);
        int c2 = ((unsigned char)*s2++);
        if (c1 != c2)
            return c1 - c2;
    }

    return ((unsigned char)*s1) - ((unsigned char)*s2);
}

int strcasecmp(const char *s1, const char *s2)
{
    while (*s1 && *s2) {
        int c1 = tolower((unsigned char)*s1++);
        int c2 = tolower((unsigned char)*s2++);
        if (c1 != c2)
            return c1 - c2;
    }
    return tolower((unsigned char)*s1) - tolower((unsigned char)*s2);
}

int strncasecmp(const char *s1, const char *s2, size_t n)
{
    if (n == 0)
        return 0;

    while (n--) {
        int c1 = tolower((unsigned char)*s1++);
        int c2 = tolower((unsigned char)*s2++);
        if (c1 != c2)
            return c1 - c2;
        if (c1 == '\0')
            return 0;
    }
    return 0;
}

char *strncat(char *dest, const char *src, size_t n)
{
    size_t i;
    size_t j = strlen(dest);

    for (i = 0; i < n && src[i] != '\0'; i++) {
        dest[j + i] = src[i];
    }
    dest[j + i] = '\0';

    return dest;
}

int strncmp(const char *s1, const char *s2, size_t n)
{
    int diff = 0;

    while (n > 0) {
        diff = (unsigned char)*s1 - (unsigned char)*s2;
        if (diff || !*s1)
            break;
        s1++;
        s2++;
        n--;
    }

    return diff;
}

char *strncpy(char *dst, const char *src, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        dst[i] = src[i];
        if (src[i] == '\0')
            break;
    }

    while (++i < n) {
        dst[i] = '\0';
    }

    return dst;
}

char *strcpy(char *dst, const char *src)
{
   size_t i = 0;

    while (1) {
        dst[i] = src[i];
        if (src[i] == '\0')
            break;
        i++;
    }

    return dst;
}

int memcmp(const void *_s1, const void *_s2, size_t n)
{
    int diff = 0;
    const unsigned char *s1 = (const unsigned char *)_s1;
    const unsigned char *s2 = (const unsigned char *)_s2;

    while (!diff && n) {
        diff = (int)*s1 - (int)*s2;
        s1++;
        s2++;
        n--;
    }

    return diff;
}

/* A C23 <string.h> defines memchr as a macro that keeps the constness of
 * its argument; this is the function itself. */
#ifdef memchr
#undef memchr
#endif
void* memchr(void const *s, int c_in, size_t n)
{
    unsigned char c = (unsigned char)c_in;
    unsigned char *char_ptr = (unsigned char*)s;
    for (; n > 0; --n, ++char_ptr) {
        if (*char_ptr == c) {
            return (void*)char_ptr;
        }
    }
    return NULL;
}
#endif /* !(BUILD_LOADER_STAGE1 && ARCH_PPC) || (PRINTF_ENABLED && (DEBUG_UART || DEBUG_RTT)) || TARGET_same51 */

#if !(defined(BUILD_LOADER_STAGE1) && defined(ARCH_PPC)) || defined(DEBUG_UART) || defined(DEBUG_RTT)
size_t strlen(const char *s)
{
    size_t i = 0;

    while (s[i] != 0)
        i++;

    return i;
}
#endif

#if  !defined(__IAR_SYSTEMS_ICC__) && !defined(TARGET_X86_64_EFI)
/* some of the hal_flash_ functions need this during updates */
#ifdef __CCRX__
 #define RAMFUNCTION
 #pragma section FRAM
#endif
#if defined(__TMS320C28XX__)
 /* On the C28x, the C-runtime device init copies the .TI.ramfunc section into
  * RAM using memcpy() at startup.  memcpy() must therefore stay in flash - if
  * it were a RAMFUNCTION it would live in the not-yet-copied .TI.ramfunc region
  * and the copy would call an uninitialized RAM address, ITRAPing on a cold
  * flash boot (a JTAG load masks this by pre-copying every section). */
 #undef  RAMFUNCTION
 #define RAMFUNCTION
#endif
/* Word copies from unaligned sources, opt-in with FAST_MEMCPY_UNALIGNED and
 * M-profile only. Its cores load words from any Normal memory address
 * (CCR.UNALIGN_TRP clear at reset); an A-profile core with the MMU off
 * faults on any unaligned access, and AArch64 defines
 * __ARM_FEATURE_UNALIGNED without -mstrict-align. Unaligned loads from
 * Device memory (peripheral registers) are not allowed either, so a port
 * that copies from peripherals with memcpy must not set it. Nor may its
 * linker script place one object across a memory map region boundary (an
 * unaligned access across one is UNPREDICTABLE): the loads stay inside the
 * source buffer. */
#if defined(FAST_MEMCPY) && defined(FAST_MEMCPY_UNALIGNED) && \
    defined(__GNUC__) && defined(__ARM_FEATURE_UNALIGNED) && \
    defined(__ARM_ARCH_PROFILE) && (__ARM_ARCH_PROFILE == 'M')
 #define WOLFBOOT_MEMCPY_UNALIGNED
#endif
#ifdef WOLFBOOT_MEMCPY_UNALIGNED
/* A 32-bit word at any address. aligned(1) lets the compiler emit a plain
 * (unaligned) word access; may_alias lets it alias the byte buffers. */
typedef uint32_t __attribute__((aligned(1), may_alias)) wb_u32_unaligned;
/* An aligned 32-bit word that may alias the byte buffers */
typedef uint32_t __attribute__((may_alias)) wb_u32_alias;
#endif
void RAMFUNCTION *memcpy(void *dst, const void *src, size_t n)
{
    size_t i;
    const char *s = (const char *)src;
    char *d = (char *)dst;
#ifdef WOLFBOOT_MEMCPY_UNALIGNED
    const wb_u32_unaligned *sw;
    wb_u32_alias *dw;
    uint32_t w0, w1, w2, w3;
    size_t blocks;
#endif

#ifdef WOLFBOOT_MEMCPY_UNALIGNED
    /* The core loads words from any address, so the source alignment does
     * not matter: align the destination, then copy words. Network stacks
     * copy payloads at 2 mod 4 offsets, which the aligned-only path below
     * never speeds up. Normal memory only, as for any word access. */
    if (n >= 2 * sizeof(uint32_t)) {
        while (((size_t)d & (sizeof(uint32_t) - 1)) != 0) {
            *d++ = *s++;
            n--;
        }
        sw = (const wb_u32_unaligned *)s;
        dw = (wb_u32_alias *)d;
        /* 16 bytes per pass with post-incremented pointers */
        for (blocks = n / (4 * sizeof(uint32_t)); blocks > 0; blocks--) {
            w0 = *sw++;
            w1 = *sw++;
            w2 = *sw++;
            w3 = *sw++;
            *dw++ = w0;
            *dw++ = w1;
            *dw++ = w2;
            *dw++ = w3;
        }
        n %= 4 * sizeof(uint32_t);
        for (blocks = n / sizeof(uint32_t); blocks > 0; blocks--) {
            *dw++ = *sw++;
        }
        n %= sizeof(uint32_t);
        s = (const char *)sw;
        d = (char *)dw;
    }
#elif defined(FAST_MEMCPY)
    /* is 32-bit aligned pointer */
    if (((size_t)dst & (sizeof(unsigned long)-1)) == 0 &&
        ((size_t)src & (sizeof(unsigned long)-1)) == 0)
    {
        while (n >= sizeof(unsigned long)) {
            *(unsigned long*)d = *(unsigned long*)s;
            d += sizeof(unsigned long);
            s += sizeof(unsigned long);
            n -= sizeof(unsigned long);
        }
    }
#endif
    for (i = 0; i < n; i++) {
        d[i] = s[i];
    }

    return dst;
}
#ifdef __CCRX__
 #pragma section
#endif
#endif /* IAR */

#if !defined(__IAR_SYSTEMS_ICC__) && !defined(TARGET_X86_64_EFI) && \
    !defined(__CCRX__)
void *memmove(void *dst, const void *src, size_t n)
{
    size_t i;
    if (dst == src)
        return dst;
    if (src < dst)  {
        const char *s = (const char *)src;
        char *d = (char *)dst;
        size_t aligned_n = 0;
#ifdef FAST_MEMCPY
        if (((size_t)dst & (sizeof(unsigned long)-1)) == 0 &&
            ((size_t)src & (sizeof(unsigned long)-1)) == 0)
        {
            aligned_n = n & ~(sizeof(unsigned long) - 1);
        }
#endif
        for (i = n; i > aligned_n; i--) {
            d[i - 1] = s[i - 1];
        }
#ifdef FAST_MEMCPY
        while (aligned_n > 0) {
            aligned_n -= sizeof(unsigned long);
            *(unsigned long*)(d + aligned_n) =
                *(const unsigned long*)(s + aligned_n);
        }
#endif
        return dst;
    } else {
        return memcpy(dst, src, n);
    }
}
#endif /* !IAR && !X86_64_EFI && !__CCRX__ */

#if defined(__ARM_EABI__) && !defined(__IAR_SYSTEMS_ICC__)
/* ARM EABI helpers the compiler may call instead of the plain names.
 * Provided here so libc archive members (which define both the helper and
 * the plain name, e.g. picolibc's memcpy.S.o) are never pulled in and
 * cannot collide with the definitions above. */
void RAMFUNCTION __aeabi_memcpy(void *dst, const void *src, size_t n)
{
    memcpy(dst, src, n);
}
void RAMFUNCTION __aeabi_memcpy4(void *dst, const void *src, size_t n)
{
    memcpy(dst, src, n);
}
void RAMFUNCTION __aeabi_memcpy8(void *dst, const void *src, size_t n)
{
    memcpy(dst, src, n);
}
void __aeabi_memmove(void *dst, const void *src, size_t n)
{
    memmove(dst, src, n);
}
/* note: __aeabi_memset argument order is (dst, n, c) */
void __aeabi_memset(void *dst, size_t n, int c)
{
    memset(dst, c, n);
}
void __aeabi_memset4(void *dst, size_t n, int c)
{
    memset(dst, c, n);
}
void __aeabi_memset8(void *dst, size_t n, int c)
{
    memset(dst, c, n);
}
void __aeabi_memclr(void *dst, size_t n)
{
    memset(dst, 0, n);
}
void __aeabi_memclr4(void *dst, size_t n)
{
    memset(dst, 0, n);
}
void __aeabi_memclr8(void *dst, size_t n)
{
    memset(dst, 0, n);
}
#endif /* __ARM_EABI__ && !IAR */
#endif /* WOLFBOOT_USE_STDLIBC */

#ifdef PRINTF_ENABLED
#   if defined(DEBUG_UART)
#       define write_str(buf, sz) uart_write(buf, sz)
#   elif defined(DEBUG_RTT)
#       include "RTT/SEGGER_RTT.h"
#       define write_str(buf, sz) SEGGER_RTT_Write(0, buf, sz)
#   endif
/* fail build when neither uart or rtt are defined */
#endif

#if (defined(PRINTF_ENABLED) && (defined(DEBUG_UART) || defined(DEBUG_RTT))) \
    || defined(WOLFBOOT_SNPRINTF)
/* The formatter writes through this callback: the console or a buffer */
typedef void (*log_write_cb)(void *ctx, const char *buf, int sz);

/* Shared digit table -- avoids duplicating the literal in each width's
 * formatting loop. */
static const char write_num_digits[] = "0123456789ABCDEF";

/* Shared tail for both widths: applies zeropad spacing, slides the digit
 * run into place, and emits to UART. Caller has filled digits at the
 * tail of `buf` and counted them in `sz`; `i` is the prefix length
 * (sign character only). */
static void write_num_emit(log_write_cb out, void *ctx, char *buf,
    int bufsize, int i, int sz, int zeropad, int maxdigits)
{
    if (zeropad && sz < maxdigits) {
        i += maxdigits - sz;
    }
    memmove(&buf[i], &buf[bufsize - sz], sz);
    out(ctx, buf, i + sz);
}

static void write_num_out(log_write_cb out, void *ctx, int num, int base,
    int zeropad, int maxdigits, int is_signed)
{
    int i = 0, sz = 0;
    /* Sized for decimal (3 chars/byte) plus sign -- wider than hex. */
    char buf[sizeof(unsigned int) * 3 + 2];
    unsigned int val = (unsigned int)num;
    if (maxdigits == 0)
        maxdigits = 8;
    memset(buf, 0, sizeof(buf));
    if (base == 10 && is_signed && num < 0) {
        buf[i++] = '-';
        /* Negate in unsigned space so INT_MIN does not overflow. */
        val = 0U - (unsigned int)num;
    }
    /* Clamp after reserving the sign slot so zero-pad can't run past buf. */
    if (maxdigits > (int)sizeof(buf) - i)
        maxdigits = (int)sizeof(buf) - i;
    if (zeropad) {
        memset(&buf[i], '0', maxdigits);
    }
    /* 32-bit divide: stays out of libgcc 64-bit helpers, which aren't
     * linked into freestanding stage1 / Cortex-M builds. */
    do {
        buf[sizeof(buf) - sz - 1] = write_num_digits[(val % (unsigned)base)];
        sz++;
        val /= (unsigned)base;
    } while (val > 0U);
    write_num_emit(out, ctx, buf, sizeof(buf), i, sz, zeropad, maxdigits);
}

#ifdef PRINTF_LONG_LONG
/* 64-bit core for %llu/%lld/%llx. Pulls in libgcc 64-bit divide
 * (__udivmoddi4 / __aeabi_uldivmod) so it's only compiled when needed
 * and only called from the long-long printf paths -- never from the
 * 32-bit write_num() fast path above. */
static void write_num_ll(log_write_cb out, void *ctx,
    unsigned long long val, int is_negative, int base, int zeropad,
    int maxdigits)
{
    int i = 0, sz = 0;
    /* Sized for decimal (3 chars/byte) plus sign -- wider than hex. */
    char buf[sizeof(unsigned long long) * 3 + 2];
    if (maxdigits == 0)
        maxdigits = 8;
    memset(buf, 0, sizeof(buf));
    if (is_negative) {
        buf[i++] = '-';
    }
    /* Clamp after reserving the sign slot so zero-pad can't run past buf. */
    if (maxdigits > (int)sizeof(buf) - i)
        maxdigits = (int)sizeof(buf) - i;
    if (zeropad) {
        memset(&buf[i], '0', maxdigits);
    }
    do {
        buf[sizeof(buf) - sz - 1] = write_num_digits[(val % (unsigned)base)];
        sz++;
        val /= (unsigned)base;
    } while (val > 0ULL);
    write_num_emit(out, ctx, buf, sizeof(buf), i, sz, zeropad, maxdigits);
}
#endif /* PRINTF_LONG_LONG */

static void log_format(log_write_cb out, void *ctx, const char* fmt,
    va_list argp)
{
    char* fmtp = (char*)fmt;
    int zeropad, maxdigits, precision, leftjust, islong, iszl;
    while (fmtp != NULL && *fmtp != '\0') {
        /* print non formatting characters */
        if (*fmtp != '%') {
            out(ctx, fmtp++, 1);
            continue;
        }
        fmtp++; /* skip % */

        /* find formatters */
        zeropad = maxdigits = leftjust = islong = iszl = 0;
        precision = -1; /* -1 = not specified */
        /* check for left-justify flag */
        if (*fmtp == '-') {
            leftjust = 1;
            fmtp++;
        }
        while (*fmtp != '\0') {
            if (*fmtp == '*') {
                /* width from argument */
                maxdigits = va_arg(argp, int);
                if (maxdigits < 0) {
                    /* F-11048: a negative width would become a huge
                     * size_t in the zero-pad memset below. */
                    maxdigits = 0;
                }
                fmtp++;
            }
            else if (*fmtp >= '0' && *fmtp <= '9') {
                /* length formatter */
                if (*fmtp == '0' && maxdigits == 0) {
                    zeropad = 1;
                }
                maxdigits *= 10;
                maxdigits += (*fmtp - '0');
                fmtp++;
            }
            else if (*fmtp == '.') {
                /* precision */
                fmtp++;
                if (*fmtp == '*') {
                    precision = va_arg(argp, int);
                    fmtp++;
                } else {
                    precision = 0;
                    while (*fmtp >= '0' && *fmtp <= '9') {
                        precision = precision * 10 + (*fmtp - '0');
                        fmtp++;
                    }
                }
            }
            else if (*fmtp == 'l') {
                islong++;
                fmtp++;
            }
            else if (*fmtp == 'z') {
                /* size_t - consume as long */
                iszl = 1;
                fmtp++;
            }
            else {
                break;
            }
        }

        switch (*fmtp) {
            case '%':
                out(ctx, fmtp, 1);
                break;
            case 'u':
            case 'i':
            case 'd':
            {
            #ifdef PRINTF_LONG_LONG
                if (islong >= 2) {
                    /* %llu / %lld: full 64-bit value */
                    int is_neg = 0;
                    unsigned long long val;
                    if (*fmtp != 'u') {
                        long long sll = va_arg(argp, long long);
                        if (sll < 0) {
                            is_neg = 1;
                            /* Negate in unsigned space so LLONG_MIN
                             * does not overflow. */
                            val = 0ULL - (unsigned long long)sll;
                        }
                        else {
                            val = (unsigned long long)sll;
                        }
                    }
                    else {
                        val = va_arg(argp, unsigned long long);
                    }
                    write_num_ll(out, ctx, val, is_neg, 10, zeropad, maxdigits);
                }
                else if (islong == 1 || iszl) {
                    /* %ld / %lu / %zd / %zu: consume at the natural width of long
                     * (32-bit on PPC32 and opt-in 32-bit builds, 64-bit elsewhere)
                     * and widen to 64 bits for the printer */
                    int is_neg = 0;
                    unsigned long long val;
                    if (*fmtp != 'u') {
                        long sl = va_arg(argp, long);
                        if (sl < 0) {
                            is_neg = 1;
                            val = 0ULL - (unsigned long long)sl;
                        }
                        else {
                            val = (unsigned long long)sl;
                        }
                    }
                    else {
                        val = (unsigned long long)va_arg(argp,
                            unsigned long);
                    }
                    write_num_ll(out, ctx, val, is_neg, 10, zeropad, maxdigits);
                }
                else
            #endif
                {
                    int n;
                    if (*fmtp == 'u') {
                        n = (int)va_arg(argp, unsigned int);
                        write_num_out(out, ctx, n, 10, zeropad, maxdigits, 0);
                    }
                    else {
                        n = (int)va_arg(argp, int);
                        write_num_out(out, ctx, n, 10, zeropad, maxdigits, 1);
                    }
                }
                break;
            }
            case 'p':
                out(ctx, "0x", 2);
                /* fall through */
            case 'x':
            case 'X':
            {
            #ifdef PRINTF_LONG_LONG
                if (islong >= 2) {
                    /* %llx: full 64-bit value */
                    unsigned long long val =
                        va_arg(argp, unsigned long long);
                    write_num_ll(out, ctx, val, 0, 16, zeropad, maxdigits);
                }
                else if (islong == 1 || iszl || *fmtp == 'p') {
                    /* %lx / %zx / %p: consume at the type's natural width
                     * via va_arg, then widen to 64 bits for the printer */
                    unsigned long long val;
                    if (*fmtp == 'p') {
                        val = (unsigned long long)(uintptr_t)
                            va_arg(argp, void *);
                    }
                    else {
                        val = (unsigned long long)va_arg(argp,
                            unsigned long);
                    }
                    write_num_ll(out, ctx, val, 0, 16, zeropad, maxdigits);
                }
                else
            #endif
                {
                    int n;
                    if (*fmtp == 'p') {
                        n = (int)(uintptr_t)va_arg(argp, void *);
                    }
                    else {
                        n = (int)va_arg(argp, int);
                    }
                    write_num_out(out, ctx, n, 16, zeropad, maxdigits, 0);
                }
                break;
            }
            case 's':
            {
                char* str = (char*)va_arg(argp, char*);
                int slen = (int)strlen(str);
                if (leftjust) {
                    out(ctx, str, slen);
                    while (slen < maxdigits) {
                        out(ctx, " ", 1);
                        slen++;
                    }
                } else {
                    while (slen < maxdigits) {
                        out(ctx, " ", 1);
                        slen++;
                    }
                    out(ctx, str, (uint32_t)strlen(str));
                }
                break;
            }
            case 'c':
            {
                char c = (char)va_arg(argp, int);
                out(ctx, &c, 1);
                break;
            }
#ifdef PRINTF_FLOAT
            case 'f':
            case 'e':
            case 'g':
            {
                double val = va_arg(argp, double);
                int prec = (precision >= 0) ? precision : 3;
                int digit;
                unsigned int ipart;

                /* handle negative */
                if (val < 0.0) {
                    out(ctx, "-", 1);
                    val = -val;
                }

                /* integer part */
                ipart = (unsigned int)val;
                write_num_out(out, ctx, (int)ipart, 10, 0, 0, 0);

                /* fractional part */
                if (prec > 0) {
                    double frac = val - (double)ipart;
                    char c;
                    int i;
                    out(ctx, ".", 1);
                    for (i = 0; i < prec; i++) {
                        frac *= 10.0;
                        digit = (int)frac;
                        if (digit > 9) digit = 9;
                        c = '0' + digit;
                        out(ctx, &c, 1);
                        frac -= (double)digit;
                    }
                }
                break;
            }
#endif /* PRINTF_FLOAT */
            default:
                break;
        }
        fmtp++;
    };
}
#endif /* (PRINTF_ENABLED && (DEBUG_UART || DEBUG_RTT)) || WOLFBOOT_SNPRINTF */

#if defined(PRINTF_ENABLED) && ( defined(DEBUG_UART) || defined(DEBUG_RTT) )
static void log_write_console(void *ctx, const char *buf, int sz)
{
    (void)ctx;
    write_str(buf, sz);
}

void write_num(int num, int base, int zeropad, int maxdigits,
    int is_signed)
{
    write_num_out(log_write_console, NULL, num, base, zeropad, maxdigits,
        is_signed);
}

void log_vprintf(const char* fmt, va_list argp)
{
    log_format(log_write_console, NULL, fmt, argp);
}
void log_printf(const char* fmt, ...)
{
    va_list argp;
    va_start(argp, fmt);
    log_vprintf(fmt, argp);
    va_end(argp);
}
#endif /* PRINTF_ENABLED && ( DEBUG_UART || DEBUG_RTT ) */

#ifdef WOLFBOOT_SNPRINTF
struct log_buf {
    char *buf;
    size_t len;
    size_t pos;
};

static void log_write_buf(void *ctx, const char *buf, int sz)
{
    struct log_buf *b = (struct log_buf *)ctx;
    int i;

    for (i = 0; i < sz; i++) {
        if (b->pos + 1 < b->len)
            b->buf[b->pos] = buf[i];
        b->pos++;
    }
}

/* C99 semantics: writes at most len - 1 characters plus a NUL and returns
 * the length the full output would have had. */
int log_vsnprintf(char *buf, size_t len, const char *fmt, va_list argp)
{
    struct log_buf b;

    b.buf = buf;
    b.len = len;
    b.pos = 0;
    log_format(log_write_buf, &b, fmt, argp);
    if (len > 0)
        buf[(b.pos < len) ? b.pos : len - 1] = '\0';
    return (int)b.pos;
}

int log_snprintf(char *buf, size_t len, const char *fmt, ...)
{
    va_list argp;
    int ret;

    va_start(argp, fmt);
    ret = log_vsnprintf(buf, len, fmt, argp);
    va_end(argp);
    return ret;
}

#ifndef UNIT_TEST
/* For libraries that call snprintf (the wolfCrypt FIPS module) when no
 * libc is linked */
int vsnprintf(char *buf, size_t len, const char *fmt, va_list argp)
{
    return log_vsnprintf(buf, len, fmt, argp);
}

int snprintf(char *buf, size_t len, const char *fmt, ...)
{
    va_list argp;
    int ret;

    va_start(argp, fmt);
    ret = log_vsnprintf(buf, len, fmt, argp);
    va_end(argp);
    return ret;
}
#endif /* !UNIT_TEST */
#endif /* WOLFBOOT_SNPRINTF */
