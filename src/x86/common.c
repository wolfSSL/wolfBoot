/* common.c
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
 */
/**
 * @file common.c
 *
 * @brief Common functions and macros for wolfBoot
 *
 * This file contains common functions and macros used in wolfBoot for
 * x86 architecture. These functions include memory-mapped I/O access,
 * I/O port access, CPUID instruction, and reset control functions.
 */
#ifndef COMMON_H_
#define COMMON_H_

#include <printf.h>
#include <stdint.h>

#include <x86/common.h>
#include <x86/gdt.h>

#define barrier()   __asm__ __volatile__ ("":::"memory");

#define RESET_CONTROL_IO_PORT 0xcf9
#define RESET_CONTROL_COLD           0x0E
#define RESET_CONTROL_WARM           0x06
#define RESET_CONTROL_HARDSTARTSTATE 0x02

#define CR4_PAE_BIT (1 << 5)
#define CR0_PG_BIT (1 << 31)
#define IA32_EFER_LME (1 << 8)

#ifndef NULL
#define NULL 0
#endif

void hlt()
{
    __asm__ ("hlt");
}

/**
 * @brief Memory-mapped write access to a 32-bit register.
 *
 * @param address The memory address of the register to write to.
 * @param value The 32-bit value to write.
 */
void mmio_write32(uintptr_t address, uint32_t value)
{
    volatile uint32_t *_addr = (uint32_t*)address;
    *_addr = value;
    barrier();
}


/**
 * @brief Memory-mapped read access to a 32-bit register.
 *
 * @param address The memory address of the register to read from.
 * @return The 32-bit value read from the register.
 */
uint32_t mmio_read32(uintptr_t address)
{
    volatile uint32_t *_addr = (uint32_t*)address;
    uint32_t ret;

    ret = *_addr;
    barrier();
    return ret;
}

/**
 * @brief Memory-mapped write access to a 16-bit register.
 *
 * @param address The memory address of the register to write to.
 * @param value The 16-bit value to write.
 */
void mmio_write16(uintptr_t address, uint16_t value)
{
    volatile uint16_t *_addr = (uint16_t*)address;

    *_addr = value;
    barrier();
}

/**
 * @brief Memory-mapped read access to a 16-bit register.
 *
 * @param address The memory address of the register to read from.
 * @return The 16-bit value read from the register.
 */
uint16_t mmio_read16(uintptr_t address)
{
    volatile uint16_t *_addr = (uint16_t*)address;
    uint16_t ret;

    ret = *_addr;
    barrier();
    return ret;
}

/**
 * @brief Memory-mapped write access to an 8-bit register.
 *
 * @param address The memory address of the register to write to.
 * @param value The 8-bit value to write.
 */
void mmio_write8(uintptr_t address, uint8_t value)
{
    volatile uint8_t *_addr = (uint8_t*)address;

    *_addr = value;
    barrier();
}

/**
 * @brief Memory-mapped read access to an 8-bit register.
 *
 * @param address The memory address of the register to read from.
 * @return The 8-bit value read from the register.
 */
uint8_t mmio_read8(uintptr_t address)
{
    volatile uint8_t *_addr = (uint8_t*)address;
    uint8_t ret;

    ret = *_addr;
    barrier();
    return ret;
}

/**
 * @brief I/O port write access to an 8-bit register.
 *
 * @param port The I/O port address of the register to write to.
 * @param value The 8-bit value to write.
 */
void io_write8(uint16_t port, uint8_t value)
{
    asm volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

/**
 * @brief I/O port write access to a 32-bit register.
 *
 * @param port The I/O port address of the register to write to.
 * @param value The 32-bit value to write.
 */
void io_write32(uint16_t port, uint32_t value)
{
    __asm__ __volatile__ ("outl %0,%w1": :"a" (value), "Nd" (port));
}

/**
 * @brief I/O port read access to a 32-bit register.
 *
 * @param port The I/O port address of the register to read from.
 * @return The 32-bit value read from the register.
 */
uint32_t io_read32(uint16_t port)
{
    unsigned int _v;

    __asm__ __volatile__ ("inl %w1,%0":"=a" (_v):"Nd" (port));
    return _v;
}

/**
 * @brief I/O port write access to a 16-bit register.
 *
 * @param port The I/O port address of the register to write to.
 * @param value The 16-bit value to write.
 */
void io_write16(uint16_t port, uint16_t value)
{
    __asm__ __volatile__ ("outw %0,%w1": :"a" (value), "Nd" (port));
}

/**
 * @brief I/O port read access to a 16-bit register.
 *
 * @param port The I/O port address of the register to read from.
 * @return The 16-bit value read from the register.
 */
uint16_t io_read16(uint16_t port)
{
    uint16_t _v;

    __asm__ __volatile__ ("inw %w1,%0":"=a" (_v):"Nd" (port));
    return _v;
}

/**
 * @brief Memory-mapped OR operation with a 32-bit register.
 *
 * Reads the 32-bit register at the given address, performs a bitwise OR operation
 * with the provided value, and writes the result back to the register.
 *
 * @param address The memory address of the register.
 * @param value The 32-bit value to OR with the register contents.
 * @return The updated 32-bit value of the register after the OR operation.
 */
uint32_t mmio_or32(uintptr_t address, uint32_t value)
{
    uint32_t reg;

    reg = mmio_read32(address);
    reg |= value;
    mmio_write32(address, reg);
    return reg;
}

uint8_t io_read8(uint16_t port)
{
    uint8_t v;

	asm volatile("inb %1, %0" : "=a" (v) : "dN" (port));
    return v;
}

/* CMOS/RTC scratch RAM (0x70/0x71). Bytes 0x40-0x7F are outside the RTC
 * checksum and survive a 0xCF9 reset but not loss of the RTC well. Bit 7 of
 * the index port is NMI-disable and must be preserved. */
#define CMOS_INDEX_PORT 0x70
#define CMOS_DATA_PORT  0x71

uint8_t cmos_read(uint8_t index)
{
    uint8_t nmi;

    nmi = io_read8(CMOS_INDEX_PORT) & 0x80;
    io_write8(CMOS_INDEX_PORT, nmi | (index & 0x7F));
    return io_read8(CMOS_DATA_PORT);
}

void cmos_write(uint8_t index, uint8_t value)
{
    uint8_t nmi;

    nmi = io_read8(CMOS_INDEX_PORT) & 0x80;
    io_write8(CMOS_INDEX_PORT, nmi | (index & 0x7F));
    io_write8(CMOS_DATA_PORT, value);
}

/**
 * @brief Reset the system.
 *
 * @param warm Set to 1 for a warm reset, 0 for a cold reset.
 */
void reset(uint8_t warm)
{
    uint8_t value;

    value = (warm) ? RESET_CONTROL_WARM : RESET_CONTROL_COLD;
    io_write8(RESET_CONTROL_IO_PORT, RESET_CONTROL_HARDSTARTSTATE);
    io_write8(RESET_CONTROL_IO_PORT, value);
    while(1){};
}

#ifdef WOLFBOOT_TGL
/* PMC ETR3 (PWRMBASE 0xFE000000 + 0x1048). CF9_GLB_RST makes the next 0xCF9
 * full reset a global reset (host + CSME); CF9_LOCK makes ETR3 read-only. */
#define TGL_PCH_PWRM_BASE   0xFE000000u
#define TGL_PWRM_ETR3       0x1048u
#define ETR3_CF9_GLB_RST    (1u << 20)
#define ETR3_CF9_LOCK       (1u << 31)

/* Global reset (host + CSME), which FSP-S needs after a ChipsetInit sync.
 * Returns non-zero if ETR3 is locked and the global bit could not be set;
 * otherwise does not return. */
int global_reset(void)
{
    volatile uint32_t *etr3 =
        (volatile uint32_t *)(uintptr_t)(TGL_PCH_PWRM_BASE + TGL_PWRM_ETR3);
    uint32_t v;

    v = *etr3;
    if ((v & ETR3_CF9_LOCK) != 0) {
        return -1;
    }
    *etr3 = v | ETR3_CF9_GLB_RST;
    reset(0);
    return 0;
}
#endif /* WOLFBOOT_TGL */

/**
 * @brief Delay the execution for a specified number of milliseconds.
 *
 * @param msec The number of milliseconds to delay.
 */
void delay(int msec)
{
    int i;
    for (i = 0; i < msec * 100; i++)
        io_write8(0x80, 0x41);
}

/* x86 TSC (Time Stamp Counter) frequency in MHz
 * Default 2 GHz, can be overridden in target configuration */
#ifndef X86_TSC_FREQ_MHZ
#define X86_TSC_FREQ_MHZ 2000
#endif

/**
 * @brief Read the x86 Time Stamp Counter (TSC).
 *
 * @return The current TSC value as a 64-bit integer.
 */
static inline uint64_t rdtsc(void)
{
    uint32_t lo, hi;
    __asm__ __volatile__ ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

/**
 * @brief Get the current timer value in microseconds.
 *
 * Uses the x86 TSC for timing measurements. The TSC frequency
 * is configured via X86_TSC_FREQ_MHZ (default 2000 MHz).
 *
 * @return The current time in microseconds.
 */
uint64_t hal_get_timer_us(void)
{
    return rdtsc() / X86_TSC_FREQ_MHZ;
}

/**
 * @brief Enter an infinite loop, causing a panic state.
 *
 * This function is used for error handling when the system encounters an unrecoverable issue.
 * It enters an infinite loop, causing a panic state.
 */
__attribute__((noreturn)) void panic()
{
    while(1) {
        hlt();
    }
}

/**
 * @brief Execute the CPUID instruction and retrieve the result.
 *
 * @param eax_param The value to set in the EAX register before executing CPUID.
 * @param eax Pointer to store the output value of the EAX register.
 * @param ebx Pointer to store the output value of the EBX register.
 * @param ecx Pointer to store the output value of the ECX register.
 * @param edx Pointer to store the output value of the EDX register.
 */
void cpuid(uint32_t eax_param,
           uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx)
{
    uint32_t _eax, _ebx, _ecx, _edx;
    __asm__(
        "movl %4, %%eax\n"
        "cpuid\n"
        "movl %%eax, %0\n"
        "movl %%ebx, %1\n"
        "movl %%ecx, %2\n"
        "movl %%edx, %3\n"
        : "=g"(_eax), "=g"(_ebx), "=g"(_ecx), "=g"(_edx)
        : "g"(eax_param)
        : "%eax", "%ebx", "%ecx", "%edx"
    );
    if (eax != NULL)
        *eax = _eax;
    if (ebx != NULL)
        *ebx = _ebx;
    if (ecx != NULL)
        *ecx = _ecx;
    if (edx != NULL)
        *edx = _edx;
}

static void cpuid_subleaf(uint32_t leaf, uint32_t subleaf, uint32_t *eax,
                          uint32_t *ebx)
{
    uint32_t a, b, c, d;

    __asm__ __volatile__ ("cpuid"
                          : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                          : "a"(leaf), "c"(subleaf));
    (void)c;
    (void)d;
    *eax = a;
    *ebx = b;
}

#define MSR_CORE_THREAD_COUNT 0x35

/**
 * @brief List the APIC IDs of the enabled logical processors.
 *
 * MSR_CORE_THREAD_COUNT gives the enabled cores and threads (CPUID leaf 0xB
 * still counts the second thread when Hyper-Threading is off), and leaf 0xB
 * the APIC ID layout: thread t of core c has APIC ID (c << SMT shift) | t,
 * with enabled cores taken to be numbered from 0. The primary threads come
 * first, then their siblings, as a BIOS orders the MADT.
 *
 * @param ids Output array of APIC IDs.
 * @param max Capacity of ids.
 * @return The number of IDs written, or 0 if the counts are unusable.
 */
int x86_cpu_apic_ids(uint8_t *ids, int max)
{
    uint32_t eax, ebx, lo, hi;

    __asm__ __volatile__ ("rdmsr" : "=a"(lo), "=d"(hi)
                          : "c"(MSR_CORE_THREAD_COUNT));
    (void)hi;
    cpuid_subleaf(0xb, 0, &eax, &ebx);
    (void)ebx;
    return x86_apic_ids_from_topology(lo, eax & 0x1f, ids, max);
}

/**
 * @brief APIC IDs from MSR_CORE_THREAD_COUNT and the SMT shift.
 *
 * @param core_thread_count MSR_CORE_THREAD_COUNT: threads in bits 15:0,
 *        cores in bits 31:16.
 * @param shift APIC ID bits taken by the thread number (CPUID 0xB level 0).
 * @param ids Output array of APIC IDs.
 * @param max Capacity of ids.
 * @return The number of IDs written, or 0 if the counts are unusable.
 */
int x86_apic_ids_from_topology(uint32_t core_thread_count, uint32_t shift,
                               uint8_t *ids, int max)
{
    uint32_t threads, logical, cores, t, c;
    int n = 0;

    logical = core_thread_count & 0xffff;
    cores = (core_thread_count >> 16) & 0xffff;
    if (cores == 0 || logical < cores)
        return 0;
    threads = logical / cores;
    for (t = 0; t < threads; t++) {
        for (c = 0; c < cores && n < max; c++)
            ids[n++] = (uint8_t)((c << shift) | t);
    }
    return n;
}

/**
 * @brief Check if 1GB page is supported by the CPU.
 *
 * @return 1 if 1GB page is supported, 0 otherwise.
 */
int cpuid_is_1gb_page_supported()
{
    uint32_t edx;
    cpuid(CPUID_EXTFEAT_LEAF01, NULL, NULL, NULL, &edx);
    return (edx & CPUID_EDX_1GB_PAGE_SUPPORTED) != 0;
}

#ifdef BUILD_LOADER_STAGE1
/* Needs to match the code_sel_long offset inside the GDT. The GDT is populated
 * in src/x86 */
#define CODE_SEL_LONG 0x18
/**
 * @brief Switch the CPU to long mode.
 *
 * This function switches the CPU to long mode with the provided entry point
 * and page table.
 *
 * @param entry The entry point of the long mode code.
 * @param page_table The page table address to use in long mode.
 */
void switch_to_long_mode(uint64_t *entry, uint32_t page_table)
{
    /* refer to Intel Software Developer's Manual Vol 3 sec 9.8.5*/
    __asm__ (
             "mov %%cr4, %%eax\r\n"
             "or %0, %%eax\r\n"
             "mov %%eax, %%cr4\r\n"
             "mov %4, %%eax\r\n"
             "mov %%eax, %%cr3\r\n"
             "mov $0xc0000080, %%ecx\r\n"
             "rdmsr\r\n"
             "or %1, %%eax\r\n"
             "mov $0xc0000080, %%ecx\r\n"
             "wrmsr\r\n"
             "mov %%cr0, %%eax\r\n"
             "or %2, %%eax\r\n"
             "mov %%eax, %%cr0\r\n"
             "mov %3, %%eax\r\n"
             "ljmp %5,$_setcs\r\n"
             "_setcs:\r\n"
             "jmp *%%eax\r\n"
             :
             : "i"(CR4_PAE_BIT), "i"(IA32_EFER_LME), "i"(CR0_PG_BIT), "g"(entry), "g"(page_table), "i"(CODE_SEL_LONG)
             : "%eax", "%ecx", "%edx", "memory"
             );
}
#else
void switch_to_long_mode(uint64_t *entry, uint32_t page_table)
{
    void (*_entry)() = (void(*)())entry;
    (void)page_table;
    _entry();
}
#endif /* BUILD_LOADER_STAGE1 */

void x86_log_memory_load(uint32_t start, uint32_t end, const char *name)
{
    wolfBoot_printf("mem: [ 0x%x, 0x%x ] - %s (0x%x) \n\r", start, end, name, end - start);
}

#if !defined(BUILD_LOADER_STAGE1)
int x86_run_fsp_32bit(void* api, void* arg)
{
    uint32_t status;
    __asm__ volatile (
        /* arg on the stack, will be used as arg */
        "mov %[arg], %%rax\n"
        "shl $32, %%rax\n"
        "or %[api], %%rax\n"
        "push %%rax\n"
        "push %[SEG_COMP]\n"
        "lea (1f), %%rax\n"
        "push %%rax\n"
        "retfq\n"
        "1:\n"
        /* we are now in compatibility mode */
        ".code32\n"
        /* disable paging */
        "mov %%cr0, %%eax\n"
        "mov %[PG], %%edx\n"
        "not %%edx\n"
        "and %%edx, %%eax\n"
        "mov %%eax, %%cr0\n"
        /* disable EFER.LME */
        "mov $0xc0000080, %%ecx\n"
        "rdmsr\n"
        "mov %[LME], %%ecx\n"
        "not %%ecx\n"
        "and %%ecx, %%eax\n"
        "mov $0xc0000080, %%ecx\n"
        "wrmsr\n"
        /* disable PAE */
        "mov %%cr4, %%eax\n"
        "mov %[PAE], %%edx\n"
        "not %%edx\n"
        "and %%edx, %%eax\n"
        "mov %%eax, %%cr4\n"
        /* get api from stack */
        "pop %%eax\n"
        "call *%%eax\n"
        /* remove parameter from the stack */
        "add $4, %%esp\n"
        /* save status to ebx */
        "mov %%eax, %%ebx\n"
        /* enable PAE */
        "mov %%cr4, %%eax\n"
        "or %[PAE], %%eax\n"
        "mov %%eax, %%cr4\n"
        /* enable EFER_LME */
        "mov $0xc0000080, %%ecx\n"
        "rdmsr\n"
        "or %[LME], %%eax\n"
        "mov $0xc0000080, %%ecx\n"
        "wrmsr\n"
        /* setup far pointer on the stack */
        "push %[SEG_LONG]\n"
        "push $2f\n"
        /* enable paging */
        "mov %%cr0, %%eax\n"
        "or %[PG], %%eax\n"
        "mov %%eax, %%cr0\n"
        "retf\n"
        "2:\n"
        /* back in long mode */
        ".code64\n"
        /* save status */
        "mov %%ebx, %[status]\n"
       :[status]"=m"(status)
       :[SEG_COMP]"i"(GDT_CS_32BIT_COMPAT),
        [SEG_LONG]"i"(GDT_CS_64BIT),
        [PG]"i"(CR0_PG_BIT),
        [LME]"i"(IA32_EFER_LME),
        [PAE]"i"(CR4_PAE_BIT),
        [api]"r"(api),
        [arg]"r"(arg)
       : "rax",  "rbx", "rcx", "rdx");
    return status;
}
#else
int x86_run_fsp_32bit(void* api, void* arg)
{
   return 0;
}
#endif /* !STAGE1 */

#if defined(HAVE_FIPS) && !defined(BUILD_LOADER_STAGE1)
#include <stdarg.h>
#include <stddef.h>
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/memory.h>

#if !defined(__x86_64__)
#error FIPS=1 on x86 needs a 64-bit stage 2 (64BIT=1)
#endif

#define CPUID_EXT_FEATURES 0x7
#define CPUID_EBX_RDSEED (1 << 18)
/* Intel SDM: RDSEED may underflow under load, retry with PAUSE in between */
#define RDSEED_RETRIES 100000

/**
 * @brief Entropy seed for the wolfCrypt FIPS DRBG, from the RDSEED
 * instruction (the CPU's SP 800-90B conditioned entropy source).
 *
 * @param output Buffer to fill.
 * @param sz Number of bytes to write.
 * @return 0 on success, -1 if RDSEED is missing or returns no data.
 */
int wolfBoot_fips_seed(unsigned char* output, unsigned int sz)
{
    uint32_t eax = 0, ebx = 0;
    uint64_t val = 0;
    unsigned char ok;
    unsigned int pos = 0;
    unsigned int i, n, tries;
    int ret = 0;

    cpuid(0, &eax, NULL, NULL, NULL);
    if (eax < CPUID_EXT_FEATURES)
        return -1;
    cpuid_subleaf(CPUID_EXT_FEATURES, 0, &eax, &ebx);
    if ((ebx & CPUID_EBX_RDSEED) == 0)
        return -1;
    while (pos < sz && ret == 0) {
        ok = 0;
        for (tries = 0; tries < RDSEED_RETRIES && !ok; tries++) {
            __asm__ __volatile__ ("rdseed %0\n"
                                  "setc %1\n"
                                  : "=r"(val), "=qm"(ok) : : "cc");
            if (!ok)
                __asm__ __volatile__ ("pause");
        }
        if (!ok) {
            ret = -1;
            break;
        }
        n = (sz - pos) < sizeof(val) ? (sz - pos) : (unsigned int)sizeof(val);
        for (i = 0; i < n; i++)
            output[pos++] = (unsigned char)(val >> (i * 8));
    }
    wc_ForceZero(&val, sizeof(val));
    return ret;
}

/* The FIPS module calls printf() and snprintf(); wolfBoot links no libc. */
#if defined(PRINTF_ENABLED) && (defined(DEBUG_UART) || defined(DEBUG_RTT))
void log_vprintf(const char* fmt, va_list argp);
#define X86_FIPS_HAVE_LOG
#endif

int printf(const char* fmt, ...)
{
#ifdef X86_FIPS_HAVE_LOG
    va_list argp;

    va_start(argp, fmt);
    log_vprintf(fmt, argp);
    va_end(argp);
#else
    (void)fmt;
#endif
    return 0;
}

/* Small snprintf: %d %i %u %x %c %s %%, with an optional l/z length. Flags,
 * width and precision are skipped. Enough for the module's version string. */
int snprintf(char* buf, size_t len, const char* fmt, ...)
{
    static const char digits[] = "0123456789abcdef";
    va_list argp;
    size_t pos = 0;
    char num[24];
    const char* str;
    unsigned long u;
    long d;
    int i, islong, neg, base;

    va_start(argp, fmt);
    for (; *fmt != '\0'; fmt++) {
        str = NULL;
        i = 0;
        if (*fmt != '%') {
            num[i++] = *fmt;
        }
        else {
            fmt++;
            while (*fmt == '-' || *fmt == '+' || *fmt == ' ' || *fmt == '#' ||
                   *fmt == '.' || (*fmt >= '0' && *fmt <= '9'))
                fmt++;
            islong = 0;
            while (*fmt == 'l' || *fmt == 'z') {
                islong = 1;
                fmt++;
            }
            if (*fmt == '\0')
                break;
            if (*fmt == 's') {
                str = va_arg(argp, const char*);
                if (str == NULL)
                    str = "(null)";
            }
            else if (*fmt == 'c') {
                num[i++] = (char)va_arg(argp, int);
            }
            else if (*fmt == '%') {
                num[i++] = '%';
            }
            else {
                neg = 0;
                base = (*fmt == 'x') ? 16 : 10;
                if (*fmt == 'd' || *fmt == 'i') {
                    d = islong ? va_arg(argp, long) : (long)va_arg(argp, int);
                    neg = (d < 0);
                    u = neg ? 0UL - (unsigned long)d : (unsigned long)d;
                }
                else {
                    u = islong ? va_arg(argp, unsigned long) :
                                 (unsigned long)va_arg(argp, unsigned int);
                }
                do {
                    num[i++] = digits[u % (unsigned int)base];
                    u /= (unsigned int)base;
                } while (u > 0);
                if (neg)
                    num[i++] = '-';
            }
        }
        while (str != NULL && *str != '\0') {
            if (pos + 1 < len)
                buf[pos] = *str;
            pos++;
            str++;
        }
        while (i > 0) {
            i--;
            if (pos + 1 < len)
                buf[pos] = num[i];
            pos++;
        }
    }
    va_end(argp);
    if (len > 0)
        buf[pos < len ? pos : len - 1] = '\0';
    return (int)pos;
}
#endif /* HAVE_FIPS && !BUILD_LOADER_STAGE1 */
#endif /* COMMON_H_ */
