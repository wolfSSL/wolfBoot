/* mpfs250.c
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

/* Microchip PolarFire SoC MPFS250T HAL for wolfBoot */

#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include "target.h"

#include "mpfs250.h"
#include "riscv.h"
#include "image.h"
#ifndef ARCH_RISCV64
#   error "wolfBoot mpfs250 HAL: wrong architecture selected. Please compile with ARCH=RISCV64."
#endif

#include "printf.h"
#include "loader.h"
#include "hal.h"
#include "gpt.h"
#include "fdt.h"
#if defined(MPFS_AMP_MEM_BASE) || \
    (defined(MPFS_DDR_INIT) && defined(WOLFBOOT_MMODE_SMODE_BOOT))
#include "mpfs250_amp.h"
#endif
#if defined(MPFS_DDR_INIT) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
#include "riscv_pmp.h"
#include "riscv_sbi.h"
#endif
#ifdef MPFS_AMP_MEM_BASE
/* Set while mpfs_amp_load() writes the image into its own memory. */
static int mpfs_amp_loading;
#endif
#if defined(SNVM_KEYSTORE_PROVISION) || defined(SNVM_ENCKEY_PROVISION) || \
    defined(SNVM_GOLDEN_ENCKEY_PROVISION) || defined(MPFS_SBI_VENDOR) || \
    defined(MPFS_SNVM_DUMP)
#include "mpfs250_snvm.h"
#endif
#if defined(MPFS_SBI_VENDOR) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
#include "riscv_sbi.h"
#include <wolfssl/wolfcrypt/memory.h> /* wc_ForceZero */
#endif

#ifdef MPFS_ATHENA
/* CAL is reached only through the wolfCrypt port, so none of Microchip's
 * headers are included here and the uint128_t clash between caltypes.h and
 * wolfSSL's types.h stays inside that one translation unit. */
#include <wolfssl/wolfcrypt/wc_port.h>
#include <wolfssl/wolfcrypt/port/microchip/mpfs_athena.h>
#endif

#if defined(DISK_SDCARD) || defined(DISK_EMMC)
#include "sdhci.h"

/* Forward declaration of SDHCI IRQ handler */
extern void sdhci_irq_handler(void);
#endif

/* Video Kit DDR/Clock configuration is included in mpfs250.h */

#if defined(MPFS_DDR_INIT) && (defined(WOLFBOOT_MMODE_SMODE_BOOT) || \
    (defined(MPFS_AMP_MEM_BASE) && defined(__WOLFBOOT)))
/* The SEG register behind each entry of mpfs_ddr_window_base[]. */
static const uint32_t mpfs_ddr_window_seg[MPFS_DDR_NUM_WINDOWS] = {
    LIBERO_SETTING_SEG0_0, LIBERO_SETTING_SEG1_2, LIBERO_SETTING_SEG1_4,
    LIBERO_SETTING_SEG0_1, LIBERO_SETTING_SEG1_3, LIBERO_SETTING_SEG1_5
};
#endif

/* File-scope globals */
/* APB (PCLK) frequency for UART baud divisors: the mode's compile-time value
 * (40 MHz E51 reset, 150 MHz under HSS), raised when M-mode raises the PLL. */
uint32_t mpfs_apb_clk_hz = MSS_APB_AHB_CLK;

#if defined(WOLFBOOT_RISCV_MMODE) || !defined(MPFS_WDT_NODES_KEEP)
static const unsigned long mpfs_wdt_bases[MPFS_NUM_HARTS] = {
    MSS_WDT_E51_BASE, MSS_WDT_U54_1_BASE, MSS_WDT_U54_2_BASE,
    MSS_WDT_U54_3_BASE, MSS_WDT_U54_4_BASE
};
#endif

#ifdef WOLFBOOT_RISCV_MMODE
/* CPU MHz for the mcycle udelay(); seeded at the E51 reset clock and bumped
 * after mss_pll_init().  A wrong value skews SD power-up timing. */
uint32_t mpfs_cpu_freq_mhz = MPFS_CPU_FREQ_RESET_MHZ;

#ifdef MPFS_ENVM_MANIFEST
/* Last eNVM page: this image's signed manifest, written by
 * `make wolfboot_envm_signed.bin` and checked by hal/mpfs250_ubl.c. */
const uint8_t __attribute__((section(".envm_manifest"), used))
    mpfs_envm_manifest[MPFS_ENVM_MANIFEST_SIZE] =
        { [0 ... MPFS_ENVM_MANIFEST_SIZE - 1] = 0xFF };
#endif

/* Snapshots captured at hal_init entry, printed after uart_init;
 * RESET_SR shows the cause of the most-recent reset. */
static uint32_t mpfs_boot_wdt_snap[6];
static uint32_t mpfs_boot_reset_sr_snap;

/* Configure L2 cache: enable ways 0,1,3 (0x0B) and set way masks for all masters */
static void mpfs_config_l2_cache(void)
{
    L2_WAY_ENABLE = 0x0B;  /* WayEnable INDEX (not a mask): ways 0..11 are
                            * cache-capable; the masters' way masks (0xFF)
                            * restrict cache fills to ways 0-7, leaving
                            * 8-11 as the scratchpad carve-out.  Matches
                            * HSS/Libero (LIBERO_SETTING_WAY_ENABLE=0xB). */
    SYSREG_L2_SHUTDOWN_CR = 0;
    L2_WAY_MASK_DMA        = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_AXI4_PORT0 = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_AXI4_PORT1 = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_AXI4_PORT2 = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_AXI4_PORT3 = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_E51_DCACHE  = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_E51_ICACHE  = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_U54_1_DCACHE = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_U54_1_ICACHE = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_U54_2_DCACHE = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_U54_2_ICACHE = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_U54_3_DCACHE = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_U54_3_ICACHE = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_U54_4_DCACHE = L2_WAY_MASK_CACHE_ONLY;
    L2_WAY_MASK_U54_4_ICACHE = L2_WAY_MASK_CACHE_ONLY;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

/* mcycle-based microsecond delay.  MTIME is not running in M-mode without
 * HSS, but mcycle ticks at the CPU clock rate and is monotonic. */
__attribute__((noinline)) void udelay(uint32_t us)
{
    uint64_t start, now, target;
    __asm__ volatile("rdcycle %0" : "=r"(start));
    target = (uint64_t)us * (uint64_t)mpfs_cpu_freq_mhz;
    do {
        __asm__ volatile("rdcycle %0" : "=r"(now));
    } while ((now - start) < target);
}

#endif /* WOLFBOOT_RISCV_MMODE */


/* Multi-Hart Support */
#ifdef WOLFBOOT_RISCV_MMODE

extern uint8_t _main_hart_hls; /* linker-provided address symbol; typed as uint8_t to avoid size confusion */

/* The five MSS watchdogs are armed by the bitstream and can be neither stopped
 * nor retimed, so WATCHDOG only selects whether wolfBoot refreshes them. */

/* CLINT MSIP register for IPI delivery */
#define CLINT_MSIP_REG(hart) (*(volatile uint32_t*)(CLINT_BASE + (hart) * 4))

/* Signal secondary harts that E51 (main hart) is ready. */
static void mpfs_signal_main_hart_started(void)
{
    HLS_DATA* hls = (HLS_DATA*)&_main_hart_hls;
    hls->in_wfi_indicator = HLS_MAIN_HART_STARTED;
    hls->my_hart_id = MPFS_FIRST_HART;
    /* The eNVM gate polls the DTIM copy, not the L2-scratch HLS above: a
     * cacheable scratchpad store can be lost on dirty-line eviction. */
    *(volatile uint32_t *)MPFS_DTIM_MAIN_STARTED_ADDR =
        (uint32_t)HLS_MAIN_HART_STARTED;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

#if defined(MPFS_AMP_HART) && \
    (!defined(MPFS_DDR_INIT) || !defined(WOLFBOOT_MMODE_SMODE_BOOT))
#error MPFS_AMP_HART needs the M-mode Linux boot (MPFS_DDR_INIT and WOLFBOOT_MMODE_SMODE_BOOT)
#endif
#if defined(MPFS_AMP_HART) && \
    ((MPFS_AMP_HART) <= MPFS_FIRST_U54_HART || (MPFS_AMP_HART) > MPFS_LAST_U54_HART)
#error MPFS_AMP_HART must be a U54 other than the Linux boot hart
#endif
#if defined(MPFS_AMP_HART) && \
    (((MPFS_AMP_MEM_BASE) & 7) != 0 || ((MPFS_AMP_MEM_SIZE) & 7) != 0)
#error MPFS_AMP_MEM_BASE and MPFS_AMP_MEM_SIZE must be multiples of 8
#endif

#if defined(MPFS_DDR_INIT) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
/* Per-hart S-mode start mailboxes, consumed by secondary_hart_entry().  In the
 * DTIM (uncached, hart-coherent) at +0x100; SBI shared state is at +0x000. */
typedef struct {
    volatile uint32_t marker;  /* MPFS_KERNEL_HANDOFF_MARKER when valid */
    volatile uint64_t entry;   /* S-mode entry point */
    volatile uint64_t opaque;  /* a1 at entry (dtb for the boot hart) */
} mpfs_kernel_handoff_t;

#define MPFS_KERNEL_HANDOFF_MARKER  0x4C4E5858UL  /* "LNXX" */
#ifdef MPFS_AMP_HART
#define MPFS_AMP_HANDOFF_MARKER     0x414D504DUL  /* "AMPM" */

/* Entry of the AMP image, set once mpfs_amp_load() has placed it. */
static unsigned long mpfs_amp_entry;
#endif

#define mpfs_kernel_handoff \
    ((mpfs_kernel_handoff_t *)(0x01000000UL + 0x100UL))

/* Provided by src/boot_riscv.c. */
extern void riscv_mmode_to_smode(unsigned long entry, unsigned long hartid,
                                 unsigned long dtb) __attribute__((noreturn));
#endif /* MPFS_DDR_INIT && WOLFBOOT_MMODE_SMODE_BOOT */

/* Secondary hart entry: into a staged kernel hand-off, or park in WFI for an
 * IPI.  No UART here - the kernel allows ~1 s for a hart to come online. */
void secondary_hart_entry(unsigned long hartid, HLS_DATA* hls)
{
    (void)hls;

    while (1) {
#if defined(MPFS_DDR_INIT) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
        /* Check the hand-off before sleeping: the eNVM wake path already
         * consumed the release IPI, so a wfi-first loop would sleep past it. */
        if (hartid < (unsigned long)MPFS_NUM_HARTS &&
            mpfs_kernel_handoff[hartid].marker
                == MPFS_KERNEL_HANDOFF_MARKER) {
            unsigned long kentry;
            unsigned long opq;
            /* Acquire fence paired with the writer's release fence; without
             * it RVWMO permits a stale entry/opaque read. */
            __asm__ volatile("fence r,rw" ::: "memory");
            kentry = (unsigned long)mpfs_kernel_handoff[hartid].entry;
            opq = (unsigned long)mpfs_kernel_handoff[hartid].opaque;
            riscv_mmode_to_smode(kentry, hartid, opq);
            /* never returns */
        }
#ifdef MPFS_AMP_HART
        /* The AMP image stays in M-mode and sets up its own trap vector and
         * stack; it must not take the IPI that released it. */
        if (hartid == (unsigned long)MPFS_AMP_HART &&
            mpfs_kernel_handoff[hartid].marker == MPFS_AMP_HANDOFF_MARKER) {
            unsigned long aentry;
            __asm__ volatile("fence r,rw" ::: "memory");
            aentry = (unsigned long)mpfs_kernel_handoff[hartid].entry;
            __asm__ volatile("csrw mie, zero");
            CLINT_MSIP_REG(hartid) = 0;
            __asm__ volatile("fence iorw, iorw" ::: "memory");
            __asm__ volatile("fence.i" ::: "memory");
            ((void (*)(unsigned long))aentry)(hartid);
        }
#endif
        /* Sleep until the next IPI (e.g. a future SBI HSM hart_start),
         * then clear it and re-check the mailbox. */
        __asm__ volatile("wfi");
        CLINT_MSIP_REG(hartid) = 0;
        __asm__ volatile("fence iorw, iorw" ::: "memory");
#else
        __asm__ volatile("wfi");
#endif /* MPFS_DDR_INIT && WOLFBOOT_MMODE_SMODE_BOOT */
    }
}

#ifdef WOLFBOOT_RISCV_MMODE
/* Enable the CLINT MTIME counter via the SYSREG RTC clock divider.  Without it
 * MTIME never advances and an S-mode OS has no scheduler tick. */
void mpfs_enable_mtime(void)
{
    volatile uint32_t *rtc_cr = (volatile uint32_t *)(SYSREG_BASE + 0x0CUL);
    uint32_t div;
#ifdef LIBERO_SETTING_MSS_RTC_CLOCK_CR
    div = (uint32_t)LIBERO_SETTING_MSS_RTC_CLOCK_CR & 0xFFFU;
#else
    div = 125U; /* 125 MHz reference / 1 MHz RTC */
#endif
    *rtc_cr = div;             /* program divider (bits 11:0), enable off */
    *rtc_cr |= (1UL << 16);    /* enable RTC/time-base clock */
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}
#endif /* WOLFBOOT_RISCV_MMODE */

#if defined(MPFS_DDR_INIT) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
/* SBI HSM hart_start backend: stage the target hart's mailbox and ring its
 * MSIP; it enters S-mode at saddr with a0=hartid, a1=opaque. */
int sbi_hal_hart_start(unsigned long hartid, unsigned long saddr,
    unsigned long opaque)
{
    if (hartid < (unsigned long)MPFS_FIRST_U54_HART ||
        hartid > (unsigned long)MPFS_LAST_U54_HART) {
        return -1;
    }
#ifdef MPFS_AMP_HART
    if (hartid == (unsigned long)MPFS_AMP_HART) {
        return -1;
    }
#endif
    mpfs_kernel_handoff[hartid].entry = (uint64_t)saddr;
    mpfs_kernel_handoff[hartid].opaque = (uint64_t)opaque;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    mpfs_kernel_handoff[hartid].marker = MPFS_KERNEL_HANDOFF_MARKER;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    CLINT_MSIP_REG(hartid) = 0x01;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return 0;
}

/* Add `size` bytes at `addr` through every window that shows that DDR. */
static int mpfs_pmp_add_ddr(riscv_pmp_region_t *r, int n, int max,
    uint64_t addr, uint64_t size)
{
    uint64_t off, base, len;
    int64_t shift;
    int w = mpfs_ddr_window(addr);
    int i;

    if (w < 0 || (mpfs_ddr_window_seg[w] & 0x7FFFU) == 0) {
        return -1;
    }
    shift = (int64_t)(mpfs_ddr_window_seg[w] & 0x7FFFU);
    if (shift >= 0x4000) {
        shift -= 0x8000;
    }
    off = (uint64_t)((int64_t)addr + shift * 0x1000000);
    for (i = 0; i < MPFS_DDR_NUM_WINDOWS; i++) {
        if (mpfs_ddr_seg_window(i, mpfs_ddr_window_seg[i], off, size,
                                &base, &len) == 0) {
            continue;
        }
        if (n >= max) {
            return -1;
        }
        r[n].base = base;
        r[n].size = len;
        r[n].perm = 0;
        n++;
    }
    return n;
}

/* What S-mode could use to take over M-mode: the resident wolfBoot, its trap
 * stacks and cross-hart state, an M-mode AMP image, the platform DMA
 * controller, and the registers that remap DDR, open the bus masters' MPUs or
 * let a master into the scratchpad. */
int hal_smode_pmp_regions(riscv_pmp_region_t *r, int max)
{
    static const riscv_pmp_region_t fixed[] = {
        { L2_SCRATCH_BASE, L2_SCRATCH_SIZE, 0 },
        { MPFS_L2_CTRL_OS_BASE, MPFS_L2_CTRL_OS_SIZE, RISCV_PMP_R },
        { MPFS_CORE_CPLX_BASE, MPFS_CORE_CPLX_SIZE, 0 },
        { MPFS_MPU_SEG_BASE, MPFS_MPU_SEG_SIZE, 0 }
    };
    int n;

    for (n = 0; n < (int)(sizeof(fixed) / sizeof(fixed[0])); n++) {
        if (n >= max) {
            return -1;
        }
        r[n] = fixed[n];
    }
    n = mpfs_pmp_add_ddr(r, n, max, (uint64_t)SBI_MSTACK_BASE,
                         MPFS_MSTACK_FENCE_SIZE);
#ifdef MPFS_AMP_HART
    if (n > 0) {
        n = mpfs_pmp_add_ddr(r, n, max, (uint64_t)MPFS_AMP_MEM_BASE,
                             (uint64_t)MPFS_AMP_MEM_SIZE);
    }
#endif
    return n;
}

/* The OS cache driver's flush of one line for non-coherent DMA.  Only DDR may
 * be flushed: a flushed scratchpad line loses the resident wolfBoot in it.
 * The L2 registers are the one page S-mode can read but not write, so if it can
 * read the config register next to `va`, `va` is the flush register. */
int sbi_hal_guest_store(unsigned long va, unsigned long val, unsigned long n)
{
    uint32_t cfg = 0;

    if (n != 8UL || (va & 0xFFFUL) != MPFS_L2_FLUSH64_OFFSET ||
            mpfs_ddr_window((uint64_t)val) < 0) {
        return -1;
    }
    if (sbi_read32_from_smode(&cfg, va - MPFS_L2_FLUSH64_OFFSET) != 0 ||
            cfg != (uint32_t)L2_CONFIG) {
        return -1;
    }
    L2_FLUSH64 = (uint64_t)val;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return 0;
}

/* Overrides the weak hal_smode_boot.  The E51 cannot run Linux (cpu@0 is
 * disabled in the DTB), so it stages the context, IPIs a U54 and parks. */
void __attribute__((noreturn))
hal_smode_boot(unsigned long entry, unsigned long hartid, unsigned long dtb)
{
#ifndef MPFS_WDT_NODES_KEEP
    unsigned int w;
#endif

    (void)hartid;  /* the calling E51 hart is not the kernel boot hart */

    /* Once a U54 is released the E51 keeps the watchdogs fed, so a U54 that
     * stopped on a bad list would never be reset. */
    if (riscv_smode_pmp_check() != 0) {
        wolfBoot_printf("PMP: S-mode deny list does not fit\n");
        wolfBoot_panic();
    }

    /* Bring up the MTIME time base before releasing the U54 into S-mode. */
    mpfs_enable_mtime();

    /* Release the MMUART1-4 soft resets for the OS: the kernel's clock driver
     * gates SUBBLK_CLOCK_CR but does not, so MMUART1 would stay dead. */
    SYSREG_SUBBLK_CLOCK_CR |= (MSS_PERIPH_MMUART0 << 1) |
                              (MSS_PERIPH_MMUART0 << 2) |
                              (MSS_PERIPH_MMUART0 << 3) |
                              (MSS_PERIPH_MMUART0 << 4);
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    SYSREG_SOFT_RESET_CR &= ~((MSS_PERIPH_MMUART0 << 1) |
                              (MSS_PERIPH_MMUART0 << 2) |
                              (MSS_PERIPH_MMUART0 << 3) |
                              (MSS_PERIPH_MMUART0 << 4));
    __asm__ volatile("fence iorw, iorw" ::: "memory");

    /* Same for the MMC: a QSPI-boot build never touches it, and the kernel's
     * clock driver ungates SUBBLK_CLOCK_CR but does not lift the soft reset. */
    mpfs_mmc_os_release();

#ifdef MPFS_AMP_HART
    if (mpfs_amp_entry == 0UL) {
        wolfBoot_printf("AMP: no image loaded for hart %d\n", MPFS_AMP_HART);
        wolfBoot_panic();
    }
    /* The LIM comes out of reset with unwritten ECC that only a doubleword
     * store initialises; the AMP image and the OS share memory there. */
    {
        volatile uint64_t *lim = (volatile uint64_t *)MPFS_L2_LIM_BASE;
        unsigned long n;
        for (n = 0; n < MPFS_L2_LIM_SIZE / sizeof(uint64_t); n++) {
            lim[n] = 0;
        }
    }
    mpfs_kernel_handoff[MPFS_AMP_HART].entry = (uint64_t)mpfs_amp_entry;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    mpfs_kernel_handoff[MPFS_AMP_HART].marker = MPFS_AMP_HANDOFF_MARKER;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    wolfBoot_printf("Starting hart %d in M-mode at 0x%lx (AMP)\n",
                    MPFS_AMP_HART, mpfs_amp_entry);
    CLINT_MSIP_REG(MPFS_AMP_HART) = 0x01;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
#endif

    mpfs_kernel_handoff[MPFS_FIRST_U54_HART].entry = (uint64_t)entry;
    mpfs_kernel_handoff[MPFS_FIRST_U54_HART].opaque = (uint64_t)dtb;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    mpfs_kernel_handoff[MPFS_FIRST_U54_HART].marker =
        MPFS_KERNEL_HANDOFF_MARKER;
    __asm__ volatile("fence iorw, iorw" ::: "memory");

    wolfBoot_printf("Releasing hart %d into S-mode at 0x%lx (dtb=0x%lx)\n",
                    MPFS_FIRST_U54_HART, entry, dtb);

    CLINT_MSIP_REG(MPFS_FIRST_U54_HART) = 0x01;
    __asm__ volatile("fence iorw, iorw" ::: "memory");

    /* Park the E51 as the platform monitor: doze on the machine timer and
     * refresh all five watchdogs.  MTIE only, MIE clear, so WFI never traps. */
    __asm__ volatile("csrw mie, %0" :: "r"(0x80UL)); /* MTIE */
    while (1) {
#ifndef MPFS_WDT_NODES_KEEP
        for (w = 0; w < 5U; w++) {
            MSS_WDT_REFRESH(mpfs_wdt_bases[w]) = 0xDEADC0DEU;
        }
#endif
        CLINT_MTIMECMP_REG(MPFS_FIRST_HART) =
            CLINT_MTIME_REG + (5UL * RTC_CLOCK_FREQ);
        __asm__ volatile("wfi");
    }
    __builtin_unreachable();
}

#ifdef MPFS_AMP_HART
/* Places the AMP image at MPFS_AMP_MEM_BASE, bounded by MPFS_AMP_MEM_SIZE, and
 * enters it at its first byte: the image is linked to run there. */
int mpfs_amp_load(void *fit)
{
    int len = 0;
    void *p;

    mpfs_amp_loading = 1;
    p = fit_load_image_to((fdt_ctx *)fit, MPFS_AMP_IMAGE,
                          (void *)MPFS_AMP_MEM_BASE,
                          (uint32_t)MPFS_AMP_MEM_SIZE, &len);
    mpfs_amp_loading = 0;
    if (p == NULL || len <= 0) {
        wolfBoot_printf("AMP: no usable '%s' image in the FIT\n",
                        MPFS_AMP_IMAGE);
        return -1;
    }
    mpfs_amp_entry = (unsigned long)MPFS_AMP_MEM_BASE;
    wolfBoot_printf("AMP: '%s' loaded at 0x%lx (%d bytes) for hart %d\n",
                    MPFS_AMP_IMAGE, mpfs_amp_entry, len, MPFS_AMP_HART);
    return 0;
}
#endif
#endif /* MPFS_DDR_INIT && WOLFBOOT_MMODE_SMODE_BOOT */

#endif /* WOLFBOOT_RISCV_MMODE */

#if defined(EXT_FLASH) && defined(TEST_EXT_FLASH) && defined(__WOLFBOOT)
static int test_ext_flash(void);
#endif
#if defined(EXT_FLASH) && defined(UART_QSPI_PROGRAM) && defined(__WOLFBOOT)
static void qspi_uart_program(void);
#endif

#ifdef MPFS_ATHENA
/* The Athena F5200 is driven by the wolfCrypt port in
 * wolfcrypt/src/port/microchip/mpfs_athena.c, which owns the CAL calls, the
 * crypto callback and the known-answer tests.  A build that asks for the
 * hardware must not fall through to software unnoticed: every failure halts. */
static void mpfs_athena_init(void)
{
    word32 calls;
    int ret;

    /* The port deliberately does not call wc_CryptoCb_Init(), which would
     * clear the whole device table.  wolfCrypt_Init() does it, and is
     * reference counted, so a later caller is harmless. */
    ret = wolfCrypt_Init();
    if (ret != 0) {
        wolfBoot_printf("Athena: wolfCrypt_Init failed (%d)\n", ret);
        wolfBoot_panic();
    }
    /* One registration serves both: the callback dispatches on algo_type and
     * options.mk gives the hash and the cipher the same devId.  MPFS_ATHENA_SHA=0
     * leaves the hash devId invalid, so image hashing stays in software. */
#if defined(MPFS_ATHENA_SHA) && (WOLFBOOT_DEVID_HASH != WOLFBOOT_DEVID_CRYPT)
#error "the Athena port registers one devId: keep DEVID_HASH and DEVID_CRYPT equal"
#endif
    ret = wc_MpfsAthena_RegisterDevice(WOLFBOOT_DEVID_CRYPT);
    if (ret != 0) {
        wolfBoot_printf("Athena: RegisterDevice failed (%d)\n", ret);
        wolfBoot_panic();
    }
    ret = wc_MpfsAthena_SelfTest();
    if (ret != 0) {
        wolfBoot_printf("Athena: self-test failed: %s (rc %d)\n",
            wc_MpfsAthena_SelfTestDesc(), ret);
        wolfBoot_panic();
    }
    /* A correct digest proves nothing on its own: with registration failed
     * wolfCrypt computes the right answer in software.  The port counts the
     * calls the engine actually served, and asserts its own count inside each
     * known-answer test it compiles, so zero here means no offload path was
     * built and the engine would sit idle behind a reassuring banner. */
    calls = wc_MpfsAthena_GetCbCount();
    if (calls == 0) {
        wolfBoot_printf("Athena: self-test served no engine call\n");
        wolfBoot_panic();
    }
    wolfBoot_printf("Athena: offload active, engine served %u call(s)\n",
        (unsigned)calls);
}
#endif /* MPFS_ATHENA */


#ifdef WOLFBOOT_RISCV_MMODE
/* Snapshot the boot ROM watchdog state and the reset cause for printing once
 * the UART is up, then set the watchdogs up for the life of wolfBoot. */
static void mpfs_wdt_boot_config(void)
{
    volatile uint32_t *wdt_e51 = (volatile uint32_t *)MSS_WDT_E51_BASE;
    volatile uint32_t *reset_sr = (volatile uint32_t *)MPFS_SYSREG_RESET_SR;
    unsigned int i;

    for (i = 0; i < sizeof(mpfs_boot_wdt_snap) / sizeof(uint32_t); i++) {
        mpfs_boot_wdt_snap[i] = wdt_e51[i];
    }
    /* Read, then zero, so the next reset is captured: this register is not
     * write-1-to-clear, and writing the value back would set those bits. */
    mpfs_boot_reset_sr_snap = *reset_sr;
    *reset_sr = 0U;

    /* Start every window from full.  It far exceeds the ~5 s verify, and
     * hal_prepare_boot() refreshes again before the hand-off. */
    for (i = 0; i < MPFS_NUM_HARTS; i++) {
        MSS_WDT_REFRESH(mpfs_wdt_bases[i]) = 0xDEADC0DEU;
    }
}

#ifdef MPFS_DDR_INIT
/* Bring up LPDDR4, or halt.  WOLFBOOT_LOAD_ADDRESS is in DDR, so there is no
 * safe path past a failure: a later load would hang in the AXI master. */
static void mpfs_ddr_bringup(void)
{
    unsigned int retry;

    for (retry = 0; retry < MPFS_DDR_MAX_OUTER_RETRY; retry++) {
        if (retry > 0) {
            wolfBoot_printf("DDR: Outer retry %u/%u (full DDRC re-init)\n",
                retry, MPFS_DDR_MAX_OUTER_RETRY);
        }
        if (mpfs_ddr_init(retry) == 0) {
            return;
        }
    }
    wolfBoot_printf(
        "DDR: Init FAILED after %u outer retries -- halting.\n"
        "DDR: Power-cycle the board and retry.\n",
        MPFS_DDR_MAX_OUTER_RETRY);
    while (1) {
        /* spin */
    }
}
#endif /* MPFS_DDR_INIT */
#endif /* WOLFBOOT_RISCV_MMODE */

#ifdef MPFS_SC_PROBE
/* Report which System Controller services this die serves. The secure ("S")
 * parts differ from the plain ones in what the co-processor backs, and the
 * difference does not show until a service is asked for, so a new board is
 * surveyed rather than assumed. Read-only, and no value is printed: the PUF
 * response and the serial number are device-unique, so only the service
 * status and two stability comparisons are reported. */
static void mpfs_sc_scrub(void *p, unsigned int len)
{
    volatile uint8_t *b = (volatile uint8_t *)p;
    unsigned int i;

    for (i = 0; i < len; i++) {
        b[i] = 0;
    }
}

static void mpfs_sc_probe(void)
{
    uint8_t serial[DEVICE_SERIAL_NUMBER_SIZE];
    uint8_t challenge[MPFS_PUF_CHALLENGE_LEN];
    uint8_t resp[MPFS_PUF_RESPONSE_LEN];
    uint8_t resp2[MPFS_PUF_RESPONSE_LEN];
    uint8_t nonce[MPFS_NONCE_LEN];
    uint8_t nonce2[MPFS_NONCE_LEN];
    unsigned int i;
    int ret;

    for (i = 0; i < sizeof(challenge); i++) {
        challenge[i] = (uint8_t)i;
    }

    memset(serial, 0, sizeof(serial));
    ret = mpfs_read_serial_number(serial);
    wolfBoot_printf("sc probe: serial (0x00) ret %d\n", ret);

    memset(nonce, 0, sizeof(nonce));
    ret = mpfs_nonce(nonce);
    wolfBoot_printf("sc probe: nonce (0x21) ret %d\n", ret);
    if (ret == 0) {
        memset(nonce2, 0, sizeof(nonce2));
        if (mpfs_nonce(nonce2) == 0) {
            wolfBoot_printf("sc probe: nonce random across calls: %d\n",
                memcmp(nonce, nonce2, sizeof(nonce)) != 0);
        }
    }

    memset(resp, 0, sizeof(resp));
    ret = mpfs_puf_emulation(challenge, 0, resp);
    wolfBoot_printf("sc probe: puf (0x20) ret %d\n", ret);
    if (ret == 0) {
        memset(resp2, 0, sizeof(resp2));
        if (mpfs_puf_emulation(challenge, 0, resp2) == 0) {
            wolfBoot_printf("sc probe: puf stable in boot: %d\n",
                memcmp(resp, resp2, sizeof(resp)) == 0);
        }
    }

    mpfs_sc_scrub(serial, sizeof(serial));
    mpfs_sc_scrub(resp, sizeof(resp));
    mpfs_sc_scrub(resp2, sizeof(resp2));
    mpfs_sc_scrub(nonce, sizeof(nonce));
    mpfs_sc_scrub(nonce2, sizeof(nonce2));
}
#endif /* MPFS_SC_PROBE */

#if defined(MPFS_AMP_MEM_BASE) && defined(__WOLFBOOT)
extern char _start_text[], _end[];

/* The AMP memory must be installed DDR inside one mapped window, and must not
 * hold wolfBoot itself, the SBI trap stacks, or the window the dtb fixups
 * write into. An access to an unmapped window stalls the bus. */
static void mpfs_amp_mem_check(void)
{
    const uint64_t base = (uint64_t)MPFS_AMP_MEM_BASE;
    const uint64_t size = (uint64_t)MPFS_AMP_MEM_SIZE;
    int w = mpfs_ddr_window(base);
#ifdef MPFS_DDR_INIT
    uint32_t seg;
#endif

    if (w < 0 || size > mpfs_ddr_window_size[w] - mpfs_ddr_offset(base) ||
            size > (uint64_t)DDR_SIZE ||
            mpfs_ddr_offset(base) > (uint64_t)DDR_SIZE - size) {
        wolfBoot_printf("AMP memory 0x%lx is not inside one DDR window\n",
            (unsigned long)MPFS_AMP_MEM_BASE);
        wolfBoot_panic();
    }
#ifdef MPFS_DDR_INIT
    /* The SEG ADDRESS_OFFSET is a 15-bit two's complement count of 16 MB;
     * zero leaves the window unmapped. */
    seg = mpfs_ddr_window_seg[w] & 0x7FFFUL;
    if (seg == 0 ||
            ((uint64_t)(0x8000UL - seg) << 24) != mpfs_ddr_window_base[w]) {
#else
    /* Without the Libero settings only wolfBoot's own window is known to be
     * mapped. */
    if (mpfs_ddr_window((uint64_t)(uintptr_t)_start_text) != w) {
#endif
        wolfBoot_printf("AMP memory 0x%lx is in an unmapped DDR window\n",
            (unsigned long)MPFS_AMP_MEM_BASE);
        wolfBoot_panic();
    }
    if (mpfs_ddr_overlaps((uint64_t)(uintptr_t)_start_text,
            (uint64_t)((uintptr_t)_end - (uintptr_t)_start_text), base, size) ||
        mpfs_ddr_overlaps((uint64_t)SBI_MSTACK_BASE,
            (uint64_t)MPFS_NUM_HARTS << SBI_MSTACK_SHIFT, base, size)
#ifdef WOLFBOOT_LOAD_DTS_ADDRESS
        || mpfs_ddr_overlaps((uint64_t)WOLFBOOT_LOAD_DTS_ADDRESS,
            (uint64_t)WOLFBOOT_DTS_MAX_SIZE, base, size)
#endif
        ) {
        wolfBoot_printf("AMP memory 0x%lx overlaps wolfBoot memory\n",
            (unsigned long)MPFS_AMP_MEM_BASE);
        wolfBoot_panic();
    }
}
#endif

void hal_init(void)
{
#ifdef WOLFBOOT_RISCV_MMODE
    int h;
#if defined(MPFS_DDR_INIT) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
    volatile uint32_t *dtim = (volatile uint32_t *)0x01000000UL;
    unsigned int k;
#endif

    /* Park every mtimecmp at maximum.  MTIME and mtimecmp both reset to 0, so
     * MTIP is pending out of reset and WFI would return immediately. */
    for (h = 0; h < MPFS_NUM_HARTS; h++) {
        CLINT_MTIMECMP_REG(h) = ~(uint64_t)0;
    }
    __asm__ volatile("fence iorw, iorw" ::: "memory");

#if defined(MPFS_DDR_INIT) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
    /* Clear the DTIM-resident cross-hart state (start mailboxes + SBI
     * shared block): DTIM content is undefined at power-on. */
    for (k = 0; k < (MPFS_DTIM_BOOT_CLEAR_SIZE / sizeof(uint32_t)); k++) {
        dtim[k] = 0;
    }
    __asm__ volatile("fence iorw, iorw" ::: "memory");
#endif

    mpfs_wdt_boot_config();

    mpfs_config_l2_cache();
    mpfs_signal_main_hart_started();
#endif

#ifdef DEBUG_UART
    SYSREG_SUBBLK_CLOCK_CR |= (MSS_PERIPH_MMUART0 << DEBUG_UART_PORT);
    SYSREG_SOFT_RESET_CR &= ~(MSS_PERIPH_MMUART0 << DEBUG_UART_PORT);
    uart_init();
#endif

#ifdef WOLFBOOT_REPRODUCIBLE_BUILD
    wolfBoot_printf("wolfBoot Version: %s\n", LIBWOLFBOOT_VERSION_STRING);
#else
    wolfBoot_printf("wolfBoot Version: %s (%s %s)\n",
        LIBWOLFBOOT_VERSION_STRING, __DATE__, __TIME__);
#endif

#ifdef MPFS_ATHENA
    mpfs_athena_init();
#endif

#ifdef WOLFBOOT_RISCV_MMODE
    wolfBoot_printf("Running on E51 (hart 0) in M-mode\n");
    DBG_DDR("Boot WDT_E51: REFRESH=%x CTRL=%x STATUS=%x TIME=%x MVRP=%x TRIG=%x\n",
        mpfs_boot_wdt_snap[0], mpfs_boot_wdt_snap[1], mpfs_boot_wdt_snap[2],
        mpfs_boot_wdt_snap[3], mpfs_boot_wdt_snap[4], mpfs_boot_wdt_snap[5]);
    wolfBoot_printf("Boot RESET_SR: %x (bit0=PERIPH bit1=MSS bit2=CPU bit3=DBG "
        "bit4=FABRIC bit5=WDOG bit6=GPIO bit7=BUS bit8=SOFT)\n",
        mpfs_boot_reset_sr_snap);

#ifdef MPFS_DDR_INIT
    mpfs_ddr_bringup();
    mpfs_crypto_mpu_init();
#endif
#endif

#ifdef MPFS_SNVM_DUMP
    mpfs_snvm_dump(MPFS_SNVM_DUMP_FIRST, MPFS_SNVM_DUMP_COUNT);
#endif

#ifdef MPFS_SC_PROBE
    mpfs_sc_probe();
#endif

#ifdef SNVM_KEYSTORE_PROVISION
    /* One-time: write the compiled-in trust anchor into sNVM.  Stop on failure
     * so a provisioning run cannot look successful. */
    if (snvm_keystore_provision() != 0) {
        wolfBoot_printf("snvm provision: FAILED\n");
        wolfBoot_panic();
    }
#endif

#ifdef SNVM_ENCKEY_PROVISION
    /* One-time: store the PUF-wrapped image-encryption key in sNVM. */
    if (snvm_enckey_provision() != 0) {
        wolfBoot_printf("enckey provision: FAILED\n");
        wolfBoot_panic();
    }
#endif
#ifdef SNVM_GOLDEN_ENCKEY_PROVISION
    if (snvm_golden_enckey_provision() != 0) {
        wolfBoot_printf("golden enckey provision: FAILED\n");
        wolfBoot_panic();
    }
#endif

#if defined(MPFS_AMP_MEM_BASE) && defined(__WOLFBOOT)
    mpfs_amp_mem_check();
#endif

#ifdef EXT_FLASH
    if (qspi_init() != 0) {
        wolfBoot_printf("QSPI: Init failed\n");
    } else {
#if defined(TEST_EXT_FLASH) && defined(__WOLFBOOT)
        test_ext_flash();
#endif
#if defined(UART_QSPI_PROGRAM) && defined(__WOLFBOOT)
        qspi_uart_program();
#endif
    }
#endif /* EXT_FLASH */
}

/* System Controller Mailbox */

static int mpfs_scb_mailbox_busy(void)
{
    return (SCBCTRL_REG(SERVICES_SR_OFFSET) & SERVICES_SR_BUSY_MASK);
}

/* Once the OS runs, the mailbox is driven from ecalls, where a console
 * write could block on a UART the OS has reconfigured. */
static int mpfs_scb_quiet;

/* Raise a System Controller service.  index is the SERVICES_CR mailbox-offset
 * field, which carries the SPI directory index for the IAP services. */
static int mpfs_scb_start(uint8_t opcode, uint32_t index, const uint8_t *req,
    uint32_t req_len)
{
    uint32_t cmd, nwords, rem, i, v;
    int timeout;

    if (mpfs_scb_mailbox_busy()) {
        if (!mpfs_scb_quiet) {
            wolfBoot_printf("SCB mailbox busy\n");
        }
        return -2;
    }

    /* Write the request words into the mailbox (RMW for a ragged tail). */
    nwords = req_len / 4u;
    for (i = 0; i < nwords; i++) {
        v  =  (uint32_t)req[(i * 4u) + 0u];
        v |= ((uint32_t)req[(i * 4u) + 1u]) << 8;
        v |= ((uint32_t)req[(i * 4u) + 2u]) << 16;
        v |= ((uint32_t)req[(i * 4u) + 3u]) << 24;
        SCBMBOX_REG(i * 4u) = v;
    }
    rem = req_len - (nwords * 4u);
    if (rem > 0u) {
        v = SCBMBOX_REG(nwords * 4u);
        for (i = 0; i < rem; i++) {
            v &= ~(((uint32_t)0xFFu) << (i * 8u));
            v |= ((uint32_t)req[(nwords * 4u) + i]) << (i * 8u);
        }
        SCBMBOX_REG(nwords * 4u) = v;
    }

    /* Ensure mailbox writes land before the request is raised. */
    __asm__ volatile("fence w,w" ::: "memory");

    /* Command: opcode in [22:16] (SERVICES_CR_COMMAND_SHIFT), the mailbox
     * offset / SPI index in [15:7], REQ in bit 0. */
    cmd = (((uint32_t)(opcode & 0x7Fu)) << SERVICES_CR_COMMAND_SHIFT) |
          ((index & 0x1FFu) << SERVICES_CR_MBOX_SHIFT) |
          SERVICES_CR_REQ_MASK;
    SCBCTRL_REG(SERVICES_CR_OFFSET) = cmd;

    /* Wait for request bit to clear (command accepted). */
    timeout = MPFS_SCB_TIMEOUT;
    while ((SCBCTRL_REG(SERVICES_CR_OFFSET) & SERVICES_CR_REQ_MASK) &&
           (timeout > 0)) {
        timeout--;
    }
    if (timeout == 0) {
        if (!mpfs_scb_quiet) {
            wolfBoot_printf("SCB request timeout\n");
        }
        return -3;
    }
    return 0;
}

/* The 16-bit status of the service in progress. */
static int mpfs_scb_status(void)
{
    return (int)((SCBCTRL_REG(SERVICES_SR_OFFSET) >> SERVICES_SR_STATUS_SHIFT)
                 & 0xFFFFu);
}

/* Wait for completion.  Returns the service status (0 = success) or a negative
 * transport error, on the larger bound: nonce/PUF outlast an sNVM read. */
static int mpfs_scb_wait(void)
{
    int timeout = MPFS_SCB_BUSY_TIMEOUT;

    while (mpfs_scb_mailbox_busy() && (timeout > 0)) {
        timeout--;
    }
    if (timeout == 0) {
        if (!mpfs_scb_quiet) {
            wolfBoot_printf("SCB busy timeout\n");
        }
        return -4;
    }
    return mpfs_scb_status();
}

/* System Controller service, polling mode, mailbox word offset 0.  Returns the
 * 16-bit service status (0 = success) or a negative transport error. */
static int mpfs_scb_request(uint8_t opcode, const uint8_t *req,
    uint32_t req_len)
{
    int ret = mpfs_scb_start(opcode, 0, req, req_len);

    if (ret != 0) {
        return ret;
    }
    return mpfs_scb_wait();
}

/* Read len response bytes from the mailbox at byte offset off (mb word 0). */
static void mpfs_scb_read(uint8_t *out, uint32_t off, uint32_t len)
{
    uint32_t i;
    for (i = 0; i < len; i++) {
        out[i] = SCBMBOX_BYTE(off + i);
    }
}

#if defined(MPFS_SBI_VENDOR) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
/* SBI vendor extension served to the OS.  Everything here runs in an ecall on
 * one hart with interrupts off; the slow services are started, then polled. */

/* The mailbox is one resource for all harts.  Taken for the life of a
 * started service, released when SC_STATUS reports it complete. */
static volatile uint32_t sbi_scb_lock;
/* Set while a started (asynchronous) service owns the lock, so SC_STATUS
 * releases only that one and never a lock a synchronous call is holding. */
static volatile uint32_t sbi_scb_started;
/* GET_KEY purposes already handed out this boot, one bit each. */
static uint32_t sbi_key_served;

static int sbi_scb_trylock(void)
{
    return (__atomic_exchange_n(&sbi_scb_lock, 1U, __ATOMIC_ACQ_REL) == 0U);
}

static void sbi_scb_unlock(void)
{
    __atomic_store_n(&sbi_scb_lock, 0U, __ATOMIC_RELEASE);
}

/* The challenge seed and hash label behind each purpose.  The OS names a
 * purpose, never a challenge, so the PUF cannot be asked for the KEK. */
static const struct {
    unsigned long purpose;
    const char *seed;
    const char *label;
} sbi_key_purposes[] = {
    { SBI_WOLF_KEY_MRAM_LOG, "wolfBoot-mram-log-v1", "wolfBoot-mram-log-v1" },
    { SBI_WOLF_KEY_VARLOG,   "varlog",               "wolfLUKS-key-v1:varlog" },
};

/* Give a claimed serving back, so a request that never handed the key over
 * does not consume it. */
static void sbi_key_unclaim(unsigned int i)
{
    (void)__atomic_fetch_and(&sbi_key_served, ~(1U << i), __ATOMIC_ACQ_REL);
}

static long sbi_vendor_get_key(unsigned long purpose, unsigned long buf,
    unsigned long len)
{
    uint8_t key[SBI_WOLF_KEY_LEN];
    unsigned int i;
    int ret;

    for (i = 0; i < sizeof(sbi_key_purposes) / sizeof(sbi_key_purposes[0]);
            i++) {
        if (sbi_key_purposes[i].purpose == purpose) {
            break;
        }
    }
    if ((i == sizeof(sbi_key_purposes) / sizeof(sbi_key_purposes[0])) ||
            (len != SBI_WOLF_KEY_LEN)) {
        return SBI_ERR_INVALID_PARAM;
    }
    if (!sbi_smode_range_ok(buf, len)) {
        return SBI_ERR_INVALID_ADDRESS;
    }
    /* Claim the serving before deriving: a check here and a set at the end
     * would serve two harts at once.  The claim is given back on failure. */
    if ((__atomic_fetch_or(&sbi_key_served, 1U << i, __ATOMIC_ACQ_REL)
            & (1U << i)) != 0U) {
        return SBI_ERR_DENIED;
    }
    if (!sbi_scb_trylock()) {
        sbi_key_unclaim(i);
        return SBI_ERR_FAILED;
    }
    ret = mpfs_puf_purpose_key(sbi_key_purposes[i].seed,
        sbi_key_purposes[i].label, key);
    sbi_scb_unlock();
    if (ret != 0) {
        wc_ForceZero(key, sizeof(key));
        sbi_key_unclaim(i);
        return SBI_ERR_FAILED;
    }
    ret = sbi_copy_to_smode(buf, key, sizeof(key));
    wc_ForceZero(key, sizeof(key));
    if (ret != 0) {
        /* the caller never saw the key, so its one serving still stands */
        sbi_key_unclaim(i);
        return SBI_ERR_INVALID_ADDRESS;
    }
    return SBI_SUCCESS;
}

/* Served only when the OS cannot drive the mailbox itself: unfenced, its own
 * driver would race these requests. */
#ifdef MPFS_SCB_SMODE_DENY
#ifdef MPFS_SBI_SC_FLASH
/* The System Controller's SPI flash, served to the OS: under the mailbox fence
 * this is its only way to stage a bitstream.  The mailbox lock is held. */
int qspi_init(void);

#define SBI_SC_FLASH_UPGRADE_INDEX 1UL
#define SBI_SC_FLASH_BLANK_INDEX   2UL

static int sbi_sc_flash_ready;
static uint8_t sbi_sc_flash_buf[SBI_SMODE_BUF_MAX];
static uint32_t sbi_sc_flash_block[FLASH_SECTOR_SIZE / sizeof(uint32_t)];

static long sbi_sc_flash_take(void)
{
    if (!sbi_scb_trylock()) {
        return SBI_ERR_FAILED;
    }
    if (!sbi_sc_flash_ready) {
        if (qspi_init() != 0) {
            sbi_scb_unlock();
            return SBI_ERR_FAILED;
        }
        sbi_sc_flash_ready = 1;
    }
    return SBI_SUCCESS;
}

/* Inside the flash and clear of the directory block. */
static int sbi_sc_flash_range_ok(unsigned long off, unsigned long len)
{
    return (len != 0UL) && (off >= (unsigned long)FLASH_SECTOR_SIZE) &&
           (off <= (unsigned long)FLASH_DEVICE_SIZE) &&
           (len <= (unsigned long)FLASH_DEVICE_SIZE - off);
}

static long sbi_vendor_sc_flash_erase(unsigned long off, unsigned long len)
{
    long err;

    if (!sbi_sc_flash_range_ok(off, len) ||
        (len != (unsigned long)FLASH_SECTOR_SIZE) ||
        ((off & ((unsigned long)FLASH_SECTOR_SIZE - 1UL)) != 0UL)) {
        return SBI_ERR_INVALID_PARAM;
    }
    err = sbi_sc_flash_take();
    if (err != SBI_SUCCESS) {
        return err;
    }
    if (ext_flash_erase(off, (int)len) != (int)len) {
        err = SBI_ERR_FAILED;
    }
    sbi_scb_unlock();
    return err;
}

static long sbi_vendor_sc_flash_write(unsigned long off, unsigned long buf,
    unsigned long len)
{
    long err;

    if (!sbi_sc_flash_range_ok(off, len) || (len > SBI_SMODE_BUF_MAX)) {
        return SBI_ERR_INVALID_PARAM;
    }
    if (!sbi_smode_range_ok(buf, len)) {
        return SBI_ERR_INVALID_ADDRESS;
    }
    err = sbi_sc_flash_take();
    if (err != SBI_SUCCESS) {
        return err;
    }
    /* the bounce buffer is shared between harts: copy under the lock */
    if (sbi_copy_from_smode(sbi_sc_flash_buf, buf, len) != 0) {
        err = SBI_ERR_INVALID_ADDRESS;
    }
    else if (ext_flash_write(off, sbi_sc_flash_buf, (int)len) != (int)len) {
        err = SBI_ERR_FAILED;
    }
    sbi_scb_unlock();
    return err;
}

static long sbi_vendor_sc_flash_read(unsigned long off, unsigned long buf,
    unsigned long len)
{
    long err;

    if ((len == 0UL) || (len > SBI_SMODE_BUF_MAX) ||
        (off > (unsigned long)FLASH_DEVICE_SIZE) ||
        (len > (unsigned long)FLASH_DEVICE_SIZE - off)) {
        return SBI_ERR_INVALID_PARAM;
    }
    if (!sbi_smode_range_ok(buf, len)) {
        return SBI_ERR_INVALID_ADDRESS;
    }
    err = sbi_sc_flash_take();
    if (err != SBI_SUCCESS) {
        return err;
    }
    if (ext_flash_read(off, sbi_sc_flash_buf, (int)len) != (int)len) {
        err = SBI_ERR_FAILED;
    }
    else if (sbi_copy_to_smode(buf, sbi_sc_flash_buf, len) != 0) {
        err = SBI_ERR_INVALID_ADDRESS;
    }
    sbi_scb_unlock();
    return err;
}

/* Point directory entry 1 (upgrade) or 2 (blank) at an image offset.  Setting
 * upgrade also zeroes blank, as the OS driver does.  No write if unchanged. */
static long sbi_vendor_sc_flash_set_image(unsigned long index,
    unsigned long address)
{
    uint8_t *block = (uint8_t *)sbi_sc_flash_block;
    long err;

    if (((index != SBI_SC_FLASH_UPGRADE_INDEX) &&
         (index != SBI_SC_FLASH_BLANK_INDEX)) ||
        (address > (unsigned long)FLASH_DEVICE_SIZE)) {
        return SBI_ERR_INVALID_PARAM;
    }
    err = sbi_sc_flash_take();
    if (err != SBI_SUCCESS) {
        return err;
    }
    if (ext_flash_read(0, block, FLASH_SECTOR_SIZE) != FLASH_SECTOR_SIZE) {
        sbi_scb_unlock();
        return SBI_ERR_FAILED;
    }
    if ((sbi_sc_flash_block[index] == (uint32_t)address) &&
        ((index != SBI_SC_FLASH_UPGRADE_INDEX) ||
         (sbi_sc_flash_block[SBI_SC_FLASH_BLANK_INDEX] == 0U))) {
        sbi_scb_unlock();
        return SBI_SUCCESS;
    }
    sbi_sc_flash_block[index] = (uint32_t)address;
    if (index == SBI_SC_FLASH_UPGRADE_INDEX) {
        sbi_sc_flash_block[SBI_SC_FLASH_BLANK_INDEX] = 0U;
    }
    if ((ext_flash_erase(0, FLASH_SECTOR_SIZE) != FLASH_SECTOR_SIZE) ||
        (ext_flash_write(0, block, FLASH_SECTOR_SIZE) != FLASH_SECTOR_SIZE)) {
        err = SBI_ERR_FAILED;
    }
    sbi_scb_unlock();
    return err;
}
#endif /* MPFS_SBI_SC_FLASH */

static long sbi_vendor_sc_start(uint8_t opcode, uint32_t index,
    const uint8_t *req, uint32_t req_len)
{
    if (!sbi_scb_trylock()) {
        return SBI_ERR_FAILED;
    }
    if (mpfs_scb_start(opcode, index, req, req_len) != 0) {
        sbi_scb_unlock();
        return SBI_ERR_FAILED;
    }
    __atomic_store_n(&sbi_scb_started, 1U, __ATOMIC_RELEASE);
    return SBI_SUCCESS;
}

/* The IAP program and auto-update services restart the device on success,
 * so a return from here is the failure status. */
static long sbi_vendor_sc_run(uint8_t opcode, uint32_t index,
    unsigned long *val)
{
    /* Deliberately not sbi_vendor_sc_start(): that marks the lock as held by a
     * started service, and SC_STATUS on another hart releases such a lock as
     * soon as the mailbox reads idle - which happens while this call is still
     * inside mpfs_scb_wait().  A third hart could then take the lock and drive
     * the mailbox alongside this one, and the unlock below would drop its. */
    if (!sbi_scb_trylock()) {
        return SBI_ERR_FAILED;
    }
    if (mpfs_scb_start(opcode, index, NULL, 0) != 0) {
        sbi_scb_unlock();
        return SBI_ERR_FAILED;
    }
    *val = (unsigned long)mpfs_scb_wait();
    sbi_scb_unlock();
    return SBI_ERR_FAILED;
}
#endif

long sbi_hal_vendor_ecall(unsigned long fid, unsigned long *regs,
    unsigned long *val)
{
    unsigned long a0 = regs[SBI_REG_A0];
    unsigned long a1 = regs[SBI_REG_A1];
    unsigned long a2 = regs[SBI_REG_A2];
    long err;

    mpfs_scb_quiet = 1;
    switch (fid) {
    case SBI_WOLF_FID_GET_VERSION:
        *val = SBI_WOLF_VERSION;
        err = SBI_SUCCESS;
        break;
    case SBI_MCHP_FID_HSS_REBOOT:
        SYSREG_MSS_RESET_CR = 0xDEAD;
        while (1) { }
    case SBI_WOLF_FID_GET_SERIAL: {
        uint8_t serial[DEVICE_SERIAL_NUMBER_SIZE];
        int ret;

        if (a1 < sizeof(serial)) {
            err = SBI_ERR_INVALID_PARAM;
            break;
        }
        if (!sbi_smode_range_ok(a0, sizeof(serial))) {
            err = SBI_ERR_INVALID_ADDRESS;
            break;
        }
        if (!sbi_scb_trylock()) {
            err = SBI_ERR_FAILED;
            break;
        }
        ret = mpfs_read_serial_number(serial);
        sbi_scb_unlock();
        if (ret != 0) {
            err = SBI_ERR_FAILED;
            break;
        }
        err = (sbi_copy_to_smode(a0, serial, sizeof(serial)) == 0) ?
            SBI_SUCCESS : SBI_ERR_INVALID_ADDRESS;
        break;
    }
    case SBI_WOLF_FID_GET_KEY:
        err = sbi_vendor_get_key(a0, a1, a2);
        break;
#ifdef MPFS_SCB_SMODE_DENY
    case SBI_WOLF_FID_DIGEST_CHECK: {
        uint8_t req[4];

        req[0] = (uint8_t)a0;
        req[1] = (uint8_t)(a0 >> 8);
        req[2] = (uint8_t)(a0 >> 16);
        req[3] = (uint8_t)(a0 >> 24);
        err = sbi_vendor_sc_start(SYS_SERV_CMD_DIGEST_CHECK, 0, req,
            sizeof(req));
        break;
    }
    case SBI_WOLF_FID_IAP_AUTHENTICATE:
        err = sbi_vendor_sc_start(SYS_SERV_CMD_IAP_IMAGE_AUTH,
            (uint32_t)a0, NULL, 0);
        break;
    case SBI_WOLF_FID_IAP_VERIFY:
        err = sbi_vendor_sc_start(SYS_SERV_CMD_IAP_VERIFY_IDX,
            (uint32_t)a0, NULL, 0);
        break;
    case SBI_WOLF_FID_IAP_PROGRAM:
        err = sbi_vendor_sc_run(SYS_SERV_CMD_IAP_PROGRAM_IDX, (uint32_t)a0,
            val);
        break;
    case SBI_WOLF_FID_AUTO_UPDATE:
        err = sbi_vendor_sc_run(SYS_SERV_CMD_AUTO_UPDATE, 0, val);
        break;
#ifdef MPFS_SBI_SC_FLASH
    case SBI_WOLF_FID_SC_FLASH_ERASE:
        err = sbi_vendor_sc_flash_erase(a0, a1);
        break;
    case SBI_WOLF_FID_SC_FLASH_WRITE:
        err = sbi_vendor_sc_flash_write(a0, a1, a2);
        break;
    case SBI_WOLF_FID_SC_FLASH_READ:
        err = sbi_vendor_sc_flash_read(a0, a1, a2);
        break;
    case SBI_WOLF_FID_SC_FLASH_SET_IMAGE:
        err = sbi_vendor_sc_flash_set_image(a0, a1);
        break;
#endif
    case SBI_WOLF_FID_SC_STATUS:
        if (mpfs_scb_mailbox_busy()) {
            err = SBI_ERR_ALREADY_STARTED;
            break;
        }
        *val = (unsigned long)mpfs_scb_status() |
            ((unsigned long)SCBMBOX_REG(4) << 32);
        /* A synchronous service also leaves the mailbox idle between its
         * own requests; release only the lock a started service holds. */
        if (__atomic_exchange_n(&sbi_scb_started, 0U, __ATOMIC_ACQ_REL)
                != 0U) {
            sbi_scb_unlock();
        }
        err = SBI_SUCCESS;
        break;
#else
    case SBI_WOLF_FID_DIGEST_CHECK:
    case SBI_WOLF_FID_IAP_AUTHENTICATE:
    case SBI_WOLF_FID_IAP_VERIFY:
    case SBI_WOLF_FID_IAP_PROGRAM:
    case SBI_WOLF_FID_AUTO_UPDATE:
    case SBI_WOLF_FID_SC_FLASH_ERASE:
    case SBI_WOLF_FID_SC_FLASH_WRITE:
    case SBI_WOLF_FID_SC_FLASH_READ:
    case SBI_WOLF_FID_SC_FLASH_SET_IMAGE:
    case SBI_WOLF_FID_SC_STATUS:
        err = SBI_ERR_DENIED;
        break;
#endif
    default:
        err = SBI_ERR_NOT_SUPPORTED;
        break;
    }
    mpfs_scb_quiet = 0;
    (void)a2;
    return err;
}
#endif /* MPFS_SBI_VENDOR && WOLFBOOT_MMODE_SMODE_BOOT */

/* Read 16-byte device serial number via SCB system service (opcode 0x00). */
int mpfs_read_serial_number(uint8_t *serial)
{
    int ret;

    if (serial == NULL) {
        return -1;
    }
    ret = mpfs_scb_request(SYS_SERV_CMD_SERIAL_NUMBER, NULL, 0);
    if (ret == 0) {
        mpfs_scb_read(serial, 0, DEVICE_SERIAL_NUMBER_SIZE);
    }
    return ret;
}

int mpfs_snvm_read(uint8_t module, const uint8_t *usk, uint8_t *admin,
    uint8_t *data, uint16_t data_len)
{
    uint8_t frame[16];
    int ret, i;

    if ((data == NULL) || (module >= MPFS_SNVM_MODULE_MAX)) {
        return -1;
    }
    if ((data_len != MPFS_SNVM_AUTH_DATA_LEN) &&
        (data_len != MPFS_SNVM_PLAIN_DATA_LEN)) {
        return -1;
    }
    if ((data_len == MPFS_SNVM_AUTH_DATA_LEN) && (usk == NULL)) {
        return -1;
    }

    for (i = 0; i < (int)sizeof(frame); i++) {
        frame[i] = 0;
    }
    frame[0] = module;                       /* bytes 1..3 reserved (0) */
    if (data_len == MPFS_SNVM_AUTH_DATA_LEN) {
        for (i = 0; i < MPFS_SNVM_USK_LEN; i++) {
            frame[4 + i] = usk[i];
        }
    }

    ret = mpfs_scb_request(SYS_SERV_CMD_SNVM_READ, frame, sizeof(frame));
    if (ret != 0) {
        /* A refusal still returns the admin word, the only way to tell a page
         * held as a client from one never configured (that reads back zero). */
        if (admin != NULL) {
            mpfs_scb_read(admin, MPFS_SNVM_READ_RET_OFFSET,
                MPFS_SNVM_ADMIN_LEN);
        }
        return ret;
    }

    /* Response: 4 admin bytes then data_len data bytes at READ_RET_OFFSET. */
    if (admin != NULL) {
        mpfs_scb_read(admin, MPFS_SNVM_READ_RET_OFFSET, MPFS_SNVM_ADMIN_LEN);
    }
    mpfs_scb_read(data, MPFS_SNVM_READ_RET_OFFSET + MPFS_SNVM_ADMIN_LEN,
        data_len);
    return 0;
}

int mpfs_snvm_write(uint8_t format, uint8_t module, const uint8_t *data,
    const uint8_t *usk)
{
    uint8_t frame[256];
    uint32_t datalen, total;
    int i;

    if ((data == NULL) || (module >= MPFS_SNVM_MODULE_MAX)) {
        return -1;
    }
    if (format == SYS_SERV_CMD_SNVM_WRITE_PLAIN) {
        datalen = MPFS_SNVM_PLAIN_DATA_LEN;
        total = 4u + MPFS_SNVM_PLAIN_DATA_LEN;                 /* 256 */
    }
    else if ((format == SYS_SERV_CMD_SNVM_WRITE_AUTH) ||
             (format == SYS_SERV_CMD_SNVM_WRITE_CIPHER)) {
        if (usk == NULL) {
            return -1;
        }
        datalen = MPFS_SNVM_AUTH_DATA_LEN;
        total = 4u + MPFS_SNVM_AUTH_DATA_LEN + MPFS_SNVM_USK_LEN; /* 252 */
    }
    else {
        return -1;
    }

    for (i = 0; i < (int)sizeof(frame); i++) {
        frame[i] = 0;
    }
    frame[0] = module;                       /* bytes 1..3 reserved (0) */
    for (i = 0; i < (int)datalen; i++) {
        frame[4 + i] = data[i];
    }
    if (datalen == MPFS_SNVM_AUTH_DATA_LEN) {
        for (i = 0; i < MPFS_SNVM_USK_LEN; i++) {
            frame[4 + MPFS_SNVM_AUTH_DATA_LEN + i] = usk[i];
        }
    }

    return mpfs_scb_request(format, frame, total);
}

int mpfs_puf_emulation(const uint8_t *challenge, uint8_t op_type,
    uint8_t *response)
{
    uint8_t frame[20];
    int ret, i;

    if ((challenge == NULL) || (response == NULL)) {
        return -1;
    }
    for (i = 0; i < (int)sizeof(frame); i++) {
        frame[i] = 0;
    }
    frame[0] = op_type;                      /* bytes 1..3 reserved (0) */
    for (i = 0; i < MPFS_PUF_CHALLENGE_LEN; i++) {
        frame[4 + i] = challenge[i];
    }

    ret = mpfs_scb_request(SYS_SERV_CMD_PUF_EMULATION, frame, sizeof(frame));
    if (ret == 0) {
        mpfs_scb_read(response, MPFS_PUF_RET_OFFSET, MPFS_PUF_RESPONSE_LEN);
    }
    return ret;
}

int mpfs_nonce(uint8_t *nonce)
{
    int ret;

    if (nonce == NULL) {
        return -1;
    }
    ret = mpfs_scb_request(SYS_SERV_CMD_NONCE, NULL, 0);
    if (ret == 0) {
        mpfs_scb_read(nonce, 0, MPFS_NONCE_LEN);
    }
    return ret;
}


/* Linux kernel command line arguments */
/* Must stay below the fdt.h include: the LINUX_BOOTARGS_OVERRIDE default
 * there keys off build-supplied macros only, not this fallback. */
#ifndef LINUX_BOOTARGS
#ifndef LINUX_BOOTARGS_ROOT
/* wolfBoot SD layout (docs/PolarFire.md): p1=boot FIT,
 * p2=update, p3=rootfs. */
#define LINUX_BOOTARGS_ROOT "/dev/mmcblk0p3"
#endif

#define LINUX_BOOTARGS \
    "earlycon=sbi root="LINUX_BOOTARGS_ROOT" rootwait uio_pdrv_genirq.of_id=generic-uio"
#endif

/* Microchip OUI (Organizationally Unique Identifier) for MAC address */
#define MICROCHIP_OUI_0 0x00
#define MICROCHIP_OUI_1 0x04
#define MICROCHIP_OUI_2 0xA3

static int mpfs_dts_fixup_inplace(void* dts_addr, uint32_t capacity)
{
    fdt_ctx ctx;
    int off, ret;
#ifdef MPFS_AMP_MEM_BASE
    uint64_t amp_off;
    int w;
#endif
    uint8_t device_serial_number[DEVICE_SERIAL_NUMBER_SIZE];
    uint8_t mac_addr[6];
#if defined(MPFS_DDR_INIT) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
    /* Watchdog nodes are disabled: the OS driver arms them at probe and
     * nothing in the default image pings them.  See MPFS_WDT_NODES_KEEP. */
    static const char *const cpu_off[] = {
        /* The PMP fences S-mode off it: the OS driver would fault at probe. */
        "dma-controller@3000000",
#ifndef MPFS_WDT_NODES_KEEP
        "watchdog@20001000", "watchdog@20101000", "watchdog@20103000",
        "watchdog@20105000", "watchdog@20107000",
#endif
#ifdef MPFS_SCB_SMODE_DENY
        /* PMP fences S-mode off the System Controller mailbox: the OS
         * drivers for it would only fault. */
        "mailbox@37020800", "spi@37020100", "syscontroller",
#endif
    };
    unsigned int i;
#endif

    /* Validate the blob against the window it actually occupies. */
    ret = fdt_open(&ctx, dts_addr, capacity);
    if (ret != 0) {
        wolfBoot_printf("FDT: Invalid header! %d\n", ret);
        return ret;
    }

    wolfBoot_printf("FDT: Size %d\n", (int)fdt_size(&ctx));

    /* Reserve free space to allow adding/modifying properties.
     * Sizing comes from WOLFBOOT_FDT_FIXUP_HEADROOM in include/fdt.h. */
    ret = fdt_grow(&ctx, WOLFBOOT_FDT_FIXUP_HEADROOM);
    if (ret != 0) {
        wolfBoot_printf("FDT: No headroom for fixups (%d)\n", ret);
        return ret;
    }

    /* Later fixups (watchdog disable, serial number) must run even if the
     * bootargs fixup fails, so log and continue rather than return. */
    ret = fdt_fixup_bootargs(&ctx, LINUX_BOOTARGS, LINUX_BOOTARGS_OVERRIDE);
    if (ret < 0) {
        wolfBoot_printf("FDT: Failed to set bootargs (%d)\n", ret);
    }
#ifdef WOLFBOOT_UPDATE_DISK
    (void)wolfBoot_disk_dts_fixup(&ctx);
#endif
#ifdef MPFS_AMP_MEM_BASE
#if (MPFS_AMP_MEM_SIZE) == 0
#error MPFS_AMP_MEM_SIZE must be non-zero
#endif
    /* HSS passes the payload no dtb and does not fence another domain's
     * memory off from it, so the OS learns of the AMP hart's region here. */
    ret = fdt_add_mem_rsv(&ctx, (uint64_t)MPFS_AMP_MEM_BASE,
                          (uint64_t)MPFS_AMP_MEM_SIZE);
    /* The same DDR through every other window, any of which can sit in a
     * memory bank. */
    amp_off = mpfs_ddr_offset((uint64_t)MPFS_AMP_MEM_BASE);
    for (w = 0; ret == 0 && amp_off != MPFS_DDR_NO_OFFSET &&
            w < MPFS_DDR_NUM_WINDOWS; w++) {
        uint64_t a = mpfs_ddr_window_addr(w, amp_off);
        if (a != 0 && a != (uint64_t)MPFS_AMP_MEM_BASE) {
            ret = fdt_add_mem_rsv(&ctx, a, (uint64_t)MPFS_AMP_MEM_SIZE);
        }
    }
    if (ret != 0) {
        /* Linux would overwrite the running AMP image. */
        wolfBoot_printf("FDT: Failed to reserve AMP memory (%d)\n", ret);
        wolfBoot_panic();
    }
    wolfBoot_printf("FDT: Reserved AMP memory 0x%lx, size 0x%lx\n",
        (unsigned long)MPFS_AMP_MEM_BASE, (unsigned long)MPFS_AMP_MEM_SIZE);
#endif
#ifdef MPFS_AMP_HART
    /* Keeps Linux from trying to start the AMP hart through SBI HSM. */
    off = fdt_find_node_offset(&ctx, -1, MPFS_AMP_CPU_NODE);
    if (off >= 0) {
        ret = fdt_fixup_str(&ctx, off, MPFS_AMP_CPU_NODE, "status",
                            "disabled");
    }
    if (off < 0 || ret != 0) {
        wolfBoot_printf("FDT: Failed to disable %s\n", MPFS_AMP_CPU_NODE);
    }
#endif

#if defined(MPFS_DDR_INIT) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
    /* Before the serial-number read, so it still runs if that fails.  The
     * /memory and cpu@ nodes are left alone; see docs/PolarFire.md. */
    for (i = 0; i < sizeof(cpu_off) / sizeof(cpu_off[0]); i++) {
        off = fdt_find_node_offset(&ctx, -1, cpu_off[i]);
        if (off >= 0) {
            ret = fdt_fixup_str(&ctx, off, cpu_off[i], "status",
                                "disabled");
            if (ret != 0) {
                wolfBoot_printf("FDT: Failed to disable %s (%d)\n",
                                cpu_off[i], ret);
            }
        }
        else {
            wolfBoot_printf("FDT: %s not found\n", cpu_off[i]);
        }
    }
#endif /* MPFS_DDR_INIT && WOLFBOOT_MMODE_SMODE_BOOT */

    /* Read device serial number from system controller */
    ret = mpfs_read_serial_number(device_serial_number);
    if (ret != 0) {
        wolfBoot_printf("FDT: Failed to read serial number (%d)\n", ret);
        /* Continue without setting MAC addresses */
        return 0;
    }

    wolfBoot_printf("FDT: Device serial: %02x%02x%02x%02x-%02x%02x%02x%02x-"
                    "%02x%02x%02x%02x-%02x%02x%02x%02x\n",
        device_serial_number[15], device_serial_number[14],
        device_serial_number[13], device_serial_number[12],
        device_serial_number[11], device_serial_number[10],
        device_serial_number[9],  device_serial_number[8],
        device_serial_number[7],  device_serial_number[6],
        device_serial_number[5],  device_serial_number[4],
        device_serial_number[3],  device_serial_number[2],
        device_serial_number[1],  device_serial_number[0]);

    /* Build MAC address: Microchip OUI + lower 3 bytes of serial number
     * Format: {0x00, 0x04, 0xA3, serial[2], serial[1], serial[0]} */
    mac_addr[0] = MICROCHIP_OUI_0;
    mac_addr[1] = MICROCHIP_OUI_1;
    mac_addr[2] = MICROCHIP_OUI_2;
    mac_addr[3] = device_serial_number[2];
    mac_addr[4] = device_serial_number[1];
    mac_addr[5] = device_serial_number[0];

    wolfBoot_printf("FDT: MAC0 = %02x:%02x:%02x:%02x:%02x:%02x\n",
        mac_addr[0], mac_addr[1], mac_addr[2],
        mac_addr[3], mac_addr[4], mac_addr[5]);

    /* Set local-mac-address for ethernet@20110000 (mac0) */
    off = fdt_find_node_offset(&ctx, -1, "ethernet@20110000");
    if (off >= 0) {
        ret = fdt_setprop(&ctx, off, "local-mac-address", mac_addr, 6);
        if (ret != 0) {
            wolfBoot_printf("FDT: Failed to set mac0 address (%d)\n", ret);
        }
    }
    else {
        wolfBoot_printf("FDT: ethernet@20110000 not found\n");
    }

    /* Set local-mac-address for ethernet@20112000 (mac1)
     * Use MAC address + 1 for the second interface */
    mac_addr[5] = device_serial_number[0] + 1;

    wolfBoot_printf("FDT: MAC1 = %02x:%02x:%02x:%02x:%02x:%02x\n",
        mac_addr[0], mac_addr[1], mac_addr[2],
        mac_addr[3], mac_addr[4], mac_addr[5]);

    off = fdt_find_node_offset(&ctx, -1, "ethernet@20112000");
    if (off >= 0) {
        ret = fdt_setprop(&ctx, off, "local-mac-address", mac_addr, 6);
        if (ret != 0) {
            wolfBoot_printf("FDT: Failed to set mac1 address (%d)\n", ret);
        }
    }
    else {
        wolfBoot_printf("FDT: ethernet@20112000 not found\n");
    }

    return 0;
}

#ifdef MPFS_AMP_MEM_BASE
/* No FIT subimage but the AMP image itself may reach the AMP memory, through
 * either DDR window. */
int wolfBoot_fit_check_dest(void *dst, uint32_t len)
{
    if (!mpfs_amp_loading &&
            mpfs_ddr_overlaps((uint64_t)(uintptr_t)dst, (uint64_t)len,
                (uint64_t)MPFS_AMP_MEM_BASE, (uint64_t)MPFS_AMP_MEM_SIZE)) {
        wolfBoot_printf("FIT: load at %p overlaps the AMP memory\n", dst);
        return -1;
    }
    return 0;
}

int wolfBoot_fit_memcpy(void *dst, const void *src, uint32_t len)
{
    if (wolfBoot_fit_check_dest(dst, len) != 0) {
        return -1;
    }
    memcpy(dst, src, len);
    return 0;
}

/* Caps a gzip subimage's inflate window below the AMP memory. */
uintptr_t wolfBoot_fit_dest_limit(const void *load)
{
    if (mpfs_amp_loading) {
        return 0;
    }
    return (uintptr_t)mpfs_ddr_next_start((uint64_t)(uintptr_t)load,
        (uint64_t)MPFS_AMP_MEM_BASE);
}
#endif

/* Overrides the weak no-op hal_dts_fixup so FDT-enabled builds get the
 * fixups above. */
int hal_dts_fixup(void* dts_addr, uint32_t capacity)
{
    int ret;

    if (dts_addr == NULL) {
        return -1;
    }
    ret = mpfs_dts_fixup_inplace(dts_addr, capacity);
#ifdef MPFS_AMP_MEM_BASE
    /* A pass that gave up before the reservation leaves the AMP image
     * unprotected, so it must not boot. */
    if (ret != 0) {
        wolfBoot_printf("FDT: AMP memory not reserved\n");
        wolfBoot_panic();
    }
#endif
    return ret;
}

void hal_prepare_boot(void)
{
#ifdef WOLFBOOT_RISCV_MMODE
#ifndef WOLFBOOT_MMODE_SMODE_BOOT
    /* Hand the application a full window.  Nothing else needs restoring:
     * TIME, MVRP and TRIGGER keep their design-time values throughout. */
    MSS_WDT_REFRESH(MSS_WDT_E51_BASE) = 0xDEADC0DEU;
#else
    /* One final refresh so the OS inherits a full window; its watchdog driver
     * hangs at probe on an already-tripped watchdog. */
    MSS_WDT_REFRESH(MSS_WDT_E51_BASE) = 0xDEADC0DEU;
    MSS_WDT_REFRESH(MSS_WDT_U54_1_BASE) = 0xDEADC0DEU;
    MSS_WDT_REFRESH(MSS_WDT_U54_2_BASE) = 0xDEADC0DEU;
    MSS_WDT_REFRESH(MSS_WDT_U54_3_BASE) = 0xDEADC0DEU;
    MSS_WDT_REFRESH(MSS_WDT_U54_4_BASE) = 0xDEADC0DEU;

    /* Hand the OS a clean SD controller: leftover state makes its re-init and
     * tuning intermittently fail ("Waiting for root device"). */
#if defined(DISK_SDCARD) || defined(DISK_EMMC)
    sdhci_shutdown();
#endif
#endif
#endif
}

void RAMFUNCTION hal_flash_unlock(void)
{

}

void RAMFUNCTION hal_flash_lock(void)
{

}

int RAMFUNCTION hal_flash_write(uint32_t address, const uint8_t *data, int len)
{
    (void)address;
    (void)data;
    (void)len;
    return 0;
}

int RAMFUNCTION hal_flash_erase(uint32_t address, int len)
{
    (void)address;
    (void)len;
    return 0;
}


/* Wait for SCB register bits to clear, with timeout */
static int mpfs_scb_wait_clear(uint32_t reg_offset, uint32_t mask,
    uint32_t timeout)
{
    while ((SCBCTRL_REG(reg_offset) & mask) && --timeout)
        ;
    return (timeout == 0) ? -1 : 0;
}

/* A refresh above MVRP is the forbidden window and resets the chip, so each
 * watchdog is tested.  An S-mode build with MPFS_WDT_NODES_KEEP refreshes
 * none: the first write locks TIME, MVRP and TRIGGER until reset, and the OS
 * watchdog driver has to program them at probe. */
void mpfs_wdt_pet_all(void)
{
#if defined(WOLFBOOT_RISCV_MMODE) || !defined(MPFS_WDT_NODES_KEEP)
    unsigned long b;
    unsigned int i;

    for (i = 0; i < MPFS_NUM_HARTS; i++) {
        b = mpfs_wdt_bases[i];
        if ((MSS_WDT_STATUS(b) & MSS_WDT_STAT_FORBIDDEN) == 0U) {
            MSS_WDT_REFRESH(b) = 0xDEADC0DEU;
        }
    }
#endif
}

#if defined(EXT_FLASH) || defined(MPFS_SBI_SC_FLASH)
/* MSS QSPI (0x21000000) and SC QSPI (0x37020100) are both CoreQSPI v2 with
 * identical register layouts; MPFS_SC_SPI picks one by changing QSPI_BASE. */

/* Microsecond delay using RISC-V time CSR (1 MHz tick rate) */
#ifndef WOLFBOOT_RISCV_MMODE
static void udelay(uint32_t us)
{
    uint64_t start = csr_read(time);
    while ((uint64_t)(csr_read(time) - start) < us)
        ;
}
#endif
static int qspi_transfer_block(uint8_t read_mode, const uint8_t *cmd,
                                uint32_t cmd_len, uint8_t *data,
                                uint32_t data_len, uint8_t dummy_cycles);
static int qspi_read_id(uint8_t *id_buf);
static int qspi_enter_4byte_mode(void);

/* Spin until a STATUS bit is set.  Call it through QSPI_WAIT, which keeps the
 * stage names out of the binary unless DEBUG_QSPI is on. */
static int qspi_wait_status(uint32_t bit, uint32_t tries, const char *what)
{
    while (!(QSPI_STATUS & bit) && --tries)
        ;
    if (tries == 0) {
#ifdef DEBUG_QSPI
        wolfBoot_printf("QSPI: %s timeout, status=0x%x\n", what, QSPI_STATUS);
#else
        (void)what;
#endif
        return -1;
    }
    return 0;
}

#ifdef DEBUG_QSPI
#define QSPI_WAIT(bit, tries, what) qspi_wait_status((bit), (tries), (what))
#else
#define QSPI_WAIT(bit, tries, what) qspi_wait_status((bit), (tries), NULL)
#endif

static void qspi_flash_wakeup(void)
{
    uint8_t cmd = 0xAB;  /* Release from Deep Power-Down */
    qspi_transfer_block(QSPI_MODE_WRITE, &cmd, 1, NULL, 0, 0);
    udelay(10); /* tRES1, 3us typ */
}

int qspi_init(void)
{
    uint8_t id[3];

#ifdef MPFS_SC_SPI
    wolfBoot_printf("QSPI: Using SC QSPI Controller (0x%x)\n", QSPI_BASE);

    /* Wait for system controller to finish any pending operations before
     * taking direct control of the SC QSPI peripheral */
    mpfs_scb_wait_clear(SERVICES_SR_OFFSET, SERVICES_SR_BUSY_MASK,
        QSPI_TIMEOUT_TRIES);

#ifdef DEBUG_QSPI
    wolfBoot_printf("QSPI: Initial CTRL=0x%x, STATUS=0x%x, DIRECT=0x%x\n",
        QSPI_CONTROL, QSPI_STATUS, QSPI_DIRECT);
#endif

    /* The System Controller may have left XIP enabled */
    QSPI_DIRECT = 0;
#else
    wolfBoot_printf("QSPI: Using MSS QSPI Controller (0x%x)\n", QSPI_BASE);

    SYSREG_SUBBLK_CLOCK_CR |= SYSREG_SUBBLK_CLOCK_CR_QSPI;
    udelay(1);
    SYSREG_SOFT_RESET_CR &= ~SYSREG_SOFT_RESET_CR_QSPI;
    udelay(10);
#endif

    QSPI_CONTROL = 0;
    QSPI_IEN = 0;
    /* CLKIDLE + SAMPLE_SCK is SPI mode 3 */
    QSPI_CONTROL =
        (MPFS_QSPI_CLK_DIV << QSPI_CTRL_CLKRATE_OFFSET) |
        QSPI_CTRL_CLKIDLE |
        QSPI_CTRL_SAMPLE_SCK |
        QSPI_CTRL_EN;

    if (QSPI_WAIT(QSPI_STATUS_READY, QSPI_TIMEOUT_TRIES, "init") != 0) {
        wolfBoot_printf("QSPI: Controller not ready\n");
        return -1;
    }

    qspi_flash_wakeup();

    if (qspi_read_id(id) == 0) {
        wolfBoot_printf("QSPI: Flash ID = 0x%02x 0x%02x 0x%02x\n",
            id[0], id[1], id[2]);
    }

    /* 4-byte addressing for flash larger than 16 MB */
    qspi_enter_4byte_mode();

    return 0;
}

/* Polled transfer, after MSS_QSPI_polled_transfer_block.  cmd holds the opcode
 * and address bytes; dummy_cycles sit between the command and data phases. */
static int qspi_transfer_block(uint8_t read_mode, const uint8_t *cmd,
                               uint32_t cmd_len, uint8_t *data,
                               uint32_t data_len, uint8_t dummy_cycles)
{
    uint32_t total_bytes = cmd_len + data_len;
    uint32_t frames;
    uint32_t i;
    uint32_t step;
    uint32_t timeout;
    uint32_t frame_cmd;
    uint32_t rx_word;
    int word_read;

    if (QSPI_WAIT(QSPI_STATUS_READY, QSPI_TIMEOUT_TRIES, "READY") != 0) {
        return -1;
    }

    /* Discard anything a previous transfer left in the RX FIFO. */
    timeout = QSPI_TIMEOUT_TRIES;
    while ((QSPI_STATUS & QSPI_STATUS_RXAVAIL) && --timeout) {
        (void)QSPI_RX_DATA;
    }

    /* Writes go wholly in the command phase (CMDBYTES = TOTALBYTES): the data
     * phase shifts TX FIFO output on writes, rotating the programmed page. */
    frame_cmd = read_mode ? cmd_len : total_bytes;
    /* FWORD counts RXAVAIL in 32-bit words, so a read polls STATUS once per
     * four bytes.  It needs a whole number of words in the data phase. */
    word_read = (read_mode && data_len >= 4u && (data_len & 3u) == 0u) ? 1 : 0;
    frames = ((total_bytes & 0xFFFF) << QSPI_FRAMES_TOTALBYTES_OFFSET) |
                ((frame_cmd & 0x1FF) << QSPI_FRAMES_CMDBYTES_OFFSET) |
                ((dummy_cycles & 0xF) << QSPI_FRAMES_IDLE_OFFSET) |
                (word_read ? (1u << QSPI_FRAMES_FWORD_OFFSET)
                           : (1u << QSPI_FRAMES_FBYTE_OFFSET));

    QSPI_FRAMES = frames;

    /* TXAVAIL is the only FIFO-space flag; v2 has no TXFULL.  The fence stops
     * RVWMO leaving the store posted, which would stale the next STATUS. */
    for (i = 0; i < cmd_len; i++) {
        if (QSPI_WAIT(QSPI_STATUS_TXAVAIL, QSPI_TIMEOUT_TRIES,
                "TX cmd") != 0) {
            return -2;
        }
        QSPI_TX_DATA = cmd[i];
        QSPI_IO_FENCE();
    }

    if (read_mode) {
        step = word_read ? 4u : 1u;
        for (i = 0; i < data_len; i += step) {
            if (QSPI_WAIT(QSPI_STATUS_RXAVAIL, QSPI_RX_TIMEOUT_TRIES,
                    "RX data") != 0) {
                return -3;
            }
            if (word_read) {
                /* data is not guaranteed word-aligned, so store bytewise;
                 * the saving is in the polling and the FIFO accesses. */
                rx_word = QSPI_X4_RX_DATA;
                data[i]     = (uint8_t)(rx_word & 0xFFu);
                data[i + 1] = (uint8_t)((rx_word >> 8) & 0xFFu);
                data[i + 2] = (uint8_t)((rx_word >> 16) & 0xFFu);
                data[i + 3] = (uint8_t)((rx_word >> 24) & 0xFFu);
            }
            else {
                data[i] = QSPI_RX_DATA;
            }
        }
        if (QSPI_WAIT(QSPI_STATUS_RXDONE, QSPI_RX_TIMEOUT_TRIES,
                "RXDONE") != 0) {
            return -5;
        }
    }
    else {
        /* Any gap here underflows the FIFO: CoreQSPI keeps clocking. */
        for (i = 0; i < data_len; i++) {
            if (QSPI_WAIT(QSPI_STATUS_TXAVAIL, QSPI_TIMEOUT_TRIES,
                    "TX data") != 0) {
                return -4;
            }
            QSPI_TX_DATA = data[i];
            QSPI_IO_FENCE();
        }
        if (QSPI_WAIT(QSPI_STATUS_TXDONE, QSPI_TIMEOUT_TRIES,
                "TXDONE") != 0) {
            return -5;
        }
    }

#ifdef DEBUG_QSPI
    wolfBoot_printf("QSPI: cmd[0]=0x%x, cmd_len=%d, data_len=%d, frames=0x%x\n",
        cmd[0], cmd_len, data_len, frames);
#endif

    return 0;
}

/* Read JEDEC ID from flash */
static int qspi_read_id(uint8_t *id_buf)
{
    uint8_t cmd = QSPI_CMD_READ_ID_OPCODE;
    return qspi_transfer_block(QSPI_MODE_READ, &cmd, 1, id_buf, 3, 0);
}

/* Send Write Enable command */
static int qspi_write_enable(void)
{
    uint8_t cmd = QSPI_CMD_WRITE_ENABLE_OPCODE;
    return qspi_transfer_block(QSPI_MODE_WRITE, &cmd, 1, NULL, 0, 0);
}

/* Wait for flash to be ready (poll status register) */
static int qspi_wait_ready(uint32_t timeout_ms)
{
    uint8_t cmd = QSPI_CMD_READ_STATUS_OPCODE;
    uint8_t status;
    uint32_t count = 0;
    uint32_t max_count = timeout_ms * 1000;  /* Rough timing */
    int ret;

    do {
        ret = qspi_transfer_block(QSPI_MODE_READ, &cmd, 1, &status, 1, 0);
        if (ret != 0) {
            return ret;  /* Propagate transfer error */
        }
        if (!(status & 0x01)) {  /* Bit 0 = WIP (Write In Progress) */
            return 0;  /* Ready */
        }
        count++;
    } while (count < max_count);

    return -1;  /* Timeout */
}

/* Enter 4-byte addressing mode (required for >32MB flash) */
static int qspi_enter_4byte_mode(void)
{
    uint8_t cmd = QSPI_CMD_ENTER_4BYTE_MODE;
    return qspi_transfer_block(QSPI_MODE_WRITE, &cmd, 1, NULL, 0, 0);
}

/* Read from QSPI flash (4-byte addressing) */
static int qspi_flash_read(uint32_t address, uint8_t *data, uint32_t len)
{
    /* total_bytes is 16-bit and the command takes 5; round down to whole words
     * so a bulk read stays on the word-mode FIFO path. */
    const uint32_t max_chunk = (0xFFFFu - 5u) & ~3u;
    uint8_t cmd[5];
    uint32_t remaining = len;
    uint32_t chunk_len;
    int ret;

    while (remaining > 0) {
        chunk_len = (remaining > max_chunk) ? max_chunk : remaining;

        /* Build 4-byte read command */
        cmd[0] = QSPI_CMD_4BYTE_READ_OPCODE;
        cmd[1] = (address >> 24) & 0xFF;
        cmd[2] = (address >> 16) & 0xFF;
        cmd[3] = (address >> 8) & 0xFF;
        cmd[4] = address & 0xFF;

        ret = qspi_transfer_block(QSPI_MODE_READ, cmd, 5, data, chunk_len, 0);
        if (ret != 0) {
            return ret;
        }

        address += chunk_len;
        data += chunk_len;
        remaining -= chunk_len;

        /* A watchdog that cannot be disabled counts from its last refresh, and
         * this loop is the only thing running for the whole of a multi-megabyte
         * image load, so an unserviced load resets the chip mid-read.  One
         * refresh per 64 KB chunk costs nothing against the transfer. */
        mpfs_wdt_pet_all();
    }

    return (int)len;
}

/* Write to QSPI flash - single page (max 256 bytes) */
static int qspi_flash_write_page(uint32_t address, const uint8_t *data, uint32_t len)
{
    uint8_t cmd[5];
    int ret;

    /* Ensure page alignment and length */
    if (len > FLASH_PAGE_SIZE) {
        len = FLASH_PAGE_SIZE;
    }

    /* Enable write */
    ret = qspi_write_enable();
    if (ret != 0) {
        return ret;
    }

    /* Build 4-byte page program command */
    cmd[0] = QSPI_CMD_4BYTE_PAGE_PROG_OPCODE;
    cmd[1] = (address >> 24) & 0xFF;
    cmd[2] = (address >> 16) & 0xFF;
    cmd[3] = (address >> 8) & 0xFF;
    cmd[4] = address & 0xFF;

    /* Send command + data */
    ret = qspi_transfer_block(QSPI_MODE_WRITE, cmd, 5, (uint8_t *)data, len, 0);
    if (ret != 0) {
        return ret;
    }

    /* Wait for write to complete */
    return qspi_wait_ready(1000);  /* 1 second timeout */
}

/* Erase 64KB sector */
static int qspi_flash_sector_erase(uint32_t address)
{
    uint8_t cmd[5];
    int ret;

    /* Enable write */
    ret = qspi_write_enable();
    if (ret != 0) {
        return ret;
    }

    /* Build 4-byte sector erase command */
    cmd[0] = QSPI_CMD_4BYTE_SECTOR_ERASE;
    cmd[1] = (address >> 24) & 0xFF;
    cmd[2] = (address >> 16) & 0xFF;
    cmd[3] = (address >> 8) & 0xFF;
    cmd[4] = address & 0xFF;

    ret = qspi_transfer_block(QSPI_MODE_WRITE, cmd, 5, NULL, 0, 0);
    if (ret != 0) {
        return ret;
    }

    /* Wait for erase to complete (64KB erase can take several seconds) */
    return qspi_wait_ready(10000);  /* 10 second timeout */
}

/* External flash API */
void ext_flash_lock(void)
{
    /* Optional: Could implement write protection here */
}

void ext_flash_unlock(void)
{
}

int ext_flash_write(uintptr_t address, const uint8_t *data, int len)
{
    uint32_t page_offset;
    uint32_t chunk_len;
    int ret;
    int remaining = len;
    int total = len;

    #ifdef DEBUG_QSPI
    wolfBoot_printf("QSPI: Write 0x%x, len %d\n", (uint32_t)address, len);
    #endif

    /* Write data page by page */
    while (remaining > 0) {
        /* Calculate bytes to write in this page */
        page_offset = address & (FLASH_PAGE_SIZE - 1);
        chunk_len = FLASH_PAGE_SIZE - page_offset;
        if (chunk_len > (uint32_t)remaining) {
            chunk_len = remaining;
        }

        /* Write page */
        ret = qspi_flash_write_page(address, data, chunk_len);
        if (ret != 0) {
            return ret;
        }

        /* Update pointers */
        address += chunk_len;
        data += chunk_len;
        remaining -= chunk_len;
    }

    return total;
}

int ext_flash_read(uintptr_t address, uint8_t *data, int len)
{
    #ifdef DEBUG_QSPI
    wolfBoot_printf("QSPI: Read 0x%x -> 0x%lx, len %d\n",
        (uint32_t)address, (unsigned long)data, len);
    #endif
    return qspi_flash_read((uint32_t)address, data, (uint32_t)len);
}

int ext_flash_erase(uintptr_t address, int len)
{
    uint32_t sector_addr;
    uint32_t end_addr;
    int ret;
    int total = len;

    #ifdef DEBUG_QSPI
    wolfBoot_printf("QSPI: Erase 0x%x, len %d\n", (uint32_t)address, len);
    #endif

    /* Check for invalid length or integer overflow */
    if (len <= 0 || (uint32_t)len > UINT32_MAX - (uint32_t)address) {
        return -1;
    }

    /* Align to sector boundaries */
    sector_addr = address & ~(FLASH_SECTOR_SIZE - 1);
    end_addr = (uint32_t)address + (uint32_t)len;

    /* Erase sectors */
    while (sector_addr < end_addr) {
        #ifdef DEBUG_QSPI
        wolfBoot_printf("QSPI: Erasing sector at 0x%08X\n", sector_addr);
        #endif

        ret = qspi_flash_sector_erase(sector_addr);
        if (ret != 0) {
            wolfBoot_printf("QSPI: Erase failed\n");
            return ret;
        }

        sector_addr += FLASH_SECTOR_SIZE;
    }

    return total;
}

/* UART QSPI programmer: program the flash over the debug UART, no JTAG tool.
 * Protocol and host side in tools/scripts/mpfs_qspi_prog.py. */
#if defined(UART_QSPI_PROGRAM) && defined(__WOLFBOOT)

#define QSPI_PROG_CHUNK        256
#define QSPI_PROG_ACK          0x06
#define QSPI_RX_TIMEOUT_MS     10000U  /* 10 s per byte -- aborts if host disappears */


/* Returns 0-255 on success, -1 on timeout (so the boot path is never deadlocked). */
static int uart_qspi_rx(void)
{
    uint32_t t;
    for (t = 0; t < QSPI_RX_TIMEOUT_MS; t++) {
        if (MMUART_LSR(DEBUG_UART_BASE) & MSS_UART_DR)
            return (int)(uint8_t)MMUART_RBR(DEBUG_UART_BASE);
        udelay(1000);
    }
    return -1; /* timeout */
}

static void uart_qspi_tx(uint8_t c)
{
    while (!(MMUART_LSR(DEBUG_UART_BASE) & MSS_UART_THRE))
        ;
    MMUART_THR(DEBUG_UART_BASE) = c;
}

static void uart_qspi_puts(const char *s)
{
    while (*s)
        uart_qspi_tx((uint8_t)*s++);
}

static void qspi_uart_program(void)
{
    uint8_t ch = 0;
    uint32_t addr, size, n_sectors, written, t;
    uint32_t i, s;
    uint8_t chunk[QSPI_PROG_CHUNK];

    /* Direct UART for all programmer output: wolfBoot_printf adds \r and can
     * leave bytes in the TX pipeline that corrupt the binary protocol. */
    uart_qspi_puts("QSPI-PROG: Press 'P' within 3s to program flash\r\n");

    /* Drain any stale RX bytes before opening the window */
    while (MMUART_LSR(DEBUG_UART_BASE) & MSS_UART_DR)
        (void)MMUART_RBR(DEBUG_UART_BASE);

    /* Wait up to 3s: 3000 iterations of 1ms each */
    for (t = 0; t < 3000U; t++) {
        udelay(1000);
        if (MMUART_LSR(DEBUG_UART_BASE) & MSS_UART_DR) {
            ch = MMUART_RBR(DEBUG_UART_BASE);
            break;
        }
    }

    if (ch != 'P' && ch != 'p') {
        uart_qspi_puts("QSPI-PROG: No trigger, booting\r\n");
        return;
    }

    uart_qspi_puts("READY\r\n");

    /* Receive destination address then data length (4 bytes LE each) */
    addr = 0;
    for (i = 0; i < 4; i++) {
        int b = uart_qspi_rx();
        if (b < 0) {
            uart_qspi_puts("QSPI-PROG: RX timeout (addr)\r\n");
            return;
        }
        addr |= ((uint32_t)(uint8_t)b << (i * 8));
    }
    size = 0;
    for (i = 0; i < 4; i++) {
        int b = uart_qspi_rx();
        if (b < 0) {
            uart_qspi_puts("QSPI-PROG: RX timeout (size)\r\n");
            return;
        }
        size |= ((uint32_t)(uint8_t)b << (i * 8));
    }

    if (size == 0 || size > 0x200000U) {
        uart_qspi_puts("QSPI-PROG: Invalid size\r\n");
        return;
    }

    /* Reject writes to unaligned or out-of-partition addresses */
    if ((addr & (FLASH_SECTOR_SIZE - 1U)) != 0U) {
        uart_qspi_puts("QSPI-PROG: Not sector-aligned\r\n");
        return;
    }
    if (!((addr >= WOLFBOOT_PARTITION_BOOT_ADDRESS &&
           addr < WOLFBOOT_PARTITION_BOOT_ADDRESS + WOLFBOOT_PARTITION_SIZE &&
           size <= WOLFBOOT_PARTITION_BOOT_ADDRESS + WOLFBOOT_PARTITION_SIZE - addr) ||
          (addr >= WOLFBOOT_PARTITION_UPDATE_ADDRESS &&
           addr < WOLFBOOT_PARTITION_UPDATE_ADDRESS + WOLFBOOT_PARTITION_SIZE &&
           size <= WOLFBOOT_PARTITION_UPDATE_ADDRESS + WOLFBOOT_PARTITION_SIZE - addr))) {
        uart_qspi_puts("QSPI-PROG: Outside partition\r\n");
        return;
    }

    /* Erase all required sectors */
    n_sectors = (size + FLASH_SECTOR_SIZE - 1) / FLASH_SECTOR_SIZE;
    uart_qspi_puts("QSPI-PROG: Erasing...\r\n");
    ext_flash_unlock();
    for (s = 0; s < n_sectors; s++) {
        int ret;
        /* A transfer of more than a few tens of KB outlives the ~28.6 s
         * watchdog period: refresh per sector here and per chunk below. */
        mpfs_wdt_pet_all();
        ret = ext_flash_erase(addr + s * FLASH_SECTOR_SIZE,
                              FLASH_SECTOR_SIZE);
        if (ret < 0) {
            uart_qspi_puts("QSPI-PROG: Erase failed\r\n");
            ext_flash_lock();
            return;
        }
    }

    uart_qspi_puts("ERASED\r\n");

    /* Each 256-byte block is requested with ACK 0x06.  No wolfBoot_printf in
     * this loop: direct UART only, or the protocol corrupts. */
    written = 0;
    while (written < size) {
        int ret;
        uint32_t chunk_len = size - written;
        if (chunk_len > QSPI_PROG_CHUNK)
            chunk_len = QSPI_PROG_CHUNK;

        mpfs_wdt_pet_all();

        uart_qspi_tx(QSPI_PROG_ACK);          /* request next chunk */

        for (i = 0; i < chunk_len; i++) {
            int b = uart_qspi_rx();
            if (b < 0) {
                uart_qspi_puts("QSPI-PROG: RX timeout\r\n");
                ext_flash_lock();
                return;
            }
            chunk[i] = (uint8_t)b;
        }

        ret = ext_flash_write(addr + written, chunk, (int)chunk_len);
        if (ret < 0) {
            uart_qspi_puts("QSPI-PROG: Write failed\r\n");
            ext_flash_lock();
            return;
        }
        written += chunk_len;
    }
    ext_flash_lock();

    uart_qspi_puts("DONE\r\n");
}

#endif /* UART_QSPI_PROGRAM */

/* Test for external QSPI flash erase/write/read */
#ifdef TEST_EXT_FLASH

#ifndef TEST_EXT_ADDRESS
    #define TEST_EXT_ADDRESS WOLFBOOT_PARTITION_UPDATE_ADDRESS
#endif

static int test_ext_flash(void)
{
    int ret;
    uint32_t i;
    uint8_t pageData[FLASH_PAGE_SIZE];

    wolfBoot_printf("Ext Flash Test at 0x%x\n", TEST_EXT_ADDRESS);

#ifndef TEST_FLASH_READONLY
    /* Erase sector */
    ret = ext_flash_erase(TEST_EXT_ADDRESS, FLASH_SECTOR_SIZE);
    wolfBoot_printf("Sector Erase: Ret %d\n", ret);
    if (ret < 0)
        return ret;

    /* Verify erase (should be all 0xFF) */
    memset(pageData, 0, sizeof(pageData));
    ret = ext_flash_read(TEST_EXT_ADDRESS, pageData, sizeof(pageData));
    if (ret < 0) {
        wolfBoot_printf("Erase verify read failed: Ret %d\n", ret);
        return ret;
    }
    wolfBoot_printf("Erase verify: ");
    for (i = 0; i < 16; i++) {
        wolfBoot_printf("%02x ", pageData[i]);
    }
    wolfBoot_printf("\n");

    /* Write Page */
    for (i = 0; i < sizeof(pageData); i++) {
        pageData[i] = (i & 0xff);
    }
    ret = ext_flash_write(TEST_EXT_ADDRESS, pageData, sizeof(pageData));
    wolfBoot_printf("Page Write: Ret %d\n", ret);
    if (ret < 0)
        return ret;
#endif /* !TEST_FLASH_READONLY */

    /* Read page */
    memset(pageData, 0, sizeof(pageData));
    ret = ext_flash_read(TEST_EXT_ADDRESS, pageData, sizeof(pageData));
    wolfBoot_printf("Page Read: Ret %d\n", ret);
    if (ret < 0)
        return ret;

    /* Check data */
    for (i = 0; i < sizeof(pageData); i++) {
        if (pageData[i] != (i & 0xff)) {
            wolfBoot_printf("Check Data @ %d failed (0x%02x != 0x%02x)\n",
                i, pageData[i], (i & 0xff));
            wolfBoot_printf("First 16 bytes: ");
            for (i = 0; i < 16; i++) {
                wolfBoot_printf("%02x ", pageData[i]);
            }
            wolfBoot_printf("\n");
            return -1;
        }
    }

    wolfBoot_printf("Ext Flash Test Passed\n");
    return 0;
}
#endif /* TEST_EXT_FLASH */

#else /* !EXT_FLASH && !MPFS_SBI_SC_FLASH */

/* Stubs for when QSPI is disabled */
void ext_flash_lock(void)
{
}

void ext_flash_unlock(void)
{
}

int ext_flash_write(uintptr_t address, const uint8_t *data, int len)
{
    (void)address;
    (void)data;
    (void)len;
    return 0;
}

int ext_flash_read(uintptr_t address, uint8_t *data, int len)
{
    (void)address;
    (void)data;
    (void)len;
    return 0;
}

int ext_flash_erase(uintptr_t address, int len)
{
    (void)address;
    (void)len;
    return 0;
}

#endif /* EXT_FLASH */

#if (defined(MMU) || defined(WOLFBOOT_FDT)) && \
    !defined(WOLFBOOT_NO_PARTITIONS)
void* hal_get_dts_address(void)
{
#if defined(EXT_FLASH) && defined(NO_XIP)
    /* Not memory-mapped under NO_XIP with external flash, so the DTS needs
     * ext_flash_read; NULL makes the caller skip the direct-access path. */
    return NULL;
#else
    return (void*)WOLFBOOT_DTS_BOOT_ADDRESS;
#endif
}
#endif

/* PLIC: E51(hart 0)->ctx 0 (M-mode only); U54(1-4)->ctx hart*2-1 (M), hart*2 (S) */
#ifdef WOLFBOOT_RISCV_MMODE
uint32_t plic_get_context(void)
{
    uint32_t hart_id;
    __asm__ volatile("csrr %0, mhartid" : "=r"(hart_id));
    return (hart_id == 0) ? 0 : (hart_id * 2) - 1;
}
#else
extern unsigned long get_boot_hartid(void);
uint32_t plic_get_context(void)
{
    return (uint32_t)get_boot_hartid() * 2;
}
#endif

/* Dispatch IRQ to appropriate platform handler */
void plic_dispatch_irq(uint32_t irq)
{
    switch (irq) {
#if defined(DISK_SDCARD) || defined(DISK_EMMC)
        case PLIC_INT_MMC_MAIN:
            sdhci_irq_handler();
            break;
#endif
        default:
            /* Unknown interrupt - ignore */
            break;
    }
}

/* MSSIO IOMUX and per-pad registers are in SYSREG; the two MSSIO_BANK*_CFG_CR
 * bank registers are in SCB space at 0x1C4/0x1C8, as HSS writes them. */
#define SYSREG_IOMUX0_CR_OFFSET             0x200u
#define SYSREG_IOMUX1_CR_OFFSET             0x204u
#define SYSREG_IOMUX2_CR_OFFSET             0x208u
#define SYSREG_IOMUX3_CR_OFFSET             0x20Cu
#define SYSREG_IOMUX4_CR_OFFSET             0x210u
#define SYSREG_IOMUX5_CR_OFFSET             0x214u
#define SYSREG_IOMUX6_CR_OFFSET             0x218u
#define SYSREG_MSSIO_BANK4_IO_CFG_0_1_CR    0x234u  /* +4 each pair */
#define SYSREG_MSSIO_BANK2_IO_CFG_0_1_CR    0x254u  /* +4 each pair */
#define SCB_MSSIO_BANK2_CFG_CR_OFFSET       0x1C4u
#define SCB_MSSIO_BANK4_CFG_CR_OFFSET       0x1C8u

/* Route the SDHCI pins to the slot pads, which HSS does in mssio_setup():
 * without it the controller talks to floating pads.  Values from Libero. */
#if defined(WOLFBOOT_RISCV_MMODE) && defined(MPFS_DDR_INIT)

/* One SDHCI controller reaches either the SD slot or the eMMC through an
 * external demux, so a build drives the pads for the one it boots from.  A
 * Libero design that configures both (MSSIO_CONFIGURATION_OPTIONS carrying
 * EMMC_CONFIGURED | SD_CONFIGURED) names one of them in DEFAULT_ON_START and
 * supplies the other as the ALT_ settings; the kits set SD as the default, so
 * eMMC is the alternate set.  HSS picks between them in switch_mssio_config().
 */
#if defined(DISK_EMMC)
#if !defined(LIBERO_SETTING_ALT_IOMUX0_CR)
#error "an eMMC build needs a Libero design that configures SD and eMMC both"
#endif
/* Named one per register rather than pasted together: the CI Libero stub
 * generator collects the LIBERO_SETTING_* names by grepping these sources, so
 * a pasted name would not be declared in a stub build. */
#define MPFS_IOMUX0_CR      LIBERO_SETTING_ALT_IOMUX0_CR
#define MPFS_IOMUX1_CR      LIBERO_SETTING_ALT_IOMUX1_CR
#define MPFS_IOMUX2_CR      LIBERO_SETTING_ALT_IOMUX2_CR
#define MPFS_IOMUX3_CR      LIBERO_SETTING_ALT_IOMUX3_CR
#define MPFS_IOMUX4_CR      LIBERO_SETTING_ALT_IOMUX4_CR
#define MPFS_IOMUX5_CR      LIBERO_SETTING_ALT_IOMUX5_CR
#define MPFS_IOMUX6_CR      LIBERO_SETTING_ALT_IOMUX6_CR
/* Pads 30 and 34 pull down for eMMC where the SD side drives them high. */
#define MPFS_DEMUX_SELECT   ((0xDu << 0) | (0xDu << 16) | (0xDu << 28))
#else
#define MPFS_IOMUX0_CR      LIBERO_SETTING_IOMUX0_CR
#define MPFS_IOMUX1_CR      LIBERO_SETTING_IOMUX1_CR
#define MPFS_IOMUX2_CR      LIBERO_SETTING_IOMUX2_CR
#define MPFS_IOMUX3_CR      LIBERO_SETTING_IOMUX3_CR
#define MPFS_IOMUX4_CR      LIBERO_SETTING_IOMUX4_CR
#define MPFS_IOMUX5_CR      LIBERO_SETTING_IOMUX5_CR
#define MPFS_IOMUX6_CR      LIBERO_SETTING_IOMUX6_CR
#define MPFS_DEMUX_SELECT   ((0xEu << 0) | (0xEu << 16) | (0xDu << 28))
#endif

void mpfs_iomux_init(void)
{
    uint32_t iomux4, iomux5;

    SYSREG_REG(SYSREG_IOMUX0_CR_OFFSET) = MPFS_IOMUX0_CR;
    SYSREG_REG(SYSREG_IOMUX1_CR_OFFSET) = MPFS_IOMUX1_CR;
    SYSREG_REG(SYSREG_IOMUX2_CR_OFFSET) = MPFS_IOMUX2_CR;
    SYSREG_REG(SYSREG_IOMUX3_CR_OFFSET) = MPFS_IOMUX3_CR;

    iomux4 = MPFS_IOMUX4_CR;
    iomux5 = MPFS_IOMUX5_CR;
#ifndef MPFS_SD_EMMC_DEMUX_ADDR
    /* Board GPIO drive overrides that steer the external SD/eMMC demux to the
     * selected device; HSS does this in switch_demux_using_fabric_ip(). */
    iomux4 &= ~(0xFu << 16);
    iomux4 |=  (0xDu << 16);
    iomux5 &= ~((0xFu << 0) | (0xFu << 16) | (0xFu << 28));
    iomux5 |=  MPFS_DEMUX_SELECT;
#endif
    SYSREG_REG(SYSREG_IOMUX4_CR_OFFSET) = iomux4;
    SYSREG_REG(SYSREG_IOMUX5_CR_OFFSET) = iomux5;
    SYSREG_REG(SYSREG_IOMUX6_CR_OFFSET) = MPFS_IOMUX6_CR;
#ifdef MPFS_SD_EMMC_DEMUX_ADDR
    /* A design with the demux select in the fabric (the Icicle Kit's, at
     * 0x4FFFFF00) takes it through that register instead, once the FICs are
     * clocked and out of reset: 1 selects the SD slot, 0 the eMMC. */
    SYSREG_SUBBLK_CLOCK_CR |= MSS_PERIPH_FIC0 | MSS_PERIPH_FIC1 |
        MSS_PERIPH_FIC3;
    SYSREG_SOFT_RESET_CR &= ~(MSS_PERIPH_FIC0 | MSS_PERIPH_FIC1 |
        MSS_PERIPH_FIC3 | SYSREG_SOFT_RESET_CR_FPGA);
#if defined(DISK_EMMC)
    *(volatile uint32_t *)MPFS_SD_EMMC_DEMUX_ADDR = 0U;
#else
    *(volatile uint32_t *)MPFS_SD_EMMC_DEMUX_ADDR = 1U;
#endif
#endif

    /* Bank-wide config goes via SCB; per-pad IO_CFG goes via SYSREG. */
    SYSREGSCB_REG(SCB_MSSIO_BANK4_CFG_CR_OFFSET) =
        LIBERO_SETTING_MSSIO_BANK4_CFG_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK4_IO_CFG_0_1_CR + 0x00u) =
        LIBERO_SETTING_MSSIO_BANK4_IO_CFG_0_1_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK4_IO_CFG_0_1_CR + 0x04u) =
        LIBERO_SETTING_MSSIO_BANK4_IO_CFG_2_3_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK4_IO_CFG_0_1_CR + 0x08u) =
        LIBERO_SETTING_MSSIO_BANK4_IO_CFG_4_5_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK4_IO_CFG_0_1_CR + 0x0Cu) =
        LIBERO_SETTING_MSSIO_BANK4_IO_CFG_6_7_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK4_IO_CFG_0_1_CR + 0x10u) =
        LIBERO_SETTING_MSSIO_BANK4_IO_CFG_8_9_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK4_IO_CFG_0_1_CR + 0x14u) =
        LIBERO_SETTING_MSSIO_BANK4_IO_CFG_10_11_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK4_IO_CFG_0_1_CR + 0x18u) =
        LIBERO_SETTING_MSSIO_BANK4_IO_CFG_12_13_CR;

    SYSREGSCB_REG(SCB_MSSIO_BANK2_CFG_CR_OFFSET) =
        LIBERO_SETTING_MSSIO_BANK2_CFG_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK2_IO_CFG_0_1_CR + 0x00u) =
        LIBERO_SETTING_MSSIO_BANK2_IO_CFG_0_1_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK2_IO_CFG_0_1_CR + 0x04u) =
        LIBERO_SETTING_MSSIO_BANK2_IO_CFG_2_3_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK2_IO_CFG_0_1_CR + 0x08u) =
        LIBERO_SETTING_MSSIO_BANK2_IO_CFG_4_5_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK2_IO_CFG_0_1_CR + 0x0Cu) =
        LIBERO_SETTING_MSSIO_BANK2_IO_CFG_6_7_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK2_IO_CFG_0_1_CR + 0x10u) =
        LIBERO_SETTING_MSSIO_BANK2_IO_CFG_8_9_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK2_IO_CFG_0_1_CR + 0x14u) =
        LIBERO_SETTING_MSSIO_BANK2_IO_CFG_10_11_CR;
    SYSREG_REG(SYSREG_MSSIO_BANK2_IO_CFG_0_1_CR + 0x18u) =
        LIBERO_SETTING_MSSIO_BANK2_IO_CFG_12_13_CR;

    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

/* Each AXI master has 16 PMPCFG entries at 0x20005000 + (index << 8); crypto
 * is index 3, MMC index 7.  Without them a master stalls silently
 * mid-transaction. */
#define MSS_MPU_BASE                0x20005000UL
#define MSS_MPU_CRYPTO_BASE         (MSS_MPU_BASE + (3UL << 8))
#define MSS_MPU_MMC_BASE            (MSS_MPU_BASE + (7UL << 8))

/* The User Crypto engine's DMA master, set as HSS does.  From reset it reaches
 * no DDR, and the engine drops its writes while reporting success. */
void mpfs_crypto_mpu_init(void)
{
    volatile uint64_t *pmp = (volatile uint64_t *)MSS_MPU_CRYPTO_BASE;

    pmp[0] = LIBERO_SETTING_CRYPTO_MPU_CFG_PMP0;
    pmp[1] = LIBERO_SETTING_CRYPTO_MPU_CFG_PMP1;
    pmp[2] = LIBERO_SETTING_CRYPTO_MPU_CFG_PMP2;
    pmp[3] = LIBERO_SETTING_CRYPTO_MPU_CFG_PMP3;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

/* Leave the MMC usable by whoever runs next, which a build that boots from
 * QSPI would otherwise never do: the block stays clock-gated and in soft
 * reset, and the OS driver's first register access hangs the bus rather than
 * failing.  HSS does this for its payload, so an HSS replacement owes the OS
 * the same, exactly as it does for the MMUARTs at the hand-off.  Needs
 * LIBERO_FPGA_CONFIG_DIR for the MPU entries. */
void mpfs_mmc_os_release(void)
{
    volatile uint64_t *pmp = (volatile uint64_t *)MSS_MPU_MMC_BASE;

    pmp[0] = LIBERO_SETTING_MMC_MPU_CFG_PMP0;
    pmp[1] = LIBERO_SETTING_MMC_MPU_CFG_PMP1;
    pmp[2] = LIBERO_SETTING_MMC_MPU_CFG_PMP2;
    pmp[3] = LIBERO_SETTING_MMC_MPU_CFG_PMP3;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    SYSREG_REG(SYSREG_SUBBLK_CLOCK_CR_OFF) |= MSS_PERIPH_MMC;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    SYSREG_SOFT_RESET_CR &= ~MSS_PERIPH_MMC;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}
#endif /* WOLFBOOT_RISCV_MMODE && MPFS_DDR_INIT */

#if defined(DISK_SDCARD) || defined(DISK_EMMC)
/* SDHCI Platform HAL */

/* Pet the watchdogs during the SDHCI read loops; overrides the weak no-op in
 * src/sdhci.c.  A multi-second image load outlives the watchdog period. */
void sdhci_platform_wdt_pet(void)
{
    mpfs_wdt_pet_all();
}

void sdhci_platform_init(void)
{
    /* Routing is already committed by nwc_init(); this is the MMC master MPU,
     * clock and soft reset, mirroring the DDRC sequence in mpfs_ddr_init(). */
    wolfBoot_printf("SDHCI: platform init\n");
/* Guarded to match the definition above rather than relying on MPFS_DDR_INIT
 * implying an M-mode build.  LIBERO_SETTING_MMC_MPU_CFG_* needs
 * LIBERO_FPGA_CONFIG_DIR; without it the build runs under HSS, which has
 * configured the MPU already. */
#if defined(MPFS_DDR_INIT) && defined(WOLFBOOT_RISCV_MMODE)
    mpfs_mmc_os_release();
#else
    SYSREG_REG(SYSREG_SUBBLK_CLOCK_CR_OFF) |= MSS_PERIPH_MMC;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    SYSREG_SOFT_RESET_CR &= ~MSS_PERIPH_MMC;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
#endif
}

void sdhci_platform_irq_init(void)
{
#ifdef DEBUG_SDHCI
    extern unsigned long get_boot_hartid(void);
#endif

    /* Set priority for MMC main interrupt */
    plic_set_priority(PLIC_INT_MMC_MAIN, PLIC_PRIORITY_DEFAULT);

    /* Set threshold to 0 (allow all priorities > 0) */
    plic_set_threshold(0);

    /* Enable MMC interrupt for this hart */
    plic_enable_interrupt(PLIC_INT_MMC_MAIN);

#ifdef DEBUG_SDHCI
    wolfBoot_printf("sdhci_platform_irq_init: hart %lu, context %u, irq %u enabled\n",
        get_boot_hartid(), (unsigned)plic_get_context(),
        (unsigned)PLIC_INT_MMC_MAIN);
#endif
}

void sdhci_platform_set_bus_mode(int is_emmc)
{
    (void)is_emmc;
}

uint32_t sdhci_reg_read(uint32_t offset)
{
    return *((volatile uint32_t*)(EMMC_SD_BASE + offset));
}

void sdhci_reg_write(uint32_t offset, uint32_t val)
{
    *((volatile uint32_t*)(EMMC_SD_BASE + offset)) = val;
}
#endif /* DISK_SDCARD || DISK_EMMC */

/* DEBUG UART */
#ifdef DEBUG_UART

/* Baud divisor: integer = PCLK/(baudrate*16), fractional via 128x scaling.
 * Uses the runtime APB clock so divisors stay correct after the PLL raise. */
static void uart_config_baud(unsigned long base, uint32_t baudrate)
{
    const uint64_t pclk = mpfs_apb_clk_hz;
    uint32_t div_x128 = (uint32_t)((8UL * pclk) / baudrate);
    uint32_t div_x64  = div_x128 / 2u;
    uint32_t div_int  = div_x64 / 64u;
    uint32_t div_frac = div_x64 - (div_int * 64u);
    div_frac += (div_x128 - (div_int * 128u)) - (div_frac * 2u);
    if (div_frac > 63u)
        div_frac = 63u;
    if (div_int > (uint32_t)UINT16_MAX)
        return;
    MMUART_LCR(base) |= DLAB_MASK;
    MMUART_DMR(base) = (uint8_t)(div_int >> 8);
    MMUART_DLR(base) = (uint8_t)div_int;
    MMUART_LCR(base) &= ~DLAB_MASK;
    if (div_int > 1u) {
        MMUART_MM0(base) |= EFBR_MASK;
        MMUART_DFR(base) = (uint8_t)div_frac;
    } else {
        MMUART_MM0(base) &= ~EFBR_MASK;
    }
}

static void uart_init_base(unsigned long base)
{
    MMUART_MM0(base) &= ~ELIN_MASK;
    MMUART_MM1(base) &= ~EIRD_MASK;
    MMUART_MM2(base) &= ~EERR_MASK;
    MMUART_IER(base)  = 0u;
    MMUART_FCR(base)  = CLEAR_RX_FIFO_MASK | CLEAR_TX_FIFO_MASK | RXRDY_TXRDYN_EN_MASK;
    MMUART_MCR(base) &= ~(LOOP_MASK | RLOOP_MASK);
    MMUART_MCR(base) |= RTS_MASK;  /* Assert RTS -- required for USB-UART bridge CTS */
    MMUART_MM1(base) &= ~(E_MSB_TX_MASK | E_MSB_RX_MASK);
    MMUART_MM2(base) &= ~(EAFM_MASK | ESWM_MASK);
    MMUART_MM0(base) &= ~(ETTG_MASK | ERTO_MASK | EFBR_MASK);
    MMUART_GFR(base)  = 0u;
    MMUART_TTG(base)  = 0u;
    MMUART_RTO(base)  = 0u;
    uart_config_baud(base, 115200);
    MMUART_LCR(base)  = MSS_UART_DATA_8_BITS | MSS_UART_NO_PARITY | MSS_UART_ONE_STOP_BIT;
}

void uart_init(void)
{
    uart_init_base(DEBUG_UART_BASE);
}

void uart_write(const char* buf, unsigned int sz)
{
    uint32_t pos = 0;
    while (sz-- > 0) {
        char c = buf[pos++];
        if (c == '\n') {
            while ((MMUART_LSR(DEBUG_UART_BASE) & MSS_UART_THRE) == 0);
            MMUART_THR(DEBUG_UART_BASE) = '\r';
        }
        while ((MMUART_LSR(DEBUG_UART_BASE) & MSS_UART_THRE) == 0);
        MMUART_THR(DEBUG_UART_BASE) = c;
    }
}

#ifdef WOLFBOOT_RISCV_MMODE
/* Reinitialize the UART baud divisor after mss_pll_init() raises the
 * APB clock (the divisor was computed for the 40 MHz boot clock). */
void hal_uart_reinit(void)
{
    /* mpfs_apb_clk_hz was updated by mss_pll_init; just reprogram the
     * divisor (uart_config_baud reads the runtime APB clock). */
    uart_config_baud(DEBUG_UART_BASE, 115200);
}
#endif /* WOLFBOOT_RISCV_MMODE */
#endif /* DEBUG_UART */

