/* sdhci.c
 *
 * Cadence SD Host Controller Interface (SDHCI) Driver
 * Generic implementation supporting SD cards and eMMC.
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

#include "sdhci.h"

#if defined(DISK_SDCARD) || defined(DISK_EMMC)

#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include "printf.h"
#include "hal.h"
#include "disk.h"

/* ============================================================================
 * Platform DMA cache maintenance (weak defaults - override in HAL)
 * ============================================================================ */
#ifndef SDHCI_SDMA_DISABLED
void __attribute__((weak)) sdhci_platform_dma_prepare(
    void *buf, uint32_t sz, int is_write)
{
    (void)buf; (void)sz; (void)is_write;
}
void __attribute__((weak)) sdhci_platform_dma_complete(
    void *buf, uint32_t sz, int is_write)
{
    (void)buf; (void)sz; (void)is_write;
}
#endif

#ifdef SDHCI_BLOCK_VIA_PDMA
/* Staging-buffer copy path (SDHCI_BLOCK_VIA_PDMA): for boards whose final
 * destination is not directly CPU-writable, blocks are read by PIO into a
 * staging buffer and then handed to the platform to land at the destination.
 * Weak defaults make the path a plain memcpy + watchdog no-op; a platform that
 * needs a DMA engine (e.g. the MPFS250 PDMA-to-DDR path) overrides these.
 * sdhci_platform_block_copy returns < 0 if the data cannot be landed. */
int __attribute__((weak)) sdhci_platform_block_copy(
    void *dst, const void *src, uint32_t len)
{
    memcpy(dst, src, len);
    return 0;
}
#endif

/* Watchdog service hook, called by the bounded busy waits on every
 * build. A platform with a hardware watchdog overrides it. */
void __attribute__((weak)) sdhci_platform_wdt_pet(void)
{
}

/* ============================================================================
 * Internal state
 * ============================================================================ */

static uint32_t g_sector_count;
static uint32_t g_sector_size;
static uint32_t g_bus_width = 1;
static uint32_t g_rca = 0; /* SD Card Relative Address */
static int g_sd_byte_addr = 0; /* SDSC: data commands take a byte address */
#ifdef DISK_SDCARD
/* Set once sdhci_uhs_recover() has switched the host to 1.8V signaling.
 * SD-only: UHS-I signaling does not apply to eMMC. */
static int g_uhs_recovered = 0;
#endif /* DISK_SDCARD */

/* MMC Interrupt state - volatile for interrupt handler access */
static volatile uint32_t g_mmc_irq_status = 0;
static volatile int g_mmc_irq_pending = 0;

/* Microsecond delay using hardware timer */
static void udelay(uint32_t us)
{
    uint64_t end = hal_get_timer_us() + us;
    while (hal_get_timer_us() < end);
}

/* ============================================================================
 * Register Access Helpers
 * ============================================================================ */

/* Read 32-bit register at offset */
#define SDHCI_REG(offset) sdhci_reg_read(offset)

/* Write 32-bit register at offset */
#define SDHCI_REG_SET(offset, val) sdhci_reg_write(offset, val)

/* Read-modify-write helper */
static inline void sdhci_reg_or(uint32_t offset, uint32_t val)
{
    sdhci_reg_write(offset, sdhci_reg_read(offset) | val);
}

static inline void sdhci_reg_and(uint32_t offset, uint32_t val)
{
    sdhci_reg_write(offset, sdhci_reg_read(offset) & val);
}

/* ============================================================================
 * PHY Register Access
 * ============================================================================ */

/* Write to SD/eMMC PHY register via HRS04 */
static void sdhci_phy_write(uint8_t phy_addr, uint8_t delay_val)
{
    uint32_t phycfg;

#ifdef DEBUG_SDHCI
    wolfBoot_printf("sdhci_phy_write: phyaddr: 0x%08x, delay_value: %d\n",
        phy_addr, delay_val);
#endif

    /* Wait for ACK to clear */
    while ((SDHCI_REG(SDHCI_HRS04) & SDHCI_HRS04_UIS_ACK) == 0);

    /* Set address and delay value */
    phycfg = ((uint32_t)phy_addr & SDHCI_HRS04_UIS_ADDR_MASK) |
             ((uint32_t)delay_val << SDHCI_HRS04_UIS_WDATA_SHIFT);
    SDHCI_REG_SET(SDHCI_HRS04, phycfg);

    /* Send write request */
    SDHCI_REG_SET(SDHCI_HRS04, phycfg | SDHCI_HRS04_UIS_WR);
    /* Wait for ACK */
    while ((SDHCI_REG(SDHCI_HRS04) & SDHCI_HRS04_UIS_ACK) == 0);

    /* Clear write request */
    SDHCI_REG_SET(SDHCI_HRS04, phycfg);
    SDHCI_REG_SET(SDHCI_HRS04, 0);
}

/* ============================================================================
 * Interrupt Handler
 * ============================================================================ */

void sdhci_irq_handler(void)
{
    uint32_t status = SDHCI_REG(SDHCI_SRS12);

    /* Check for DMA interrupt (SDMA boundary crossing) */
    if (status & SDHCI_SRS12_DMAINT) {
        /* Read the next DMA address saved by the controller */
        uint32_t addr_lo = SDHCI_REG(SDHCI_SRS22);
        uint32_t addr_hi = SDHCI_REG(SDHCI_SRS23);

        /* Clear DMA interrupt status before restarting */
        SDHCI_REG_SET(SDHCI_SRS12, SDHCI_SRS12_DMAINT);
#if defined(__riscv)
        asm volatile("fence iorw, iorw" ::: "memory");
#elif defined(__aarch64__)
        asm volatile("dsb sy" ::: "memory");
#endif

        /* Write SDMA address to resume transfer.
         * Per SDHCI v4 spec: write high 32 bits first, then low 32 bits.
         * Writing the low address (SRS22 / offset 0x058) triggers the
         * DMA engine to resume. */
        SDHCI_REG_SET(SDHCI_SRS23, addr_hi);
        SDHCI_REG_SET(SDHCI_SRS22, addr_lo);

        g_mmc_irq_status |= SDHCI_IRQ_FLAG_DMAINT;
    }

    /* Check for transfer complete */
    if (status & SDHCI_SRS12_TC) {
        g_mmc_irq_status |= SDHCI_IRQ_FLAG_TC;
        SDHCI_REG_SET(SDHCI_SRS12, SDHCI_SRS12_TC); /* Clear interrupt */
    }

    /* Check for command complete */
    if (status & SDHCI_SRS12_CC) {
        g_mmc_irq_status |= SDHCI_IRQ_FLAG_CC;
        SDHCI_REG_SET(SDHCI_SRS12, SDHCI_SRS12_CC); /* Clear interrupt */
    }

    /* Check for data timeout error */
    if (status & SDHCI_SRS12_EDT) {
        g_mmc_irq_status |= SDHCI_IRQ_FLAG_ERROR;
        SDHCI_REG_SET(SDHCI_SRS12, SDHCI_SRS12_EDT); /* Clear interrupt */
    }

    /* Check for any other errors */
    if (status & SDHCI_SRS12_EINT) {
        g_mmc_irq_status |= SDHCI_IRQ_FLAG_ERROR;
        /* Clear all error status bits */
        SDHCI_REG_SET(SDHCI_SRS12, (status & SDHCI_SRS12_ERR_STAT));
    }

    /* Signal that interrupt was handled */
    g_mmc_irq_pending = 1;

#ifdef DEBUG_SDHCI_IRQ
    wolfBoot_printf("sdhci_irq_handler: status=0x%08X, flags=0x%02X\n",
        status, g_mmc_irq_status);
#endif
}

/* Enable SDHCI interrupts for SDMA transfer */
static void sdhci_enable_sdma_interrupts(void)
{
    /* Enable signal interrupts for: DMA, Transfer Complete, Command Complete,
     * Data Timeout Error */
    uint32_t sig_enable = SDHCI_SRS14_DMAINT_IE |
                          SDHCI_SRS14_TC_IE |
                          SDHCI_SRS14_CC_IE |
                          SDHCI_SRS14_EDT_IE;
    sdhci_reg_or(SDHCI_SRS14, sig_enable);

    /* Clear any pending interrupt state */
    g_mmc_irq_status = 0;
    g_mmc_irq_pending = 0;
}

/* Disable SDHCI signal interrupts (status enables remain for polling) */
static void sdhci_disable_sdma_interrupts(void)
{
    uint32_t reg = SDHCI_REG(SDHCI_SRS14);
    reg &= ~(SDHCI_SRS14_DMAINT_IE |
             SDHCI_SRS14_TC_IE |
             SDHCI_SRS14_CC_IE |
             SDHCI_SRS14_EDT_IE);
    SDHCI_REG_SET(SDHCI_SRS14, reg);
}

/* Wait for SDHCI interrupt with timeout.
 * Supports both hardware interrupt and polling modes:
 * - Interrupt mode: g_mmc_irq_pending set by sdhci_irq_handler() via platform ISR
 * - Polling mode: directly reads SRS12 status register and calls handler */
static int sdhci_wait_irq(uint32_t expected_flags, uint32_t timeout)
{
    uint32_t pet = 0;

    while (timeout-- > 0) {
        /* Poll SRS12 directly for platforms without interrupt routing.
         * In interrupt mode this is redundant (bits already cleared by ISR). */
        uint32_t status = SDHCI_REG(SDHCI_SRS12);
        if (status & (SDHCI_SRS12_TC | SDHCI_SRS12_CC | SDHCI_SRS12_DMAINT |
                      SDHCI_SRS12_EDT | SDHCI_SRS12_EINT)) {
            sdhci_irq_handler();
        }

        if (g_mmc_irq_pending) {
            g_mmc_irq_pending = 0;

            /* Check for error */
            if (g_mmc_irq_status & SDHCI_IRQ_FLAG_ERROR) {
                return -1;
            }

            /* Check for expected flags */
            if (g_mmc_irq_status & expected_flags) {
                return 0;
            }
        }
        /* A watchdog that cannot be disabled counts from the last refresh, so
         * an unserviced data phase resets the chip before the timeout below. */
        if (++pet >= SDHCI_WDT_PET_INTERVAL) {
            pet = 0;
            sdhci_platform_wdt_pet();
        }
        asm volatile("nop");
    }
    return -1; /* Timeout */
}

/* ============================================================================
 * Timeout Configuration
 * ============================================================================ */

static int sdhci_set_timeout(uint32_t timeout_us)
{
    uint32_t reg, i, tcfclk, tcfclk_mhz, tcfclk_khz, timeout_val, dtcv;

    /* read capabilities to determine timeout clock frequency and unit (MHz or kHz) */
    reg = SDHCI_REG(SDHCI_SRS16);
    tcfclk_khz = (reg & SDHCI_SRS16_TCF_MASK) >> SDHCI_SRS16_TCF_SHIFT;
    /* Default timeout clock frequency should be 50MHz */

    if (((reg & SDHCI_SRS16_TCU) == 0) && (timeout_us < 1000)) {
        /* invalid timeout_us value */
        return -1;
    }
    if (tcfclk_khz == 0) {
        /* reported timeout clock frequency is 0 */
        return -1;
    }

    if ((reg & SDHCI_SRS16_TCU) != 0) {
        tcfclk_khz *= 1000; /* MHz to kHz */
    }
    tcfclk_mhz = tcfclk_khz / 1000;
    if (tcfclk_mhz == 0) {
        tcfclk = tcfclk_khz;
        timeout_val = timeout_us / 1000;
    }
    else {
        tcfclk = tcfclk_mhz;
        timeout_val = timeout_us;
    }

    /* calculate the data timeout counter value */
    dtcv = 8192; /* 2^13 */
    for (i=0; i<15; i++) {
        if (timeout_val < (dtcv / tcfclk)) {
            break;
        }
        dtcv *= 2;
    }
    dtcv = i;

    /* set the data timeout counter value */
    reg = SDHCI_REG(SDHCI_SRS11);
    reg &= ~SDHCI_SRS11_DTCV_MASK;
    reg |= (dtcv << SDHCI_SRS11_DTCV_SHIFT) & SDHCI_SRS11_DTCV_MASK;
    SDHCI_REG_SET(SDHCI_SRS11, reg);

#ifdef DEBUG_SDHCI
    wolfBoot_printf("sdhci_set_timeout: timeout_val %d (%d)\n", timeout_val, dtcv);
#endif

    return 0;
}

/* ============================================================================
 * Power Control
 * ============================================================================ */

/* voltage values:
 *  0 = off
 *  SDHCI_SRS10_BVS_1_8V
 *  SDHCI_SRS10_BVS_3_0V
 *  SDHCI_SRS10_BVS_3_3V
 */
static int sdhci_set_power(uint32_t voltage)
{
    uint32_t reg;

    /* disable bus power */
    reg = SDHCI_REG(SDHCI_SRS10);
    reg &= ~SDHCI_SRS10_BP;
    SDHCI_REG_SET(SDHCI_SRS10, reg);

    if (voltage != 0) {
        /* read voltage capabilities */
        uint32_t cap2 = SDHCI_REG(SDHCI_SRS16);

        /* select voltage (if capable) */
        reg &= ~SDHCI_SRS10_BVS_MASK;
        if (voltage == SDHCI_SRS10_BVS_1_8V && (cap2 & SDHCI_SRS16_VS18)) {
            reg |= SDHCI_SRS10_BP | SDHCI_SRS10_BVS_1_8V;
        }
        else if (voltage == SDHCI_SRS10_BVS_3_0V && (cap2 & SDHCI_SRS16_VS30)) {
            reg |= SDHCI_SRS10_BP | SDHCI_SRS10_BVS_3_0V;
        }
        else if (voltage == SDHCI_SRS10_BVS_3_3V && (cap2 & SDHCI_SRS16_VS33)) {
            reg |= SDHCI_SRS10_BP | SDHCI_SRS10_BVS_3_3V;
        }
        else {
            /* voltage not supported */
            return -1;
        }
        /* should be - 0xf06 */
        SDHCI_REG_SET(SDHCI_SRS10, reg);
    }
    return 0;
}

#ifdef DISK_SDCARD
/* Recover a card that a previous stage left in UHS-I 1.8V signaling.
 *
 * A card that negotiated UHS-I only returns to 3.3V when VDD is removed --
 * CMD0 does not do it, and on boards where the card supply is a fixed rail
 * (ZCU102 among them) software cannot remove it at all. After a warm reset
 * following an OS that used UHS, the card is therefore still at 1.8V while
 * the host has come up at 3.3V. The command path tolerates the mismatch, so
 * initialization and isolated reads appear to work, but sustained data
 * transfers corrupt: Data CRC Error (SRS12 error bit 5) on PIO, and on SDMA
 * a transfer that never completes.
 *
 * The condition cannot be detected up front. The warm reset clears the
 * controller registers, so the inherited 1.8V Signaling Enable bit is gone
 * before the bootloader runs, and the corruption is marginal enough that a
 * short probe read usually succeeds. So this is driven from an actual data
 * failure: switch the host to meet the card, then let the caller retry.
 *
 * This does not help a card whose *initialization* fails for the same reason:
 * a card that has negotiated UHS-I returns to 3.3V only on a VDD cycle, and
 * on a board where the card supply is a fixed rail nothing in software can
 * produce one. Hardware-checked on an i.MX 8QuadMax MEK: switching the host
 * to 1.8V does not make the card answer CMD8 after a warm reset.
 *
 * This restores signaling the card is already using rather than initiating a
 * voltage switch, so no CMD11 sequence is involved. The g_uhs_recovered guard
 * prevents a second switch while the 1.8V switch is in effect, but
 * sdhci_uhs_recover_rollback() clears it, so after a failed retry a later
 * failing read (or the init path) can attempt the recovery again. It only runs
 * after a transfer has already failed.
 *
 * Note: on a plain 3.3V cold boot this is a guess - any first transfer
 * failure (CRC, DMA, media, controller) triggers it. The guess is
 * self-correcting: the caller must undo the switch with
 * sdhci_uhs_recover_rollback() if the retry fails, so a wrong guess
 * leaves the host where it started rather than in a voltage state the
 * card is not using.
 *
 * Returns 0 if the switch was applied and the caller should retry. */
static int sdhci_uhs_recover(void)
{
    if (g_uhs_recovered) {
        return -1; /* already tried; the failure is something else */
    }
    g_uhs_recovered = 1;

    wolfBoot_printf("SDHCI: data transfer failed at 3.3V; card appears to be "
                    "left in UHS-I by a previous stage, retrying at 1.8V\n");

    /* Stop the SD clock while the signaling level changes */
    sdhci_reg_and(SDHCI_SRS11, ~SDHCI_SRS11_SDCE);

    sdhci_reg_or(SDHCI_SRS15, SDHCI_SRS15_V18SE);
    udelay(5000); /* let the level shifter settle */

    sdhci_reg_or(SDHCI_SRS11, SDHCI_SRS11_SDCE);
    udelay(1000);

    return 0;
}

/* Undo a failed sdhci_uhs_recover(): the retry at 1.8V did not fix the
 * transfer, so this is not a warm-reset UHS condition. Restore 3.3V
 * signaling and the clock so the host is not left (for this boot and
 * the next stage) in a voltage state the card is not using. */
static void sdhci_uhs_recover_rollback(void)
{
    wolfBoot_printf("SDHCI: 1.8V retry failed, restoring 3.3V signaling\n");

    /* Roll the one-shot back with the registers: back at 3.3V with the
     * recovery spent, a real UHS-I card could never be retried. */
    g_uhs_recovered = 0;

    sdhci_reg_and(SDHCI_SRS11, ~SDHCI_SRS11_SDCE);

    sdhci_reg_and(SDHCI_SRS15, ~SDHCI_SRS15_V18SE);
    udelay(5000); /* let the level shifter settle */

    sdhci_reg_or(SDHCI_SRS11, SDHCI_SRS11_SDCE);
    udelay(1000);
}
#endif /* DISK_SDCARD */

/* ============================================================================
 * Clock Control
 * ============================================================================ */

/* Weak default: keep the CAPS-derived base clock and let the controller's
 * internal divider produce the card clock. See include/sdhci.h. */
__attribute__((weak))
uint32_t sdhci_platform_set_clock(uint32_t clock_khz, uint32_t base_clk_khz)
{
    (void)clock_khz;
    return base_clk_khz;
}

/* returns actual frequency in kHz */
static uint32_t sdhci_set_clock(uint32_t clock_khz)
{
    static uint32_t last_clock_khz = 0;
    uint32_t reg, base_clk_khz, i, mclk, freq_khz, to;

    if (last_clock_khz != 0 && last_clock_khz == clock_khz) {
        /* Already at this frequency. Return it (not 0) so that a 0 return is
         * unambiguously an error for any caller that starts checking. */
        return last_clock_khz;
    }

    /* disable clock */
    sdhci_reg_and(SDHCI_SRS11, ~SDHCI_SRS11_SDCE);

    /* get base clock */
    reg = SDHCI_REG(SDHCI_SRS16);
    base_clk_khz = (reg & SDHCI_SRS16_BCSDCLK_MASK) >> SDHCI_SRS16_BCSDCLK_SHIFT;
    base_clk_khz *= 1000; /* convert MHz to kHz */

    /* Let the platform drive its own clock tree if it needs to. Called before
     * the base-clock check so a platform whose CAPS report 0 (because the
     * module clock is owned by a PMC/BPMP and not yet running) can supply the
     * real base instead of failing here. */
    base_clk_khz = sdhci_platform_set_clock(clock_khz, base_clk_khz);
    if (base_clk_khz == 0) {
        /* No usable base clock. The SD clock was already disabled above, so
         * the controller is left idle. This path returns 0 (error), unlike
         * the "clock already set" path above which returns last_clock_khz,
         * so a 0 return is unambiguously an error for callers. */
#ifdef DEBUG_SDHCI
        wolfBoot_printf("sdhci_set_clock: no usable base clock "
                        "(CAPS and platform hook both 0)\n");
#endif
        return 0;
    }

    /* calculate divider */
    for (i=1; i<2046; i++) {
        if (((base_clk_khz / i) < clock_khz) ||
            (((base_clk_khz / i) == clock_khz) && (base_clk_khz % i) == 0)) {
            break;
        }
    }
    mclk = (i / 2);

    /* select clock frequency */
    reg = SDHCI_REG(SDHCI_SRS11);
    reg &= ~(SDHCI_SRS11_SDCFSL_MASK | SDHCI_SRS11_SDCFSH_MASK);
    reg |= (((mclk & 0x0FF) << SDHCI_SRS11_SDCFSL_SHIFT) & SDHCI_SRS11_SDCFSL_MASK);  /* lower 8 bits */
    reg |= (((mclk & 0x300) >> 2) & SDHCI_SRS11_SDCFSH_MASK);  /* upper 2 bits */
    reg |= SDHCI_SRS11_ICE; /* clock enable */
    reg &= ~SDHCI_SRS11_CGS; /* select clock */
    SDHCI_REG_SET(SDHCI_SRS11, reg);
    freq_khz = base_clk_khz / i;

    /* wait for clock to stabilize (bounded: a controller whose base clock is
     * supplied by a platform hook may never assert ICS if that clock is not
     * actually running, and an unbounded spin here hangs the boot) */
    to = 100000U;
    while ((SDHCI_REG(SDHCI_SRS11) & SDHCI_SRS11_ICS) == 0 && to > 0U) {
        to--;
    }
    if ((SDHCI_REG(SDHCI_SRS11) & SDHCI_SRS11_ICS) == 0) {
#ifdef DEBUG_SDHCI
        wolfBoot_printf("sdhci_set_clock: internal clock never stabilized\n");
#endif
        return 0;
    }

    /* enable clock */
    sdhci_reg_or(SDHCI_SRS11, SDHCI_SRS11_SDCE);
    last_clock_khz = clock_khz;

#ifdef DEBUG_SDHCI
    wolfBoot_printf("sdhci_set_clock: requested khz: %d, actual khz: %d\n",
        clock_khz, freq_khz);
#endif

    return freq_khz;
}

/* ============================================================================
 * Command Response Helpers
 * ============================================================================ */

static uint32_t sdhci_get_response_type(uint8_t resp_type)
{
    uint32_t cmd_reg;
    switch (resp_type) {
        case SDHCI_RESP_R2:
            cmd_reg = (SDHCI_SRS03_RESP_136 | SDHCI_SRS03_CRCCE);
            break;
        case SDHCI_RESP_R3:
        case SDHCI_RESP_R4:
            cmd_reg = SDHCI_SRS03_RESP_48;
            break;
        case SDHCI_RESP_R1:
        case SDHCI_RESP_R5:
        case SDHCI_RESP_R6:
        case SDHCI_RESP_R7:
            cmd_reg = (SDHCI_SRS03_RESP_48 | SDHCI_SRS03_CRCCE | SDHCI_SRS03_CICE);
            break;
        case SDHCI_RESP_R1B:
        case SDHCI_RESP_R5B:
            cmd_reg = (SDHCI_SRS03_RESP_48B | SDHCI_SRS03_CRCCE | SDHCI_SRS03_CICE);
            break;
        case SDHCI_RESP_NONE:
        default:
            cmd_reg = SDHCI_SRS03_RESP_NONE;
            break;
    }
    return cmd_reg;
}

/* ============================================================================
 * Command Sending
 * ============================================================================ */

#define DEVICE_BUSY 1

/* Register-read budget for the inhibit/reset waits below. Large, because it
 * bounds a wedged controller rather than a normal one; the loops that spend it
 * pet the watchdog, or on a platform whose watchdog cannot be disabled (the
 * PolarFire MSS pair) error recovery would be cut short by a chip reset. */
#ifndef SDHCI_INHIBIT_TIMEOUT
#define SDHCI_INHIBIT_TIMEOUT   1000000U
#endif

/* SRS12 error bits from the last command. sdhci_cmd() clears SRS12 as soon as
 * the command returns, so a caller that needs to tell a silent card from a
 * broken link has to be handed the bits rather than read them back. */
static uint32_t g_last_cmd_err;

/* Reset data and command lines to recover from errors.
 *
 * Returns 0 once the lines are idle, -1 if either the reset or the inhibit
 * bits never clear. The post-reset wait belongs here rather than at the call
 * sites: a bounded reset that leaves the caller spinning on CICMD/CIDAT moves
 * the hang instead of removing it. */
static int sdhci_reset_lines(void)
{
    uint32_t to = SDHCI_INHIBIT_TIMEOUT;

    sdhci_reg_or(SDHCI_SRS11, SDHCI_SRS11_RESET_DAT_CMD);
    while ((SDHCI_REG(SDHCI_SRS11) & SDHCI_SRS11_RESET_DAT_CMD) != 0 &&
           to > 0) {
        sdhci_platform_wdt_pet();
        to--;
    }
    if ((SDHCI_REG(SDHCI_SRS11) & SDHCI_SRS11_RESET_DAT_CMD) != 0) {
        return -1;
    }
    to = SDHCI_INHIBIT_TIMEOUT;
    while ((SDHCI_REG(SDHCI_SRS09) &
            (SDHCI_SRS09_CICMD | SDHCI_SRS09_CIDAT)) != 0 && to > 0) {
        sdhci_platform_wdt_pet();
        to--;
    }
    if ((SDHCI_REG(SDHCI_SRS09) &
            (SDHCI_SRS09_CICMD | SDHCI_SRS09_CIDAT)) != 0) {
        return -1;
    }
    return 0;
}

/* Wait for the command line to leave the inhibited state.
 *
 * A command that timed out leaves Command Inhibit (CMD) set, and only a
 * CMD-line reset clears it. An unbounded wait here therefore hangs the boot
 * on the first failed command instead of returning the error: the caller
 * never sees it, so nothing can retry or recover. Bound the wait and reset
 * the lines if it does not clear. */
static int sdhci_wait_cmd_idle(void)
{
    uint32_t to = SDHCI_INHIBIT_TIMEOUT;

    while ((SDHCI_REG(SDHCI_SRS09) & SDHCI_SRS09_CICMD) != 0 && to > 0) {
        sdhci_platform_wdt_pet();
        to--;
    }
    if ((SDHCI_REG(SDHCI_SRS09) & SDHCI_SRS09_CICMD) != 0) {
        return sdhci_reset_lines();
    }
    return 0;
}

static int sdhci_send_cmd_internal(uint32_t cmd_type,
    uint32_t cmd_index, uint32_t cmd_arg, uint8_t resp_type)
{
    int status = 0;
    uint32_t cmd_reg;
    uint32_t timeout = 0x000FFFFF;

    g_last_cmd_err = 0;

#ifdef DEBUG_SDHCI
    wolfBoot_printf("sdhci_send_cmd: cmd_index: %d, cmd_arg: %08X, resp_type: %d\n",
        cmd_index, cmd_arg, resp_type);
#endif

    /* wait for command line to be idle. A line that will not come back
     * cannot carry a command, so fail rather than write SRS03 into it. */
    if (sdhci_wait_cmd_idle() != 0) {
        wolfBoot_printf("sdhci_send_cmd: cmd %u: command line stuck busy\n",
            cmd_index);
        return -1;
    }

    /* set command argument and command transfer registers */
    SDHCI_REG_SET(SDHCI_SRS02, cmd_arg);
    cmd_reg =
        ((cmd_index << SDHCI_SRS03_CIDX_SHIFT) & SDHCI_SRS03_CIDX_MASK) |
        ((cmd_type << SDHCI_SRS03_CT_SHIFT) & SDHCI_SRS03_CT_MASK) |
        sdhci_get_response_type(resp_type);

    SDHCI_REG_SET(SDHCI_SRS03, cmd_reg);

    /* wait for command complete or error */
    while ((SDHCI_REG(SDHCI_SRS12) & (SDHCI_SRS12_CC | SDHCI_SRS12_TC |
        SDHCI_SRS12_EINT)) == 0 && --timeout > 0);

    if (timeout == 0) {
        wolfBoot_printf("sdhci_send_cmd: cmd %u arg 0x%08X resp %u: "
            "timeout waiting for command complete\n",
            cmd_index, cmd_arg, resp_type);
        status = -1; /* error */
    }
    else if (SDHCI_REG(SDHCI_SRS12) & SDHCI_SRS12_EINT) {
        wolfBoot_printf("sdhci_send_cmd: cmd %u arg 0x%08X resp %u: "
            "error SRS12=0x%08X\n",
            cmd_index, cmd_arg, resp_type, SDHCI_REG(SDHCI_SRS12));
        g_last_cmd_err = SDHCI_REG(SDHCI_SRS12) & SDHCI_SRS12_ERR_STAT;
        status = -1; /* error */
    }

    SDHCI_REG_SET(SDHCI_SRS12, SDHCI_SRS12_CC); /* clear command complete */
    if (sdhci_wait_cmd_idle() != 0) {
        /* Reported even when the command itself already failed: a line that
         * will not go idle afterwards is a separate fault, and it is the
         * next command that pays for it. g_last_cmd_err stays 0 here - the
         * controller raised no error, the line simply never released. */
        wolfBoot_printf("sdhci_send_cmd: cmd %u: command line stuck busy "
            "after completion\n", cmd_index);
        if (status == 0) {
            status = -1;
        }
    }

    if (status == 0) {
        /* check for device busy */
        if (resp_type == SDHCI_RESP_R1 || resp_type == SDHCI_RESP_R1B) {
            uint32_t resp = SDHCI_REG(SDHCI_SRS04);
            #define CARD_STATUS_READY_FOR_DATA (1U << 8)
            if ((resp & CARD_STATUS_READY_FOR_DATA) == 0) {
                status = DEVICE_BUSY; /* card is busy */
            }
        }
    }

    return status;
}

int sdhci_cmd(uint32_t cmd_index, uint32_t cmd_arg, uint8_t resp_type)
{
    /* send command */
    int status = sdhci_send_cmd_internal(SDHCI_SRS03_CMD_NORMAL, cmd_index,
        cmd_arg, resp_type);

    /* clear all status interrupts
     * (except current limit, card interrupt/removal/insert) */
    SDHCI_REG_SET(SDHCI_SRS12, ~(SDHCI_SRS12_ECL |
                      SDHCI_SRS12_CINT |
                      SDHCI_SRS12_CR |
                      SDHCI_SRS12_CIN));

    return status;
}

/* Worst-case programming time (erase) in milliseconds. Finite, so a
 * removed card or a card stuck in the programming state fails with an
 * I/O error instead of spinning forever. The budget is sized
 * for an erase because sdhci_wait_busy() is the wait after every R1b
 * command, erase included; the watchdog is serviced inside both loops
 * so a long wait cannot turn into a reset. */
#ifndef SDHCI_WAIT_BUSY_TIMEOUT_MS
#define SDHCI_WAIT_BUSY_TIMEOUT_MS 30000
#endif

static int sdhci_wait_busy(int check_dat0)
{
    uint32_t status;
    uint64_t start = hal_get_timer_us();
    /* Compare in microseconds: a 64-bit division inside the poll loop
     * pulls in a libgcc helper call on 32-bit targets. */
    const uint64_t timeout_us = (uint64_t)SDHCI_WAIT_BUSY_TIMEOUT_MS * 1000U;

    if (check_dat0) {
        /* wait for DATA0 not busy */
        while ((SDHCI_REG(SDHCI_SRS09) & SDHCI_SRS09_DAT0_LVL) == 0) {
            sdhci_platform_wdt_pet();
            if (hal_get_timer_us() - start > timeout_us)
                return -1;
        }
    }
    /* Wait for CMD13. The deadline is deliberately shared with the DAT0
     * wait above rather than re-armed, so the whole call stays bounded
     * by one timeout instead of two. */
    while ((status = sdhci_cmd(MMC_CMD13_SEND_STATUS,
        (g_rca << SD_RCA_SHIFT), SDHCI_RESP_R1)) == DEVICE_BUSY) {
        sdhci_platform_wdt_pet();
        if (hal_get_timer_us() - start > timeout_us)
            return -1;
    }
    return status;
}

/* Full controller software reset for OS handoff: the bootloader has been
 * driving the SDHC (clocks, PIO mode, an initialized card), and handing
 * that state to the OS driver makes its re-init/tuning intermittently
 * fail.  SDHCI software-reset-all returns the host registers to their
 * power-on defaults so the OS finds a clean controller. */
void sdhci_shutdown(void)
{
    uint32_t to = 100000U;

#ifdef DISK_SDCARD
    /* If sdhci_uhs_recover() moved the host to 1.8V, put it back before handing
     * over: a software reset does not clear 1.8V Signaling Enable, so the next
     * stage would inherit a 1.8V host and an OS that powers the card at 3.3V
     * could not talk to it. 3.3V is right even though the card is still at
     * 1.8V - the card returns only on a VDD cycle, which is the next stage's
     * job (Linux does it via vmmc-supply), and that pair is what a cold boot
     * looks like. Clock left stopped; RESET_ALL follows. */
    if (g_uhs_recovered) {
        sdhci_reg_and(SDHCI_SRS11, ~(uint32_t)SDHCI_SRS11_SDCE);
        sdhci_reg_and(SDHCI_SRS15, ~(uint32_t)SDHCI_SRS15_V18SE);
        udelay(5000);   /* let the level shifter settle */
    }
#endif

    sdhci_reg_or(SDHCI_SRS11, SDHCI_SRS11_RESET_ALL);
    while ((SDHCI_REG(SDHCI_SRS11) & SDHCI_SRS11_RESET_ALL) != 0U &&
           to > 0U) {
        to--;
    }
    if ((SDHCI_REG(SDHCI_SRS11) & SDHCI_SRS11_RESET_ALL) != 0U) {
        wolfBoot_printf("sdhci_shutdown: RESET_ALL did not clear; "
            "OS may inherit a controller still in reset\n");
    }
}

/* ============================================================================
 * Response Parsing Helper
 * ============================================================================ */

/* Helper to get bits from the response registers (shared by eMMC and SD) */
static uint32_t sdhci_get_response_bits(int from, int count)
{
    uint32_t mask, ret;
    int off, shft;

    from -= 8;
    mask = ((count < 32) ? (1U << (uint32_t)count) : 0) - 1;
    off = from / 32;
    shft = from & 31;

    /* Read the response registers (SRS04-SRS07) */
    volatile uint32_t resp[4];
    resp[0] = SDHCI_REG(SDHCI_SRS04);
    resp[1] = SDHCI_REG(SDHCI_SRS05);
    resp[2] = SDHCI_REG(SDHCI_SRS06);
    resp[3] = SDHCI_REG(SDHCI_SRS07);

    ret = resp[off] >> shft;
    if ((shft + count) > 32) {
        ret |= resp[off + 1] << ((32 - shft) % 32);
    }
    return ret & mask;
}

/* ============================================================================
 * SD Card Specific Functions
 * ============================================================================ */

#ifdef DISK_SDCARD

/* Set power and send SD card initialization commands */
/* voltage: 0=off or SDHCI_SRS10_BVS_[X_X]V */
static int sdcard_power_init_seq(uint32_t voltage)
{
    int retries;
    /* SRS12 errors from the CMD8 attempt, snapshotted at the call: any later
     * command overwrites g_last_cmd_err, and on the UHS retry path a CMD0
     * runs in between. */
    uint32_t cmd8_err = 0;
    /* Set power to specified voltage */
    int status = sdhci_set_power(voltage);
#ifdef DEBUG_SDHCI
    wolfBoot_printf("sdcard_power_init: power status=%d, SRS09=0x%x, "
        "SRS10=0x%x, SRS11=0x%x, SRS12=0x%x\n",
        status,
        SDHCI_REG(SDHCI_SRS09), SDHCI_REG(SDHCI_SRS10),
        SDHCI_REG(SDHCI_SRS11), SDHCI_REG(SDHCI_SRS12));
#endif
    if (status != 0)
        return status;
    /* SD spec requires >= 1ms after power stabilizes before CMD0. */
    udelay(1000);
    /* Some cards and the ZynqMP Arasan controller need more settling
     * time after the slot-type change + soft reset in sdhci_platform_init().
     * Use a retry loop: if CMD0 fails, wait and retry (self-calibrating). */
    for (retries = 0; retries < 10; retries++) {
        status = sdhci_cmd(MMC_CMD0_GO_IDLE, 0, SDHCI_RESP_NONE);
        if (status == 0)
            break;
        udelay(10000); /* 10ms between retries */
    }
    if (status != 0) {
        wolfBoot_printf("SD: CMD0 failed after %d retries\n", retries);
    }
    else if (retries > 0) {
        wolfBoot_printf("SD: CMD0 succeeded after %d retries\n", retries);
    }
    if (status == 0) {
        /* SD spec doesn't require a delay between CMD0 and CMD8, but on
         * the Cadence SD4HC controller used by Microchip MPFS the card's
         * first CMD8 response can come back with CMD_INDEX_ERR +
         * CMD_END_BIT_ERR if CMD8 is issued immediately after CMD0.  HSS
         * does an explicit ~100 us spin between the two; we use 200 us
         * to add margin against slower-responding cards.  Applied on all
         * SDHCI platforms deliberately: the delay is harmless settle
         * margin and the SD spec permits it. */
        udelay(200);
        /* A corrupted CMD8 response can be transient while the card settles
         * after CMD0. A timeout alone is how an SD v1.x card reports that it
         * does not implement CMD8, so do not repeat that silent probe. */
        for (retries = 0; retries < 10; retries++) {
            status = sdhci_cmd(SD_CMD8_SEND_IF_COND, SD_IF_COND_27V_33V,
                SDHCI_RESP_R7);
            cmd8_err = g_last_cmd_err;
            if (status == 0 ||
                ((cmd8_err & SDHCI_SRS12_ECT) != 0 &&
                 (cmd8_err & (SDHCI_SRS12_ECCRC | SDHCI_SRS12_ECEB |
                              SDHCI_SRS12_ECI)) == 0)) {
                break;
            }
            udelay(10000);
        }
        if (status == 0 && retries > 0) {
            wolfBoot_printf("SD: CMD8 succeeded after %d retries\n", retries);
        }
#if defined(DISK_SDCARD) && defined(SDHCI_UHS_RECOVER_ON_INIT)
        if (status != 0) {
            /* Opt-in. A card a previous stage left in UHS-I is at 1.8V and
             * does not answer a 3.3V CMD8, so meet the card and retry once.
             *
             * Off by default because it cannot work where software has no way
             * to cycle card VDD, which is the only thing that returns a UHS-I
             * card to 3.3V. Hardware-checked ineffective on the i.MX 8QuadMax
             * MEK, whose card supply is a fixed rail; kept for hosts that do
             * drive bus power, where it is untested. */
            if (sdhci_uhs_recover() == 0) {
                status = sdhci_cmd(MMC_CMD0_GO_IDLE, 0, SDHCI_RESP_NONE);
                if (status == 0) {
                    udelay(200);
                    status = sdhci_cmd(SD_CMD8_SEND_IF_COND,
                        SD_IF_COND_27V_33V, SDHCI_RESP_R7);
                    cmd8_err = g_last_cmd_err;
                }
                if (status != 0) {
                    /* Not a UHS card. Restore 3.3V and put the card back in
                     * idle, since it saw a CMD0 at the wrong signaling. */
                    sdhci_uhs_recover_rollback();
                    (void)sdhci_cmd(MMC_CMD0_GO_IDLE, 0, SDHCI_RESP_NONE);
                    udelay(200);
                }
            }
        }
#endif
        if (status != 0) {
            /* An SD v1.x card does not implement CMD8 and never answers it.
             * Nothing below reads the CMD8 response - ACMD41 carries HCS,
             * which a v1.x card ignores - so a missing answer is not fatal.
             * Treating it as fatal rejected every legacy card.
             *
             * Only silence is excused. A command timeout on its own is a card
             * that did not answer; a CRC, end-bit or index error means the
             * card DID answer and the link mangled it, and continuing then
             * would run the whole init over a known-broken bus. */
            if ((cmd8_err & SDHCI_SRS12_ECT) != 0 &&
                (cmd8_err & (SDHCI_SRS12_ECCRC | SDHCI_SRS12_ECEB |
                             SDHCI_SRS12_ECI)) == 0) {
                wolfBoot_printf("SD: no CMD8 response, continuing as v1.x "
                    "card\n");
                status = 0;
            }
            else {
                wolfBoot_printf("SD: CMD8 failed, SRS12 errors 0x%08X\n",
                    cmd8_err);
            }
        }
    }
    return status;
}

/* SD card operating conditions initialization using ACMD41 */
static int sdcard_card_init(uint32_t acmd41_arg, uint32_t *ocr_reg)
{
    int status = sdhci_cmd(SD_CMD55_APP_CMD, 0, SDHCI_RESP_R1);
    if (status == 0) {
        status = sdhci_cmd(SD_ACMD41_SEND_OP_COND, acmd41_arg,
            SDHCI_RESP_R3);
        if (status == 0) {
            *ocr_reg = SDHCI_REG(SDHCI_SRS04);
        #ifdef DEBUG_SDHCI
            wolfBoot_printf("ocr_reg: 0x%08X\n", *ocr_reg);
        #endif
        }
    }
    return status;
}

/* Forward declarations for SD card functions */
static int sdcard_set_bus_width(uint32_t bus_width);
/* CMD6 status read back good and says the card lacks the function */
#define SDCARD_FUNC_UNSUPPORTED 1
static int sdcard_set_function(uint32_t function_number, uint32_t group_number);

/* A card that answers ACMD41 forever without setting OCR ready must
 * not hold the boot. The budget matches the sdhci_wait_busy() wait;
 * a healthy card reports ready in milliseconds. */
#ifndef SDCARD_ACMD41_TIMEOUT_MS
#define SDCARD_ACMD41_TIMEOUT_MS 30000
#endif

/* Full SD card initialization sequence
 * Returns 0 on success */
static int sdcard_card_full_init(void)
{
    int status = 0;
    uint32_t reg;
    uint32_t ctrl_volts, card_volts;
    uint32_t irq_restore;
    int xpc, si8r;
    int high_speed = 0;
    int has_cmd6 = 0;

    /* Set power to 3.3v and send init commands */
    ctrl_volts = SDHCI_SRS10_BVS_3_3V; /* default to 3.3v */
    status = sdcard_power_init_seq(ctrl_volts);
    if (status == 0) {
        uint32_t max_ma_3_3v, max_ma_1_8v;
        /* determine host controller capabilities */
        reg = SDHCI_REG(SDHCI_SRS18);
        max_ma_3_3v = ((reg & SDHCI_SRS18_MC33_MASK) >> SDHCI_SRS18_MC33_SHIFT) * 4;
        max_ma_1_8v = ((reg & SDHCI_SRS18_MC18_MASK) >> SDHCI_SRS18_MC18_SHIFT) * 4;
        /* does controller support eXtended Power Control (XPC)? */
        xpc = (max_ma_1_8v >= 150) && (max_ma_3_3v >= 150) ? 1 : 0;
        /* does controller support UHS-I (Ultra High Speed Interface) v1.8 signaling? */
        si8r = ((SDHCI_REG(SDHCI_SRS16) & SDHCI_SRS16_VS18) && /* 1.8v supported */
                (SDHCI_REG(SDHCI_SRS17) & (SDHCI_SRS17_DDR50 | /* DDR50, SDR104 or SDR50 supported */
                                  SDHCI_SRS17_SDR104 |
                                  SDHCI_SRS17_SDR50))) ? 1 : 0;
    #ifdef DEBUG_SDHCI
        wolfBoot_printf("sdcard_init: xpc:%d, si8r:%d, max_ma (3.3v:%d 1.8v:%d)\n",
            xpc, si8r, max_ma_3_3v, max_ma_1_8v);
    #endif
    }

    if (status == 0) {
        reg = 0;
        /* get operating conditions */
        status = sdcard_card_init(0, &reg);
        if (status == 0) {
            /* pick host and card operating voltages */
            if (reg & SDCARD_REG_OCR_3_3_3_4) { /* 3.3v - 3.4v */
                card_volts = SDCARD_REG_OCR_3_3_3_4;
            }
            else if (reg & SDCARD_REG_OCR_3_2_3_3) { /* 3.2v - 3.3v */
                card_volts = SDCARD_REG_OCR_3_2_3_3;
            }
            else if (reg & SDCARD_REG_OCR_3_1_3_2) { /* 3.1v - 3.2v */
                card_volts = SDCARD_REG_OCR_3_1_3_2;
            }
            else if (reg & SDCARD_REG_OCR_3_0_3_1) { /* 3.0v - 3.1v */
                card_volts = SDCARD_REG_OCR_3_0_3_1;
                ctrl_volts = SDHCI_SRS10_BVS_3_0V;
            }
            else if (reg & SDCARD_REG_OCR_2_9_3_0) { /* 2.9v - 3.0v */
                card_volts = SDCARD_REG_OCR_2_9_3_0;
                ctrl_volts = SDHCI_SRS10_BVS_3_0V;
            }
            else { /* default to v3.3 */
                card_volts = SDCARD_REG_OCR_3_3_3_4;
            }
            /* if needed change operating voltage and re-init */
            if (ctrl_volts != SDHCI_SRS10_BVS_3_3V) {
            #ifdef DEBUG_SDHCI
                wolfBoot_printf("sdcard_init: changing operating voltage to 3.0v\n");
            #endif
                status = sdcard_power_init_seq(ctrl_volts);
            }
        }
    }

    if (status == 0) {
        uint64_t start = hal_get_timer_us();
        const uint64_t timeout_us =
            (uint64_t)SDCARD_ACMD41_TIMEOUT_MS * 1000U;
        /* configure operating conditions */
        uint32_t cmd_arg = SDCARD_ACMD41_HCS;
        cmd_arg |= card_volts;
        if (si8r) {
            cmd_arg |= SDCARD_REG_OCR_S18RA;
        }
        if (xpc) {
            cmd_arg |= SDCARD_REG_OCR_XPC;
        }
    #ifdef DEBUG_SDHCI
        wolfBoot_printf("sdcard_init: sending OCR arg: 0x%08X\n", cmd_arg);
    #endif

        /* retry until OCR ready; a card that never sets it must not
         * hold the boot, so bound the poll like sdhci_wait_busy() and
         * service the watchdog inside it */
        do {
            status = sdcard_card_init(cmd_arg, &reg);
            if (status != 0 || (reg & SDCARD_REG_OCR_READY) != 0)
                break;
            sdhci_platform_wdt_pet();
            if (hal_get_timer_us() - start > timeout_us)
                status = -1;
        } while (status == 0);
    }

    if (status == 0) {
        g_sd_byte_addr = ((reg & SDCARD_REG_OCR_CCS) == 0);
    }

    if (status == 0) {
        /* Get card identification */
        status = sdhci_cmd(MMC_CMD2_ALL_SEND_CID, 0, SDHCI_RESP_R2);
    }

    if (status == 0) {
        /* Set relative address - SD card assigns its own RCA */
        status = sdhci_cmd(MMC_CMD3_SET_REL_ADDR, 0, SDHCI_RESP_R6);
    }

    if (status == 0) {
        g_rca = ((SDHCI_REG(SDHCI_SRS04) >> SD_RCA_SHIFT) & 0xFFFF);
    #ifdef DEBUG_SDHCI
        wolfBoot_printf("sdcard_init: rca: %d\n", g_rca);
    #endif
    }

    if (status == 0) {
        /* read CSD register from device */
        status = sdhci_cmd(MMC_CMD9_SEND_CSD, g_rca << SD_RCA_SHIFT,
            SDHCI_RESP_R2);
    }

    if (status == 0) {
        /* Get sector size and count */
        uint32_t csd_struct;
        uint32_t bl_len, c_size, c_size_mult;
        bl_len = sdhci_get_response_bits(22, 4);
        g_sector_size = (1U << bl_len);

        csd_struct = sdhci_get_response_bits(126, 2);
        switch (csd_struct) {
            case 0:
                c_size = sdhci_get_response_bits(62, 12);
                c_size_mult = sdhci_get_response_bits(47, 3);
                g_sector_count = (c_size + 1) << (c_size_mult + 2);
                break;
            case 1:
                c_size = sdhci_get_response_bits(48, 22);
                g_sector_count = (c_size + 1) << 10;
                break;
            default:
                /* invalid CSD structure */
                status = -1;
                break;
        }
    #ifdef DEBUG_SDHCI
        wolfBoot_printf("sdcard_init: csd_version: %d, sector: size %d count %d\n",
            csd_struct, g_sector_size, g_sector_count);
    #endif
    }

    if (status == 0) {
        /* select card */
        status = sdhci_cmd(MMC_CMD7_SELECT_CARD, g_rca << SD_RCA_SHIFT,
            SDHCI_RESP_R1B);
        if (status == DEVICE_BUSY) {
            status = sdhci_wait_busy(1);
        }
    }

    irq_restore = SDHCI_REG(SDHCI_SRS13);
    if (status == 0) {
        /* disable card insert interrupt while changing bus width to avoid false triggers */
        SDHCI_REG_SET(SDHCI_SRS13, (irq_restore & ~SDHCI_SRS13_CINT_SE));

        status = sdcard_set_bus_width(4);
    }

    if (status == 0) {
        /* Get SCR registers - 8 bytes */
        uint32_t scr_reg[SCR_REG_DATA_SIZE/sizeof(uint32_t)];
        status = sdhci_read(SD_ACMD51_SEND_SCR, 0, scr_reg,
            sizeof(scr_reg));
        if (status == 0) {
            has_cmd6 = (((uint8_t*)scr_reg)[0] & SCR_SD_SPEC_MASK) != 0;
        }
    }

    if (status == 0) {
        /* The SCR read set the block length to 8. SDHC/SDXC cards ignore
         * that, but an SDSC card keeps it for every later read. */
        status = sdhci_cmd(SD_CMD16, SDHCI_BLOCK_SIZE, SDHCI_RESP_R1);
    }

    if (status == 0 && has_cmd6) {
        /* set UHS mode to SDR25 and driver strength to Type B. A card that
         * has no CMD6 or reports no SDR25 stays at default speed. */
        uint32_t card_access_mode = SDCARD_SWITCH_ACCESS_MODE_SDR25;
        status = sdcard_set_function(card_access_mode, 1);
        high_speed = (status == 0);
        if (status == SDCARD_FUNC_UNSUPPORTED) {
            status = 0;
        }
        if (high_speed) {
            /* set driver strength */
            reg = SDHCI_REG(SDHCI_SRS15);
            reg &= ~SDHCI_SRS15_DSS_MASK;
            reg |= SDHCI_SRS15_DSS_TYPE_B; /* default */
            SDHCI_REG_SET(SDHCI_SRS15, reg);

            /* enable high speed */
            sdhci_reg_or(SDHCI_SRS10, SDHCI_SRS10_HSE);

            /* set UHS mode */
            reg = SDHCI_REG(SDHCI_SRS15);
            reg &= ~SDHCI_SRS15_UMS_MASK;
            reg |= SDHCI_SRS15_UMS_SDR25;
            SDHCI_REG_SET(SDHCI_SRS15, reg);
        }
    }

    if (status == 0) {
        /* Leave the 400 kHz identification clock: 50 MHz in high speed,
         * 25 MHz at default speed */
        uint32_t clock_khz = high_speed ? SDHCI_CLK_50MHZ : SDHCI_CLK_25MHZ;
        if (sdhci_set_clock(clock_khz) == 0) {
            wolfBoot_printf("SD: failed to set %dkHz clock\n", clock_khz);
            status = -1;
        }
    }

    SDHCI_REG_SET(SDHCI_SRS13, irq_restore); /* re-enable interrupt */

    return status;
}

/* Set SD card bus width using ACMD6 */
static int sdcard_set_bus_width(uint32_t bus_width)
{
    int status;

    if (bus_width == g_bus_width) {
        /* nothing to do */
        return 0;
    }

    /* set bus width */
    status = sdhci_cmd(SD_CMD55_APP_CMD, g_rca << SD_RCA_SHIFT,
        SDHCI_RESP_R1);
    if (status == 0) {
        uint32_t cmd_arg = (bus_width == 4) ? 2 : 0;
        status = sdhci_cmd(SD_ACMD6_SET_BUS_WIDTH, cmd_arg, SDHCI_RESP_R1);
        if (status == 0) {
            /* change host bus width */
            if (bus_width == 4) {
                sdhci_reg_or(SDHCI_SRS10, SDHCI_SRS10_DTW);
            }
            else {
                sdhci_reg_and(SDHCI_SRS10, ~SDHCI_SRS10_DTW);
            }
        }
    }
    return status;
}

/* Check or set SD card switch function/group
 * Returns 0 if supported, SDCARD_FUNC_UNSUPPORTED if the card says it is not,
 * negative on a transfer error or when the function stays busy */
static int sdcard_send_switch_function(uint32_t mode, uint32_t function_number,
    uint32_t group_number)
{
    int status;
    uint32_t timeout = 4;
    uint32_t cmd_arg;
    uint32_t func_status[64/sizeof(uint32_t)]; /* fixed 512 bits */
    uint8_t* p_func_status = (uint8_t*)func_status;

    if (group_number < 1 || group_number > 6 || function_number > 15) {
        return -1; /* Invalid group or function number */
    }

    cmd_arg = (function_number << ((group_number - 1) * 4));
    do {
        /* first run check to see if function is supported */
        status = sdhci_read(SD_CMD6_SWITCH_FUNC,
            (mode | cmd_arg),
            func_status, sizeof(func_status));
        if (status == 0) {
            /* check if busy */
            /* data structure version 368:375
             * (0=supported only, 1=supported and busy) */
            if (p_func_status[17] == 1) {
                /* busy status: group 1 272:287 */
                if ((p_func_status[29 -
                        ((group_number-1)*2)] & (1 << function_number))) {
                    continue; /* busy */
                }
            }

            /* supported: group 1 415:400 */
            if ((p_func_status[13 -
                    ((group_number-1)*2)] & (1 << function_number))) {
                status = 0; /* supported */
            }
            else {
                status = SDCARD_FUNC_UNSUPPORTED;
            }
            break;
        }
    } while (status == 0 && --timeout > 0); /* retry until function not busy */

    if (timeout == 0) {
        /* Card stayed busy until the retry budget ran out. */
        status = -1;
    }
    return status;
}

/* Set SD card function (check first, then switch). Returns 0 once switched,
 * SDCARD_FUNC_UNSUPPORTED when the check reports the function missing,
 * negative when either command fails. */
static int sdcard_set_function(uint32_t function_number, uint32_t group_number)
{
    /* send check first */
    int status = sdcard_send_switch_function(SDCARD_SWITCH_FUNC_MODE_CHECK,
        function_number, group_number);
    if (status != 0) {
        return status;
    }
    /* send switch function */
    status = sdcard_send_switch_function(SDCARD_SWITCH_FUNC_MODE_SWITCH,
        function_number, group_number);
    /* the check passed, so a refusal here is an error */
    return (status == SDCARD_FUNC_UNSUPPORTED) ? -1 : status;
}

#endif /* DISK_SDCARD */

/* ============================================================================
 * eMMC Specific Functions
 * ============================================================================ */

#ifdef DISK_EMMC

/* eMMC data bus width: 1, 4 (default) or 8 */
#ifndef SDHCI_EMMC_BUS_WIDTH
#define SDHCI_EMMC_BUS_WIDTH 4
#endif
#if SDHCI_EMMC_BUS_WIDTH == 8
#define SDHCI_EMMC_BUS_WIDTH_CSD MMC_EXT_CSD_WIDTH_8BIT
#elif SDHCI_EMMC_BUS_WIDTH == 4
#define SDHCI_EMMC_BUS_WIDTH_CSD MMC_EXT_CSD_WIDTH_4BIT
#elif SDHCI_EMMC_BUS_WIDTH == 1
#define SDHCI_EMMC_BUS_WIDTH_CSD MMC_EXT_CSD_WIDTH_1BIT
#else
#error "SDHCI_EMMC_BUS_WIDTH must be 1, 4 or 8"
#endif

/* Send CMD1 (SEND_OP_COND) for eMMC and wait for device ready
 * Returns 0 on success, negative on error */
static int emmc_send_op_cond(uint32_t ocr_arg, uint32_t *ocr_reg)
{
    int status;
    uint32_t timeout = 1000; /* retry count */
    uint32_t query = 1000;   /* retry count for the first CMD1 */
    uint32_t response;

    /* First CMD1 to query supported voltages.  A device still powering up
     * does not answer this, so it is retried like the ready poll below
     * instead of failing the whole init on one timeout: on a cold boot the
     * first attempt loses the race and a warm one does not, which shows up
     * as an eMMC that only boots every second time. */
    do {
        status = sdhci_cmd(MMC_CMD1_SEND_OP_COND, 0, SDHCI_RESP_R3);
        if (status == 0) {
            break;
        }
        udelay(1000);
    } while (--query);
    if (status != 0) {
        wolfBoot_printf("eMMC: CMD1 query failed\n");
        return status;
    }

    /* Get OCR from response */
    response = SDHCI_REG(SDHCI_SRS04);
#ifdef DEBUG_SDHCI
    wolfBoot_printf("eMMC: Initial OCR: 0x%08X\n", response);
#endif

    /* Loop sending CMD1 with operating conditions until device is ready */
    do {
        status = sdhci_cmd(MMC_CMD1_SEND_OP_COND, ocr_arg, SDHCI_RESP_R3);
        if (status != 0) {
            wolfBoot_printf("eMMC: CMD1 failed\n");
            return status;
        }

        response = SDHCI_REG(SDHCI_SRS04);

        /* Check if device is ready (OCR bit 31 set = ready) */
        if (response & MMC_OCR_BUSY_BIT) {
            /* Device is ready */
            if (ocr_reg != NULL) {
                *ocr_reg = response;
            }
#ifdef DEBUG_SDHCI
            wolfBoot_printf("eMMC: Device ready, OCR: 0x%08X\n", response);
#endif
            return 0;
        }

        /* Small delay between retries */
        udelay(10);

    } while (--timeout > 0);

    wolfBoot_printf("eMMC: Timeout waiting for device ready\n");
    return -1;
}

/* Set eMMC bus width using CMD6 SWITCH command
 * width: MMC_EXT_CSD_WIDTH_1BIT, MMC_EXT_CSD_WIDTH_4BIT, or MMC_EXT_CSD_WIDTH_8BIT
 * Returns 0 on success */
static int emmc_set_bus_width(uint32_t width)
{
    int status;
    uint32_t cmd_arg;

    /* Build CMD6 argument: Access=Write Byte, Index=183 (BUS_WIDTH), Value=width */
    cmd_arg = MMC_DW_CSD | (width << 8);

#ifdef DEBUG_SDHCI
    wolfBoot_printf("eMMC: Setting bus width to %d (CMD6 arg: 0x%08X)\n",
        (width == MMC_EXT_CSD_WIDTH_4BIT) ? 4 :
        (width == MMC_EXT_CSD_WIDTH_8BIT) ? 8 : 1, cmd_arg);
#endif

    /* Send CMD6 SWITCH */
    status = sdhci_cmd(MMC_CMD6_SWITCH, cmd_arg, SDHCI_RESP_R1B);
    if (status == DEVICE_BUSY) {
        status = sdhci_wait_busy(1);
    }

    if (status != 0) {
        wolfBoot_printf("eMMC: Set bus width failed\n");
        return status;
    }

    /* Update host controller bus width */
    if (width == MMC_EXT_CSD_WIDTH_4BIT || width == MMC_EXT_CSD_WIDTH_4BIT_DDR) {
        sdhci_reg_or(SDHCI_SRS10, SDHCI_SRS10_DTW);
        sdhci_reg_and(SDHCI_SRS10, ~SDHCI_SRS10_EDTW);
        g_bus_width = 4;
    }
    else if (width == MMC_EXT_CSD_WIDTH_8BIT || width == MMC_EXT_CSD_WIDTH_8BIT_DDR) {
        sdhci_reg_or(SDHCI_SRS10, SDHCI_SRS10_EDTW);
        g_bus_width = 8;
    }
    else {
        uint32_t reg = SDHCI_REG(SDHCI_SRS10);
        reg &= ~(SDHCI_SRS10_DTW | SDHCI_SRS10_EDTW);
        SDHCI_REG_SET(SDHCI_SRS10, reg);
        g_bus_width = 1;
    }

    return 0;
}

#ifdef SDHCI_EMMC_HS
/* Switch to High Speed timing (EXT_CSD HS_TIMING = 1). 0 on success. */
static int emmc_set_high_speed(void)
{
    int status;

    status = sdhci_cmd(MMC_CMD6_SWITCH, MMC_HS_TIMING_CSD, SDHCI_RESP_R1B);
    if (status == 0 || status == DEVICE_BUSY) {
        /* Wait for the switch; SRS04 then holds the CMD13 status */
        status = sdhci_wait_busy(1);
    }
    if (status == 0 && (SDHCI_REG(SDHCI_SRS04) & MMC_R1_SWITCH_ERROR) != 0) {
        status = -1;
    }
    return status;
}
#endif

/* Full eMMC card initialization sequence
 * Returns 0 on success */
static int emmc_card_full_init(void)
{
    int status;
    uint32_t ocr_reg;
    uint32_t clock_khz = SDHCI_CLK_25MHZ;

    /* Set power to 3.3v */
    status = sdhci_set_power(SDHCI_SRS10_BVS_3_3V);
    if (status != 0) {
        wolfBoot_printf("eMMC: Failed to set power\n");
        return status;
    }

    /* Send CMD0 (GO_IDLE) to reset eMMC */
    status = sdhci_cmd(MMC_CMD0_GO_IDLE, 0, SDHCI_RESP_NONE);
    if (status != 0) {
        wolfBoot_printf("eMMC: CMD0 failed\n");
        return status;
    }

    /* Small delay after reset */
    udelay(100);

    /* Send CMD1 with operating conditions (3.3V, sector mode) */
    status = emmc_send_op_cond(MMC_DEVICE_3_3V_VOLT_SET, &ocr_reg);
    if (status != 0) {
        return status;
    }

    /* CMD2 - Get CID (card identification) */
    status = sdhci_cmd(MMC_CMD2_ALL_SEND_CID, 0, SDHCI_RESP_R2);
    if (status != 0) {
        wolfBoot_printf("eMMC: CMD2 failed\n");
        return status;
    }

    /* CMD3 - Set relative address (host assigns RCA for eMMC) */
    g_rca = MMC_EMMC_RCA_DEFAULT;
    status = sdhci_cmd(MMC_CMD3_SET_REL_ADDR, g_rca << SD_RCA_SHIFT,
        SDHCI_RESP_R1);
    if (status != 0) {
        wolfBoot_printf("eMMC: CMD3 failed\n");
        return status;
    }

#ifdef DEBUG_SDHCI
    wolfBoot_printf("eMMC: RCA set to %d\n", g_rca);
#endif

    /* CMD9 - Get CSD (card-specific data) */
    status = sdhci_cmd(MMC_CMD9_SEND_CSD, g_rca << SD_RCA_SHIFT,
        SDHCI_RESP_R2);
    if (status != 0) {
        wolfBoot_printf("eMMC: CMD9 failed\n");
        return status;
    }

    /* Parse CSD to get sector size/count */
    {
        uint32_t csd_struct, c_size;
        uint32_t bl_len = sdhci_get_response_bits(22, 4);
        g_sector_size = (1U << bl_len);

        csd_struct = sdhci_get_response_bits(126, 2);
        /* eMMC typically uses CSD version 3 (EXT_CSD) with fixed 512-byte sectors */
        if (csd_struct >= 2) {
            /* For eMMC, actual capacity is in EXT_CSD, use default for now */
            g_sector_size = 512;
            g_sector_count = 0; /* Will be read from EXT_CSD if needed */
        }
        else {
            /* Legacy CSD parsing */
            c_size = sdhci_get_response_bits(48, 22);
            g_sector_count = (c_size + 1) << 10;
        }

#ifdef DEBUG_SDHCI
        wolfBoot_printf("eMMC: CSD version %d, sector size %d\n",
            csd_struct, g_sector_size);
#endif
    }

    /* CMD7 - Select card */
    status = sdhci_cmd(MMC_CMD7_SELECT_CARD, g_rca << SD_RCA_SHIFT,
        SDHCI_RESP_R1B);
    if (status == DEVICE_BUSY) {
        status = sdhci_wait_busy(1);
    }
    if (status != 0) {
        wolfBoot_printf("eMMC: CMD7 failed\n");
        return status;
    }

    /* Set bus width */
    status = emmc_set_bus_width(SDHCI_EMMC_BUS_WIDTH_CSD);
    if (status != 0) {
        wolfBoot_printf("eMMC: Set bus width failed, continuing with 1-bit\n");
        /* Non-fatal, continue with 1-bit */
    }

#ifdef SDHCI_EMMC_HS
    /* High Speed: 50MHz, else 25MHz */
    if (emmc_set_high_speed() == 0) {
        clock_khz = SDHCI_CLK_50MHZ;
    }
    else {
        wolfBoot_printf("eMMC: High Speed switch failed, staying at 25MHz\n");
    }
#endif

    /* Set clock: 25MHz legacy, 50MHz High Speed */
    if (sdhci_set_clock(clock_khz) == 0) {
        wolfBoot_printf("eMMC: failed to set %dkHz clock\n", clock_khz);
        return -1;
    }

    /* Enable high speed if desired (optional for legacy mode) */
    sdhci_reg_or(SDHCI_SRS10, SDHCI_SRS10_HSE);

    return 0;
}

#endif /* DISK_EMMC */

/* ============================================================================
 * Data Transfer
 * ============================================================================ */

/* Transfer direction for sdhci_transfer() */
#define SDHCI_DIR_READ  1
#define SDHCI_DIR_WRITE 0

/* Bounded spin for the multi-block write settle-wait (see sdhci_transfer): on
 * some controllers (e.g. the CM4 EMMC2) TC does not arrive until CMD12, so the
 * pre-CMD12 wait is capped instead of spinning forever. This is OPT-IN per
 * platform: define SDHCI_WRITE_SETTLE_SPINS in the target's config to enable
 * the bound. Targets that do NOT define it keep the original spin-until-TC
 * behavior, so the already-validated SDHCI targets (zynq/versal/mpfs250/
 * zynq7000) are unaffected. When the bound fires, the write is not reported as
 * complete until the card side is re-confirmed via CMD13 (see below). */

/* Unified internal transfer function for read and write operations
 * dir: SDHCI_DIR_READ or SDHCI_DIR_WRITE
 * cmd_index: command to send (e.g., MMC_CMD17_READ_SINGLE, MMC_CMD25_WRITE_MULTIPLE)
 * block_addr: block address for the transfer
 * buf: data buffer (source for write, destination for read)
 * sz: transfer size in bytes
 * Returns 0 on success, negative on error */
static int sdhci_transfer(int dir, uint32_t cmd_index, uint32_t block_addr,
    uint32_t* buf, uint32_t sz)
{
    int status;
    uint32_t block_count, reg, cmd_reg, bcr_reg;
    int is_multi_block;
    int write_settle_timeout = 0;

    /* Determine if multi-block operation */
    is_multi_block = (dir == SDHCI_DIR_READ) ?
        (cmd_index == MMC_CMD18_READ_MULTIPLE) :
        (cmd_index == MMC_CMD25_WRITE_MULTIPLE);

    /* Get block count (round up) */
    block_count = (sz + (SDHCI_BLOCK_SIZE - 1)) / SDHCI_BLOCK_SIZE;

    if (g_sd_byte_addr && (cmd_index == MMC_CMD17_READ_SINGLE ||
            cmd_index == MMC_CMD18_READ_MULTIPLE ||
            cmd_index == MMC_CMD24_WRITE_SINGLE ||
            cmd_index == MMC_CMD25_WRITE_MULTIPLE)) {
        if (block_addr > (0xFFFFFFFFU / SDHCI_BLOCK_SIZE)) {
            return -1; /* beyond any SDSC card (2 GB) */
        }
        block_addr *= SDHCI_BLOCK_SIZE;
    }

#ifdef DEBUG_SDHCI
    wolfBoot_printf("sdhci_%s: cmd:%d, addr:0x%08X, buf:%p, sz:%d (%d blocks)\n",
        (dir == SDHCI_DIR_READ) ? "read" : "write",
        cmd_index, block_addr, buf, sz, block_count);
#endif

    /* Wait for idle */
    status = sdhci_wait_busy(0);
    if (status != 0) {
    #ifdef DEBUG_SDHCI
        wolfBoot_printf("sdhci_transfer: wait busy error\n");
    #endif
        return status;
    }

    /* Reset data and command lines, which also waits for the inhibit bits
     * to clear. A stuck line is reported, not spun on. */
    if (sdhci_reset_lines() != 0) {
        wolfBoot_printf("sdhci_transfer: lines stuck busy after reset\n");
        return -1;
    }

    /* Setup default transfer block count and block size */
    bcr_reg = (block_count << SDHCI_SRS01_BCCT_SHIFT) | sz;

    /* Build command register:
     * - CIDX: Command index
     * - DPS: Data present
     * - DTDS: Data transfer direction (1=read, 0=write)
     * - BCE, RECE, RID: Block count enable, response error check, response interrupt disable
     * - RESP_48, CRCCE, CICE: 48-bit response, CRC check, index check */
    cmd_reg = ((cmd_index << SDHCI_SRS03_CIDX_SHIFT) |
        SDHCI_SRS03_DPS |
        SDHCI_SRS03_BCE | SDHCI_SRS03_RECE | SDHCI_SRS03_RID |
        SDHCI_SRS03_RESP_48 | SDHCI_SRS03_CRCCE | SDHCI_SRS03_CICE);

    /* Set direction bit for read */
    if (dir == SDHCI_DIR_READ) {
        cmd_reg |= SDHCI_SRS03_DTDS;
    }

    /* Handle special case for SD_ACMD51_SEND_SCR (read only) */
    if (cmd_index == SD_ACMD51_SEND_SCR) {
        status = sdhci_cmd(SD_CMD16, sz, SDHCI_RESP_R1);
        if (status == 0) {
            status = sdhci_cmd(SD_CMD55_APP_CMD, (g_rca << SD_RCA_SHIFT),
                SDHCI_RESP_R1);
        }
        status = 0; /* ignore error */
    }
    else if (is_multi_block) {
        cmd_reg |= SDHCI_SRS03_MSBS; /* enable multi-block select */

    #ifndef SDHCI_SDMA_DISABLED
        if (sz >= SDHCI_DMA_THRESHOLD) { /* use DMA for large transfers */
            cmd_reg |= SDHCI_SRS03_DMAE; /* enable DMA */

            bcr_reg = (block_count << SDHCI_SRS01_BCCT_SHIFT) |
                SDHCI_DMA_BUFF_BOUNDARY | SDHCI_BLOCK_SIZE;

            /* SDMA mode with Host Version 4 enable.
             * HV4E is required for SDMA to use the 64-bit address registers
             * (SRS22/SRS23) instead of the legacy 32-bit register (SRS00).
             * A64 is cleared in SRS15 to use 32-bit DMA addressing.
             * Note: Platform may redirect SRS22/SRS23 to SRS00 for legacy
             * SDMA on controllers that don't support HV4E. */
            /* DMA Select is a field, not a flag: SDHCI_SRS10_DMA_SDMA is 0,
             * so an OR cannot clear a non-SDMA selection left by whatever
             * ran before us. Clear the field first. */
            sdhci_reg_and(SDHCI_SRS10, ~SDHCI_SRS10_DMA_MASK);
            sdhci_reg_or(SDHCI_SRS10, SDHCI_SRS10_DMA_SDMA);
            sdhci_reg_or(SDHCI_SRS15, SDHCI_SRS15_HV4E);
            sdhci_reg_and(SDHCI_SRS15, ~SDHCI_SRS15_A64);

            /* Platform DMA cache maintenance before transfer */
            sdhci_platform_dma_prepare(buf, sz, dir == SDHCI_DIR_WRITE);

            /* Set SDMA address */
            SDHCI_REG_SET(SDHCI_SRS22, (uint32_t)(uintptr_t)buf);
            SDHCI_REG_SET(SDHCI_SRS23, (uint32_t)(((uint64_t)(uintptr_t)buf) >> 32));

            /* Enable SDMA interrupts */
            sdhci_enable_sdma_interrupts();
        }
        else
    #endif /* !SDHCI_SDMA_DISABLED */
        {
            bcr_reg = (block_count << SDHCI_SRS01_BCCT_SHIFT) |
                SDHCI_BLOCK_SIZE;
        }
    }

    /* Execute command */
    SDHCI_REG_SET(SDHCI_SRS01, bcr_reg);
    SDHCI_REG_SET(SDHCI_SRS02, block_addr);
    SDHCI_REG_SET(SDHCI_SRS03, cmd_reg);

    /* Handle data transfer */
    if (cmd_reg & SDHCI_SRS03_DMAE) {
        /* DMA mode with interrupt support */
        while (1) {
            status = sdhci_wait_irq(
                SDHCI_IRQ_FLAG_TC | SDHCI_IRQ_FLAG_DMAINT, 0x00FFFFFF);
            if (status != 0) {
                wolfBoot_printf("sdhci_transfer: SDMA timeout/error\n");
                status = -1;
                break;
            }
            if (g_mmc_irq_status & SDHCI_IRQ_FLAG_TC) {
                g_mmc_irq_status &= ~SDHCI_IRQ_FLAG_TC;
                break;
            }
            /* An SDMA buffer-boundary pause. The handler has re-armed the
             * address, so loop and wait again. Each segment gets its own
             * budget rather than one budget bounding the whole data phase,
             * which is why the wait above services the watchdog. */
            g_mmc_irq_status &= ~SDHCI_IRQ_FLAG_DMAINT;
        }
        sdhci_disable_sdma_interrupts();

    #ifndef SDHCI_SDMA_DISABLED
        /* Platform DMA cache maintenance after transfer */
        sdhci_platform_dma_complete(buf, sz, dir == SDHCI_DIR_WRITE);
    #endif /* !SDHCI_SDMA_DISABLED */
    }
    else {
        /* PIO (Programmed I/O) mode -- reads/writes data word-by-word via
         * the SRS08 data port register.
         *
         * CAUTION: On Arasan SDHCI v3.0 (ZynqMP, Versal), multi-block PIO
         * reads (CMD18) have a known race condition under compiler
         * optimization (-Os/-O2). After reading one block, the BRR (Buffer
         * Read Ready) flag in SRS12 may still be set from the previous
         * block when the outer loop re-checks it. The optimized code
         * re-polls so quickly that BRR has not yet auto-cleared, causing
         * the next 512-byte read from SRS08 to return stale/partial data.
         * This corrupts the loaded firmware image.
         *
         * Workaround: Set SDHCI_DMA_THRESHOLD low (default 4KB) so that
         * multi-block reads use SDMA instead of this PIO path. The eMMC
         * path manually clears BRR between blocks (W1C write below),
         * which also avoids the race. */
        uint32_t buf_ready_flag = (dir == SDHCI_DIR_READ) ?
            SDHCI_SRS12_BRR : SDHCI_SRS12_BWR;

        while (sz > 0) {
            /* Once per block, not inside the spin below: the controller holds
             * a block until it is read, but a mid-block stall is a FIFO risk */
            sdhci_platform_wdt_pet();
            /* Wait for buffer ready (or error) */
            while (((reg = SDHCI_REG(SDHCI_SRS12)) &
                (buf_ready_flag | SDHCI_SRS12_EINT)) == 0);

            if (reg & buf_ready_flag) {
                uint32_t i, xfer_sz = (sz > SDHCI_BLOCK_SIZE) ?
                    SDHCI_BLOCK_SIZE : sz;
                /* BWR is W1C: ack before refill or lose the next assertion. */
                if (dir == SDHCI_DIR_WRITE) {
                    SDHCI_REG_SET(SDHCI_SRS12, SDHCI_SRS12_BWR);
                }
                for (i = 0; i < xfer_sz; i += 4) {
                    if (dir == SDHCI_DIR_READ) {
                #ifdef SDHCI_PIO_WRITE_NONCACHED_ALIAS
                        /* Bypass L2 cache when landing PIO data into the
                         * cached DDR window.  On the MPFS250 Video Kit,
                         * sustained PIO writes to cached DDR thrash L2
                         * cache enough to corrupt L2 Scratch (where the
                         * M-mode stack lives) and trigger a cause=2
                         * epc=0 trap during the post-block CMD13 wait.
                         * Writing via the non-cached alias bypasses L2
                         * entirely; upper layers still read the buffer
                         * at its cached address (L2 misses, fetches
                         * from DDR).
                         *
                         * Guard: only apply the alias when the buffer
                         * is actually in the cached DDR window (high
                         * bit set, top 4 bits = 0x8).  Stack-local
                         * tmp_block buffers in L2 Scratch (0x0A...)
                         * must NOT be aliased -- the OR would translate
                         * them into peripheral register space. */
                        uintptr_t nc = (uintptr_t)buf;
                        if ((nc & 0xF0000000UL) == 0x80000000UL) {
                            nc |= (uintptr_t)SDHCI_PIO_WRITE_NONCACHED_ALIAS;
                        }
                        *(volatile uint32_t *)nc = SDHCI_REG(SDHCI_SRS08);
                #else
                        *buf = SDHCI_REG(SDHCI_SRS08);
                #endif
                    } else {
                        SDHCI_REG_SET(SDHCI_SRS08, *buf);
                    }
                    buf++;
                }
                sz -= xfer_sz;

            #if defined(DISK_EMMC) || defined(SDHCI_PIO_BRR_CLEAR)
                /* Between-block workaround for the Arasan EMMC2 block. This is
                 * a controller quirk, NOT a generic SD behavior, so it is scoped
                 * rather than keyed off DISK_SDCARD: that macro is also set by
                 * the polarfire/zynqmp/versal/zynq7000/tegra234/imx8qm SD
                 * targets,
                 * whose multi-block PIO reads are already validated without it.
                 * Platforms needing the quirk opt in with SDHCI_PIO_BRR_CLEAR
                 * (the CM4 microSD path, which drives the same EMMC2 block).
                 * For multi-block READ: clear BRR by writing 1 to it (W1C),
                 * then the outer loop waits for BRR to be set again when the
                 * next block's data is available. */
                if (sz > 0 && dir == SDHCI_DIR_READ) {
                    SDHCI_REG_SET(SDHCI_SRS12, SDHCI_SRS12_BRR);
                }
            #endif
            }
            if (reg & SDHCI_SRS12_EINT) {
                break; /* error */
            }
        }

        /* Clear any residual Buffer-Read-Ready so the NEXT single-block
         * sdhci_read() does not see a stale BRR from this block and read the
         * data port before the new block's data is ready -- that returns
         * stale/partial data and intermittently corrupts the loaded image.
         * The DISK_EMMC path clears BRR between blocks of a multi-block
         * transfer; the SD single-block path (one CMD17 per block) needs the
         * same clear after each block.  Deliberately unguarded: BRR is W1C
         * in the SDHCI spec, so the clear is correct on every platform. */
        if (dir == SDHCI_DIR_READ) {
            SDHCI_REG_SET(SDHCI_SRS12, SDHCI_SRS12_BRR);
        }

        /* Write completion: settle the data phase so the SRS12 error sample
         * below is valid and a latched error (EINT) is caught. A single-block
         * write (CMD24) sets TC after the data phase - wait for it. An open-ended
         * multi-block write (CMD25, no Auto-CMD12) may not set TC until the CMD12
         * stop issued below (observed on the CM4 EMMC2: SRS12 stuck at 0x51, TC
         * never set), so its wait is BOUNDED: it still captures an EINT without
         * deadlocking, and the CMD12 + wait-busy sequence below completes the
         * transfer.
         * SCOPE: SDHCI_WRITE_SETTLE_SPINS bounds the MULTI-BLOCK wait only. The
         * single-block wait is intentionally left unbounded, because a CMD24
         * that never raises TC means the controller is wedged with no stop
         * command to recover it - there is no CMD12 follow-up to complete the
         * transfer, so capping the spin would report a write as done with no
         * evidence it landed. The macro name says "settle spins", not "all
         * writes are bounded"; a wedged single-block write still hangs. */
        if (dir == SDHCI_DIR_WRITE) {
#ifdef SDHCI_WRITE_SETTLE_SPINS
            uint32_t spins = SDHCI_WRITE_SETTLE_SPINS;
#endif
            while (((reg = SDHCI_REG(SDHCI_SRS12)) &
                    (SDHCI_SRS12_TC | SDHCI_SRS12_EINT)) == 0) {
#ifdef SDHCI_WRITE_SETTLE_SPINS
                /* Bounded (opt-in): record the timeout rather than discarding
                 * it silently, so the post-transfer path re-confirms the card
                 * before declaring success. */
                if (is_multi_block && spins-- == 0) {
                    write_settle_timeout = 1;
                    break;
                }
#endif
            }
        }
    }

    /* Check for errors. An earlier failure (e.g. the SDMA wait timing
     * out) must survive this block: a wolfBoot-side timeout need not set
     * an SRS12 error bit, so without preserving `status` the CMD12 and
     * wait-busy results below would report success for a transfer that
     * never completed. */
    reg = SDHCI_REG(SDHCI_SRS12);
    if ((reg & SDHCI_SRS12_ERR_STAT) == 0) {
        /* If multi-block, send CMD12 to stop transfer. This is issued even
         * when `status` is already an error, to leave the bus in a sane
         * state, but its result must not clear that error. */
        if (is_multi_block) {
        #ifdef DISK_EMMC
            uint32_t stop_arg = 0;
        #else
            uint32_t stop_arg = (g_rca << SD_RCA_SHIFT);
        #endif
            int stop_status;

            SDHCI_REG_SET(SDHCI_SRS12, SDHCI_SRS12_TC); /* Clear transfer complete */

            /* Send stop multi-block transfer */
            stop_status = sdhci_send_cmd_internal(SDHCI_SRS03_CMD_ABORT,
                MMC_CMD12_STOP_TRANS, stop_arg, SDHCI_RESP_R1B);
            /* Card may be busy programming data after CMD12 */
            if (stop_status == DEVICE_BUSY) {
                stop_status = sdhci_wait_busy(1);
            }
            if (stop_status != 0) {
                wolfBoot_printf("sdhci_transfer: CMD12 error\n");
                if (status == 0) {
                    status = stop_status;
                }
            }
        }
        if (status == 0) {
            status = sdhci_wait_busy(0);
        }
    }
    else {
        wolfBoot_printf("sdhci_transfer: error SRS12: 0x%08X\n", reg);
        status = -1;
    }

    /* Report a bounded-out multi-block write. The settle wait above capped
     * instead of observing TC, so success here rests on positive evidence that
     * the card finished the program cycle. That evidence is the CMD13 ->
     * READY_FOR_DATA poll ALREADY performed on the non-error path above
     * (sdhci_wait_busy(0) after CMD12); this block deliberately does not repeat
     * it - an earlier revision issued a second, redundant CMD13 here. It only
     * surfaces the bounded-out transfer and makes sure a card that never came
     * ready propagates as a failure: a silently timed-out write must NOT be
     * treated as landed, because the RAUC try-counter writeback relies on a
     * failed write propagating (rpi_common.c). Safe for the CM4 EMMC2 where TC
     * legitimately never precedes CMD12: after CMD12 the card reports ready. */
    if (write_settle_timeout) {
        wolfBoot_printf("sdhci_transfer: multi-block write settle timeout "
            "(SRS12=0x%08X); completion confirmed via the post-CMD12 CMD13\n",
            reg);
        if (status != 0) {
            wolfBoot_printf("sdhci_transfer: write completion NOT confirmed\n");
        }
    }

#ifdef DEBUG_SDHCI
    wolfBoot_printf("sdhci_%s: status: %d\n",
        (dir == SDHCI_DIR_READ) ? "read" : "write", status);
#endif

    /* Clear status interrupts (except current limit, card interrupt/removal/insert).
     * Teardown: the transfer result is already decided, so a stuck line here
     * cannot change it and the next command reports it. */
    (void)sdhci_reset_lines();
    SDHCI_REG_SET(SDHCI_SRS12, ~(SDHCI_SRS12_ECL | SDHCI_SRS12_CINT |
                      SDHCI_SRS12_CR | SDHCI_SRS12_CIN));

    return status;
}

/* Public API: Read from MMC/SD card */
int sdhci_read(uint32_t cmd_index, uint32_t block_addr, uint32_t* dst, uint32_t sz)
{
    return sdhci_transfer(SDHCI_DIR_READ, cmd_index, block_addr, dst, sz);
}

/* Public API: Write to MMC/SD card */
int sdhci_write(uint32_t cmd_index, uint32_t block_addr, const uint32_t* src, uint32_t sz)
{
    return sdhci_transfer(SDHCI_DIR_WRITE, cmd_index, block_addr, (uint32_t*)src, sz);
}

/* ============================================================================
 * Controller Initialization
 * ============================================================================ */

int sdhci_init(void)
{
    int status = 0;
    uint32_t reg, cap;

    /* Call platform-specific initialization (clocks, resets, pin mux) */
    sdhci_platform_init();

#ifdef DEBUG_SDHCI
    /* Dump capability + presence registers so the bring-up log shows the
     * controller's reported base clock and whether a card was detected. */
    wolfBoot_printf("SDHCI: SRS09=0x%08X SRS16=0x%08X SRS17=0x%08X\n",
        SDHCI_REG(SDHCI_SRS09), SDHCI_REG(SDHCI_SRS16),
        SDHCI_REG(SDHCI_SRS17));
#endif

    /* Allow controller to settle after platform init (slot type change,
     * soft reset, clock configuration). Without this, the controller may
     * not be ready to accept register writes on some platforms. */
    udelay(1000); /* 1ms */

    /* Restore host controller state after the earlier boot stage. */
    sdhci_reg_or(SDHCI_HRS00, SDHCI_HRS00_SWR);
    /* Bit will clear when reset is done */
    while ((SDHCI_REG(SDHCI_HRS00) & SDHCI_HRS00_SWR) != 0);

    /* Set debounce period to ~15ms (platform-specific value may be different) */
    SDHCI_REG_SET(SDHCI_HRS01, (0x300000UL << SDHCI_HRS01_DP_SHIFT) &
                      SDHCI_HRS01_DP_MASK);

    /* Select card mode */
    reg = SDHCI_REG(SDHCI_HRS06);
    reg &= ~SDHCI_HRS06_EMM_MASK;
#ifdef DISK_EMMC
    reg |= SDHCI_HRS06_MODE_LEGACY;  /* eMMC Legacy mode */
#ifdef DEBUG_SDHCI
    wolfBoot_printf("SDHCI: eMMC mode\n");
#endif
#else
    reg |= SDHCI_HRS06_MODE_SD;      /* SD card mode */
#ifdef DEBUG_SDHCI
    wolfBoot_printf("SDHCI: SDCard mode\n");
#endif
#endif
    SDHCI_REG_SET(SDHCI_HRS06, reg);

    /* Let platform set bus mode (SD vs eMMC) */
#ifdef DISK_EMMC
    sdhci_platform_set_bus_mode(1);
#else
    sdhci_platform_set_bus_mode(0);
#endif

    /* Clear error/interrupt status */
    SDHCI_REG_SET(SDHCI_SRS12, (SDHCI_SRS12_NORM_STAT | SDHCI_SRS12_ERR_STAT));

    /* Check and enable 64-bit DMA support */
    reg = SDHCI_REG(SDHCI_SRS15);
    cap = SDHCI_REG(SDHCI_SRS16);
    if (cap & SDHCI_SRS16_A64S) {
        reg |= SDHCI_SRS15_A64;
        reg |= SDHCI_SRS15_HV4E;
        SDHCI_REG_SET(SDHCI_SRS15, reg);
    }
    /* Set all status enables - 0xbff40ff */
    SDHCI_REG_SET(SDHCI_SRS13, (
        SDHCI_SRS13_ETUNE_SE | SDHCI_SRS13_EADMA_SE | SDHCI_SRS13_EAC_SE |
        SDHCI_SRS13_ECL_SE | SDHCI_SRS13_EDEB_SE |
        SDHCI_SRS13_EDCRC_SE | SDHCI_SRS13_EDT_SE |
        SDHCI_SRS13_ECI_SE | SDHCI_SRS13_ECEB_SE | SDHCI_SRS13_ECCRC_SE |
        SDHCI_SRS13_ECT_SE | SDHCI_SRS13_RTUNE_SE |
        SDHCI_SRS13_INT_ONC | SDHCI_SRS13_INT_ONB | SDHCI_SRS13_INT_ONA |
        SDHCI_SRS13_CR_SE | SDHCI_SRS13_CIN_SE |
        SDHCI_SRS13_BRR_SE | SDHCI_SRS13_BWR_SE | SDHCI_SRS13_DMAINT_SE |
        SDHCI_SRS13_BGE_SE | SDHCI_SRS13_TC_SE | SDHCI_SRS13_CC_SE |
        SDHCI_SRS13_ERSP_SE | SDHCI_SRS13_CQINT_SE
    ));
    /* Clear all signal enables (will be enabled per-transfer for SDMA) */
    SDHCI_REG_SET(SDHCI_SRS14, 0);

    /* Initialize platform interrupts (PLIC/NVIC/GIC/etc.) */
    sdhci_platform_irq_init();

    /* Set initial timeout to 500ms */
    status = sdhci_set_timeout(SDHCI_INIT_TIMEOUT_US);
    if (status != 0) {
        return status;
    }
    /* Turn off host controller power */
    (void)sdhci_set_power(0);

    /* check if card inserted and stable */
    reg = SDHCI_REG(SDHCI_SRS09);
#ifndef SDHCI_FORCE_CARD_DETECT
    if ((reg & SDHCI_SRS09_CSS) == 0) {
        /* card not inserted or not stable */
        return -1;
    }
#ifdef DISK_SDCARD
    /* For SD card: check if card is inserted
     * (eMMC is soldered on board, skip this check) */
    if ((reg & SDHCI_SRS09_CI) == 0) {
        /* card not inserted */
        return -1;
    }
#endif
#endif /* !SDHCI_FORCE_CARD_DETECT */

    /* Start in 1-bit bus mode */
    reg = SDHCI_REG(SDHCI_SRS10);
    reg &= ~(SDHCI_SRS10_EDTW | SDHCI_SRS10_DTW);
    SDHCI_REG_SET(SDHCI_SRS10, reg);

    /* Setup 400khz starting clock */
    if (sdhci_set_clock(SDHCI_CLK_400KHZ) == 0) {
        wolfBoot_printf("Failed to set 400kHz starting clock\n");
        return -1;
    }

    /* Allow clock to stabilize before issuing first command */
    udelay(1000); /* 1ms */

#ifdef DISK_EMMC
    /* Run full eMMC card initialization */
    status = emmc_card_full_init();
    if (status != 0) {
        wolfBoot_printf("eMMC: Card init failed (%d)\n", status);
        return status;
    }

#else /* DISK_SDCARD */
    /* Run full SD card initialization */
    status = sdcard_card_full_init();
    if (status != 0) {
        wolfBoot_printf("SD Card: Card init failed (%d)\n", status);
        return status;
    }

#endif /* DISK_EMMC */

    /* Common finalization for both eMMC and SD */
    if (status == 0) {
        /* Set data timeout to 3000ms */
        status = sdhci_set_timeout(SDHCI_DATA_TIMEOUT_US);
    }

#ifdef DEBUG_SDHCI
    if (status == 0) {
        wolfBoot_printf("SDHCI: DMA (threshold: %dKB, buf boundary: %dKB)\n",
            SDHCI_DMA_THRESHOLD / 1024,
            (4 << ((SDHCI_DMA_BUFF_BOUNDARY >> 12) & 0x7))
        );
    }

    wolfBoot_printf("SDHCI: %s init, status %d\n",
    #ifdef DISK_EMMC
        "eMMC"
    #else
        "SD"
    #endif
        , status
    );
#endif

    return status;
}

/* ============================================================================
 * disk.h Interface
 * ============================================================================ */

/* returns number of bytes read on success or negative on error */
/* start may not be block aligned and count may not be block multiple */
int disk_read(int drv, uint64_t start, uint32_t count, uint8_t *buf)
{
    int status = 0;
    uint32_t read_sz, block_addr;
    uint32_t tmp_block[SDHCI_BLOCK_SIZE/sizeof(uint32_t)];
    uint32_t start_offset = (start % SDHCI_BLOCK_SIZE);
#ifdef DISK_SDCARD
    int uhs_switched = 0;
#endif /* DISK_SDCARD */
    (void)drv; /* only one drive supported */

#ifdef DEBUG_SDHCI
    wolfBoot_printf("disk_read: drv:%d, start:%llu, count:%d, dst:%p\n",
        drv, start, count, buf);
#endif

    while (count > 0) {
        uint64_t block_addr64 = (start / SDHCI_BLOCK_SIZE);
        /* SD/SDHC command argument is 32-bit: reject addresses that would
         * otherwise be silently truncated and wrap to an in-range sector. */
        if (block_addr64 > 0xFFFFFFFFUL) {
            return -1;
        }
        block_addr = (uint32_t)block_addr64;
        read_sz = count;
        if (read_sz > SDHCI_BLOCK_SIZE) {
            read_sz = SDHCI_BLOCK_SIZE;
        }
        if (read_sz < SDHCI_BLOCK_SIZE || /* last partial */
            start_offset != 0 ||            /* start not block aligned */
            ((uintptr_t)buf % SDHCI_DMA_ALIGN) != 0) /* buf not aligned */
        {
            if (read_sz > (SDHCI_BLOCK_SIZE - start_offset)) {
                read_sz = SDHCI_BLOCK_SIZE - start_offset;
            }
            /* block read to temporary buffer */
            status = sdhci_read(MMC_CMD17_READ_SINGLE, block_addr,
                tmp_block, SDHCI_BLOCK_SIZE);
            if (status == 0) {
                uint8_t* tmp_buf = (uint8_t*)tmp_block;
            #ifdef SDHCI_BLOCK_VIA_PDMA
                /* The final destination may not be directly CPU-writable (e.g.
                 * the MPFS250 PDMA-to-DDR path); route the partial / unaligned
                 * chunk through the platform copy hook, which verifies and
                 * returns < 0 if it cannot land the data.  A plain memcpy here
                 * left the last sub-512-byte block stale in DDR, failing image
                 * integrity on the tail while every full block was correct. */
                if (sdhci_platform_block_copy(buf, tmp_buf + start_offset,
                        read_sz) != 0) {
                    wolfBoot_printf("SDHCI: partial-block copy failed\n");
                    return -1;
                }
            #else
                memcpy(buf, tmp_buf + start_offset, read_sz);
            #endif
                start_offset = 0;
            }
        }
        else {
            /* direct full block(s) read */
            uint32_t blocks = (count / SDHCI_BLOCK_SIZE);
            read_sz = (blocks * SDHCI_BLOCK_SIZE);
        #if defined(SDHCI_FORCE_SINGLE_BLOCK_READ)
            /* On Arasan/Cadence-family controllers (ZynqMP, Versal, MPFS)
             * multi-block PIO reads (CMD18) suffer a documented BRR race
             * (see CAUTION above) and SDMA does not restart cleanly across
             * boundary crossings.  Force a sequence of CMD17 single-block
             * reads instead - slower but reliable.  ~1024 reads of 512 B
             * for one 512 KB chunk takes a few hundred ms. */
            uint32_t i;
            status = 0;
        #ifdef SDHCI_BLOCK_VIA_PDMA
            /* 2-stage path for boards where direct CPU writes to the
             * destination don't land (MPFS250 Video Kit): SDHCI PIO into a
             * small staging buffer, then the platform copy hook lands each
             * block at the final destination (e.g. via a DMA engine) with a
             * read-back verify, returning < 0 if it cannot. */
            {
                static uint32_t sdhci_pdma_staging
                    [SDHCI_BLOCK_SIZE / sizeof(uint32_t)];
                for (i = 0; i < blocks && status == 0; i++) {
                    uint8_t *block_dst = buf + i * SDHCI_BLOCK_SIZE;
                    sdhci_platform_wdt_pet();
                    status = sdhci_read(MMC_CMD17_READ_SINGLE,
                        block_addr + i, sdhci_pdma_staging,
                        SDHCI_BLOCK_SIZE);
                    if (status != 0) {
                        continue;
                    }
                    if (sdhci_platform_block_copy(block_dst,
                            sdhci_pdma_staging, SDHCI_BLOCK_SIZE) != 0) {
                        wolfBoot_printf("SDHCI: block copy failed\n");
                        status = -1;
                    }
                }
            }
        #else
            for (i = 0; i < blocks && status == 0; i++) {
                uint8_t *block_dst = buf + i * SDHCI_BLOCK_SIZE;
                sdhci_platform_wdt_pet();
                status = sdhci_read(MMC_CMD17_READ_SINGLE,
                    block_addr + i,
                    (uint32_t*)block_dst,
                    SDHCI_BLOCK_SIZE);
            }
        #endif
            read_sz = blocks * SDHCI_BLOCK_SIZE;
        #else
            status = sdhci_read(blocks > 1 ?
                                MMC_CMD18_READ_MULTIPLE :
                                MMC_CMD17_READ_SINGLE,
                block_addr, (uint32_t*)buf, read_sz);
        #endif
        }
#ifdef DISK_SDCARD
        if (status != 0 && !uhs_switched && sdhci_uhs_recover() == 0) {
            uhs_switched = 1;
            continue; /* retry this chunk with matched signaling */
        }
        if (status != 0 && uhs_switched) {
            /* The 1.8V retry failed: this is not a warm-reset UHS
             * condition, restore 3.3V signaling before giving up. */
            sdhci_uhs_recover_rollback();
        }
#endif /* DISK_SDCARD */
        if (status != 0) {
            break;
        }

        start += read_sz;
        buf += read_sz;
        count -= read_sz;
#ifdef DISK_SDCARD
        uhs_switched = 0; /* chunk read cleanly */
#endif /* DISK_SDCARD */
    }
    return status;
}

int disk_write(int drv, uint64_t start, uint32_t count, const uint8_t *buf)
{
    int status = 0;
    uint32_t write_sz, block_addr;
    uint32_t tmp_block[SDHCI_BLOCK_SIZE/sizeof(uint32_t)];
    uint32_t start_offset = (start % SDHCI_BLOCK_SIZE);
    (void)drv; /* only one drive supported */

#ifdef DEBUG_SDHCI
    wolfBoot_printf("disk_write: drv:%d, start:%llu, count:%d, src:%p\n",
        drv, start, count, buf);
#endif

    while (count > 0) {
        uint64_t block_addr64 = (start / SDHCI_BLOCK_SIZE);
        /* SD/SDHC command argument is 32-bit: reject addresses that would
         * otherwise be silently truncated and wrap to an in-range sector. */
        if (block_addr64 > 0xFFFFFFFFUL) {
            return -1;
        }
        block_addr = (uint32_t)block_addr64;
        write_sz = count;
        if (write_sz > SDHCI_BLOCK_SIZE) {
            write_sz = SDHCI_BLOCK_SIZE;
        }
        if (write_sz < SDHCI_BLOCK_SIZE || /* partial block */
            start_offset != 0 ||             /* start not block aligned */
            ((uintptr_t)buf % 4) != 0)       /* buf not 4-byte aligned */
        {
            if (write_sz > (SDHCI_BLOCK_SIZE - start_offset)) {
                write_sz = SDHCI_BLOCK_SIZE - start_offset;
            }
            /* read-modify-write for partial block */
            status = sdhci_read(MMC_CMD17_READ_SINGLE, block_addr,
                tmp_block, SDHCI_BLOCK_SIZE);
            if (status == 0) {
                uint8_t* tmp_buf = (uint8_t*)tmp_block;
                memcpy(tmp_buf + start_offset, buf, write_sz);
                status = sdhci_write(MMC_CMD24_WRITE_SINGLE, block_addr,
                    tmp_block, SDHCI_BLOCK_SIZE);
                start_offset = 0;
            }
        }
        else {
            /* direct full block(s) write */
            uint32_t blocks = (count / SDHCI_BLOCK_SIZE);
            write_sz = (blocks * SDHCI_BLOCK_SIZE);
            status = sdhci_write(blocks > 1 ?
                                MMC_CMD25_WRITE_MULTIPLE :
                                MMC_CMD24_WRITE_SINGLE,
                block_addr, (const uint32_t*)buf, write_sz);
        }
        if (status != 0) {
            break;
        }

        start += write_sz;
        buf += write_sz;
        count -= write_sz;
    }
    return status;
}

#ifdef DISK_TEST

/* disk_test: Test read/write functionality
 * Tests sizes: 128, 512, 1024, 512KB (524288), 1MB (1048576) bytes
 * Returns 0 on success, negative on failure */
static int disk_test(int drv)
{
    int status = 0;
    int test_num = 0;
    uint32_t i;
    static const uint32_t test_sizes[] = {
        128,            /* partial block */
        512,            /* single block */
        1024,           /* two blocks */
        512 * 1024,     /* 512KB - DMA threshold */
        1024 * 1024     /* 1MB */
    };
    /* Use platform-defined buffer address */
    uint32_t* tmp_buf32 = (uint32_t*)WOLFBOOT_LOAD_ADDRESS;
    uint8_t* tmp_buf = (uint8_t*)tmp_buf32;

    wolfBoot_printf("disk_test: Starting tests at block %d (buf @ %p)\n",
        DISK_TEST_BLOCK_ADDR, tmp_buf);

    for (test_num = 0; test_num < (int)(sizeof(test_sizes)/sizeof(test_sizes[0])); test_num++) {
        uint32_t test_sz = test_sizes[test_num];
        uint64_t test_addr = (uint64_t)DISK_TEST_BLOCK_ADDR * SDHCI_BLOCK_SIZE;
        uint32_t blocks_needed = (test_sz + SDHCI_BLOCK_SIZE - 1) / SDHCI_BLOCK_SIZE;

        wolfBoot_printf("  Test %d: size=%u bytes (%u blocks)... ",
            test_num + 1, test_sz, blocks_needed);

        /* Fill with test pattern */
        for (i = 0; i < test_sz / sizeof(uint32_t); i++) {
            tmp_buf32[i] = (test_num << 24) | i;
        }
        /* Handle remaining bytes for non-word-aligned sizes */
        for (i = (test_sz / sizeof(uint32_t)) * sizeof(uint32_t); i < test_sz; i++) {
            tmp_buf[i] = (uint8_t)((test_num << 4) | (i & 0x0F));
        }

        /* Write */
        status = disk_write(drv, test_addr, test_sz, tmp_buf);
        if (status != 0) {
            wolfBoot_printf("FAIL (write error %d)\n", status);
            continue;
        }

        /* Clear buffer */
        memset(tmp_buf, 0, test_sz);

        /* Read back */
        status = disk_read(drv, test_addr, test_sz, tmp_buf);
        if (status != 0) {
            wolfBoot_printf("FAIL (read error %d)\n", status);
            continue;
        }

        /* Verify pattern */
        for (i = 0; i < test_sz / sizeof(uint32_t); i++) {
            uint32_t expected = (test_num << 24) | i;
            if (tmp_buf32[i] != expected) {
                wolfBoot_printf("FAIL (verify @ word %u: got 0x%08X, expected 0x%08X)\n",
                    i, tmp_buf32[i], expected);
                status = -1;
                break;
            }
        }
        /* Verify remaining bytes for non-word-aligned sizes */
        if (status == 0) {
            for (i = (test_sz / sizeof(uint32_t)) * sizeof(uint32_t); i < test_sz; i++) {
                uint8_t expected = (uint8_t)((test_num << 4) | (i & 0x0F));
                if (tmp_buf[i] != expected) {
                    wolfBoot_printf("FAIL (verify @ byte %u: got 0x%02X, expected 0x%02X)\n",
                        i, tmp_buf[i], expected);
                    status = -1;
                    break;
                }
            }
        }

        if (status == 0) {
            wolfBoot_printf("PASS\n");
        }
    }

    wolfBoot_printf("disk_test: Complete\n");
    return status;
}
#endif /* DISK_TEST */

int disk_init(int drv)
{
    int r = sdhci_init();
    if (r != 0) {
        wolfBoot_printf("Failed to initialize SDHCI\n");
    }
    (void)drv;
#ifdef DISK_TEST
    disk_test(drv);
#endif
    return r;
}

void disk_close(int drv)
{
    (void)drv;
}

#endif /* DISK_SDCARD || DISK_EMMC */
