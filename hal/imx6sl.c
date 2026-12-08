/* imx6sl.c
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

#ifdef TARGET_imx6sl

#include <stdint.h>
#include <string.h>
#include <target.h>
#include "image.h"
#include "printf.h"
#include "hal.h"
#include "hal/imx6sl.h"
#if defined(DISK_SDCARD) || defined(DISK_EMMC)
#include "sdhci.h"
#endif
#ifdef WOLFHAL
#include "wolfHAL_board.h"
#endif

#ifndef ARCH_ARM
#   error "wolfBoot imx6sl HAL: wrong architecture selected. Please compile with ARCH=ARM."
#endif

#ifndef DEBUG_UART_BAUD
#define DEBUG_UART_BAUD 115200
#endif

static void iomux_set(uint32_t mux, uint32_t pad, uint32_t mode,
    uint32_t ctrl)
{
    IMX6SL_REG(IMX6SL_IOMUXC_BASE + mux) = mode;
    IMX6SL_REG(IMX6SL_IOMUXC_BASE + pad) = ctrl;
}

#ifdef DEBUG_UART
/* The ROM leaves UART1 unconfigured when it loads over USB, so set the clock
 * and pads here. */
static void uart_clock_pads(void)
{
    uint32_t v;

    /* UART root: pll3_80m / 1. The OSC select (CSCDR1 bit 6) does not give
     * a usable 24 MHz reference on this part. */
    v = IMX6SL_REG(CCM_CSCDR1);
    v &= ~(CSCDR1_UART_PODF_MASK | CSCDR1_UART_SEL_OSC);
    IMX6SL_REG(CCM_CSCDR1) = v;

    iomux_set(MUX_UART1_TXD, PAD_UART1_TXD, 0, UART_PAD_CTRL);
    iomux_set(MUX_UART1_RXD, PAD_UART1_RXD, 0, UART_PAD_CTRL);
    IMX6SL_REG(IMX6SL_IOMUXC_BASE + SEL_UART1_RXD) = 0;
}

#ifndef WOLFHAL
static int uart_ready;

/* Also linked into the test-app. */
void uart_init(void)
{
    uintptr_t b = IMX6SL_UART1_BASE;
    int i;

    uart_clock_pads();

    IMX6SL_REG(b + UART_UCR1) = 0;
    IMX6SL_REG(b + UART_UCR2) = 0;
    /* UCR2.SRST reads 0 until the reset, which runs on the module clock,
     * completes; UTS.SOFTRST mirrors it. Bounded: the console is optional. */
    for (i = 0; i < UART_RESET_POLLS; i++) {
        if ((IMX6SL_REG(b + UART_UCR2) & UCR2_SRST) != 0 &&
                (IMX6SL_REG(b + UART_UTS) & UTS_SOFTRST) == 0)
            break;
    }
    if (i == UART_RESET_POLLS)
        return; /* leave the console off rather than stall the boot */
    IMX6SL_REG(b + UART_UCR3) = 0x0700 | UCR3_ADNIMP | UCR3_RXDMUXSEL;
    IMX6SL_REG(b + UART_UCR4) = 0x8000;
    IMX6SL_REG(b + UART_UFCR) = UFCR_RFDIV_2 | UFCR_TXTL(2) | UFCR_RXTL(1);
    IMX6SL_REG(b + UART_UCR2) = UCR2_WS | UCR2_IRTS | UCR2_RXEN | UCR2_TXEN |
        UCR2_SRST;
    IMX6SL_REG(b + UART_UCR1) = UCR1_UARTEN;
    /* baud = ref / (16 * (UBMR + 1) / (UBIR + 1)); UBIR first */
    IMX6SL_REG(b + UART_UBIR) = 0xF;
    IMX6SL_REG(b + UART_UBMR) = (IMX6SL_UART_CLK_HZ / DEBUG_UART_BAUD) - 1;
    uart_ready = 1;
}

/* TX waits are bounded too: a UART that stops draining turns the console
 * off instead of stalling the boot. */
static void uart_putc(char c)
{
    int i;

    for (i = 0; i < UART_TX_POLLS; i++) {
        if ((IMX6SL_REG(IMX6SL_UART1_BASE + UART_UTS) & UTS_TXFULL) == 0)
            break;
    }
    if (i == UART_TX_POLLS) {
        uart_ready = 0;
        return;
    }
    IMX6SL_REG(IMX6SL_UART1_BASE + UART_UTXD) = (uint32_t)(uint8_t)c;
}

void uart_write(const char* buf, unsigned int sz)
{
    unsigned int i;

    if (!uart_ready)
        return;
    for (i = 0; i < sz && uart_ready; i++) {
        if (buf[i] == '\n')
            uart_putc('\r');
        uart_putc(buf[i]);
    }
    for (i = 0; i < UART_TX_POLLS && uart_ready; i++) {
        if ((IMX6SL_REG(IMX6SL_UART1_BASE + UART_USR2) & USR2_TXDC) != 0)
            return;
    }
    uart_ready = 0;
}
#endif /* !WOLFHAL */
#endif /* DEBUG_UART */

static int timer_running;

static void timer_init(void)
{
    int i;
    uint32_t v;

    /* perclk = 24 MHz OSC / 1, then GPT prescaler /24 -> 1 MHz */
    v = IMX6SL_REG(CCM_CSCMR1) & ~CSCMR1_PERCLK_PODF_MASK;
    IMX6SL_REG(CCM_CSCMR1) = v | CSCMR1_PERCLK_SEL_OSC;

    IMX6SL_REG(GPT_CR) = GPT_CR_SWR;
    for (i = 0; i < GPT_POLLS && (IMX6SL_REG(GPT_CR) & GPT_CR_SWR) != 0; i++)
        ;
    if (i == GPT_POLLS)
        return;
    IMX6SL_REG(GPT_CR) = 0;
    IMX6SL_REG(GPT_PR) = 23;
    IMX6SL_REG(GPT_CR) = GPT_CR_CLKSRC_PERCLK | GPT_CR_FRR | GPT_CR_EN;

    v = IMX6SL_REG(GPT_CNT);
    for (i = 0; i < GPT_POLLS && !timer_running; i++)
        timer_running = (IMX6SL_REG(GPT_CNT) != v);
}

/* 32-bit GPT count in microseconds, extended to 64 bits on wrap (every
 * 71 minutes; called far more often than that while booting). Without a
 * running GPT it counts calls, so every timeout still expires: a call takes
 * about 0.2 us, so eight per count keep delays from running short. */
uint64_t hal_get_timer_us(void)
{
    static uint32_t last;
    static uint32_t high;
    static uint64_t calls;
    uint32_t now = IMX6SL_REG(GPT_CNT);

    if (!timer_running)
        return ++calls >> 3;
    if (now < last)
        high++;
    last = now;
    return ((uint64_t)high << 32) | now;
}

/* Data cache maintenance by set/way over every level CLIDR reports:
 * clean != 0 -> clean+invalidate (DCCISW), else invalidate only (DCISW).
 * Register-only, so it never touches the stack while the lines move. */
static void dcache_setway(int clean)
{
    __asm__ volatile (
        "dmb     sy                     \n"
        "mrc     p15, 1, r0, c0, c0, 1  \n"   /* CLIDR */
        "ands    r3, r0, #0x07000000    \n"
        "mov     r3, r3, lsr #23        \n"   /* 2 x level of coherency */
        "beq     5f                     \n"
        "mov     r10, #0                \n"
        "1:                             \n"
        "add     r2, r10, r10, lsr #1   \n"
        "mov     r1, r0, lsr r2         \n"
        "and     r1, r1, #7             \n"   /* cache type at this level */
        "cmp     r1, #2                 \n"
        "blt     4f                     \n"   /* no data cache */
        "mcr     p15, 2, r10, c0, c0, 0 \n"   /* CSSELR */
        "isb                            \n"
        "mrc     p15, 1, r1, c0, c0, 0  \n"   /* CCSIDR */
        "and     r2, r1, #7             \n"
        "add     r2, r2, #4             \n"   /* log2(line size) */
        "ldr     r4, =0x3FF             \n"
        "ands    r4, r4, r1, lsr #3     \n"   /* ways - 1 */
        "clz     r5, r4                 \n"
        "ldr     r7, =0x7FFF            \n"
        "ands    r7, r7, r1, lsr #13    \n"   /* sets - 1 */
        "2:                             \n"
        "mov     r9, r4                 \n"
        "3:                             \n"
        "orr     r12, r10, r9, lsl r5   \n"
        "orr     r12, r12, r7, lsl r2   \n"
        "cmp     %0, #0                 \n"
        "mcrne   p15, 0, r12, c7, c14, 2\n"   /* DCCISW */
        "mcreq   p15, 0, r12, c7, c6, 2 \n"   /* DCISW */
        "subs    r9, r9, #1             \n"
        "bge     3b                     \n"
        "subs    r7, r7, #1             \n"
        "bge     2b                     \n"
        "4:                             \n"
        "add     r10, r10, #2           \n"
        "cmp     r3, r10                \n"
        "bgt     1b                     \n"
        "5:                             \n"
        "dsb     sy                     \n"
        "isb                            \n"
        :
        : "r"(clean)
        : "r0", "r1", "r2", "r3", "r4", "r5", "r7", "r9", "r10", "r12",
          "memory", "cc");
}

/* 1:1 map of 1 MB sections: DDR normal write-back write-allocate, the rest
 * (OCRAM, boot ROM, peripherals) device and execute-never. Without the MMU
 * every access is Strongly-Ordered, which makes hashing an image about 50x
 * slower. */
#define SECT_DEVICE  (0x2U | (1U << 2) | (1U << 4) | (3U << 10))
#define SECT_NORMAL  (0x2U | (1U << 2) | (1U << 3) | (3U << 10) | (1U << 12))
static uint32_t mmu_ttb[4096] __attribute__((aligned(16384)));

static void mmu_enable(void)
{
    uint32_t i, sctlr;

    for (i = 0; i < 4096; i++) {
        uint32_t base = i << 20;
        int ddr = (base >= IMX6SL_DDR_BASE &&
                   base < IMX6SL_DDR_BASE + IMX6SL_DDR_SIZE);
        mmu_ttb[i] = base | (ddr ? SECT_NORMAL : SECT_DEVICE);
    }
    dcache_setway(0);
    __asm__ volatile(
        "mcr p15, 0, %0, c2, c0, 2\n"   /* TTBCR: TTBR0 only */
        "mcr p15, 0, %1, c2, c0, 0\n"   /* TTBR0 */
        "mcr p15, 0, %2, c3, c0, 0\n"   /* DACR: all client */
        "mcr p15, 0, %0, c8, c7, 0\n"   /* TLBIALL */
        "mcr p15, 0, %0, c7, c5, 0\n"   /* ICIALLU */
        "mcr p15, 0, %0, c7, c5, 6\n"   /* BPIALL */
        "dsb sy\n"
        "isb sy\n"
        : : "r"(0), "r"((uint32_t)(uintptr_t)mmu_ttb), "r"(0x55555555U)
        : "memory");
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    sctlr |= (1U << 0) | (1U << 2) | (1U << 11) | (1U << 12);   /* M C Z I */
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0\n"
                     "isb sy\n" : : "r"(sctlr) : "memory");
}

void hal_init(void)
{
    mmu_enable();
    timer_init();
#ifdef DEBUG_UART
#ifdef WOLFHAL
    uart_clock_pads();
    (void)whal_Uart_Init(BOARD_UART_DEV);
#else
    uart_init();
#endif
    wolfBoot_printf("wolfBoot i.MX6 SoloLite\n");
    if (!timer_running)
        wolfBoot_printf("GPT not running, timeouts are approximate\n");
#endif
}

#if defined(DISK_SDCARD) || defined(DISK_EMMC)
/* uSDHC2 root clock and pads (SD2_CLK, SD2_CMD, SD2_DAT0-3, ALT0) */
void imx_usdhc_board_init(void)
{
    uint32_t v;
    int i;

    v = IMX6SL_REG(CCM_CSCMR1) & ~CSCMR1_USDHC2_SEL_PFD0;
    IMX6SL_REG(CCM_CSCMR1) = v;
    v = IMX6SL_REG(CCM_CSCDR1) & ~CSCDR1_USDHC2_PODF_MASK;
    IMX6SL_REG(CCM_CSCDR1) = v | (1U << CSCDR1_USDHC2_PODF_SHIFT);

    for (i = 0; i < SD2_PIN_COUNT; i++) {
        iomux_set(MUX_SD2_CLK + (uint32_t)(i * 4),
            PAD_SD2_CLK + (uint32_t)(i * 4), 0, USDHC_PAD_CTRL);
    }
}

#ifndef SDHCI_SDMA_DISABLED
/* SDMA cache maintenance by MVA on the 32-byte Cortex-A9 L1 line, since
 * hal_init() runs wolfBoot with the D-cache on. */
void sdhci_platform_dma_prepare(void *buf, uint32_t sz, int is_write)
{
    uintptr_t start = (uintptr_t)buf & ~31U;
    uintptr_t end = ((uintptr_t)buf + sz + 31U) & ~31U;
    uintptr_t addr;

    for (addr = start; addr < end; addr += 32U) {
        if (is_write) /* DCCMVAC */
            __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" : : "r"(addr) : "memory");
        else /* DCCIMVAC */
            __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" : : "r"(addr) : "memory");
    }
    __asm__ volatile("dsb sy" : : : "memory");
}

void sdhci_platform_dma_complete(void *buf, uint32_t sz, int is_write)
{
    uintptr_t start = (uintptr_t)buf & ~31U;
    uintptr_t end = ((uintptr_t)buf + sz + 31U) & ~31U;
    uintptr_t addr;

    if (is_write)
        return;
    for (addr = start; addr < end; addr += 32U) /* DCIMVAC */
        __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" : : "r"(addr) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
}
#endif /* !SDHCI_SDMA_DISABLED */
#endif /* DISK_SDCARD || DISK_EMMC */

/* Hand over with the MMU and caches off, as the Linux ARM boot protocol
 * requires: write back everything the copy left dirty, then disable. */
void hal_prepare_boot(void)
{
    uint32_t sctlr;

    __asm__ volatile("cpsid if" ::: "memory");
#if defined(DISK_SDCARD) || defined(DISK_EMMC)
    /* Reset the controller for Linux */
    sdhci_shutdown();
#endif
    dcache_setway(1);
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    sctlr &= ~((1U << 0) | (1U << 2) | (1U << 12));
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0\n"
                     "isb sy\n" : : "r"(sctlr) : "memory");
    __asm__ volatile(
        "mov r0, #0\n"
        "mcr p15, 0, r0, c7, c5, 0\n"   /* ICIALLU */
        "mcr p15, 0, r0, c7, c5, 6\n"   /* BPIALL */
        "mcr p15, 0, r0, c8, c7, 0\n"   /* TLBIALL */
        "dsb sy\n"
        "isb sy\n"
        : : : "r0", "memory");
}

#ifndef WOLFHAL /* hal/wolfhal.c provides these */
int RAMFUNCTION hal_flash_write(uint32_t address, const uint8_t *data, int len)
{
    (void)address; (void)data; (void)len;
    return 0;
}

int RAMFUNCTION hal_flash_erase(uint32_t address, int len)
{
    (void)address; (void)len;
    return 0;
}

void RAMFUNCTION hal_flash_unlock(void) { }
void RAMFUNCTION hal_flash_lock(void) { }
#endif

#ifdef MMU
void *hal_get_dts_address(void)
{
    return NULL;
}

void *hal_get_dts_update_address(void)
{
    return NULL;
}
#endif /* MMU */

#endif /* TARGET_imx6sl */
