/* uc3l0.c
 *
 * HAL for the Atmel (Microchip) AT32UC3L0 family (AVR32UC, big-endian).
 * Tested target: UC3-L0 Xplained (AT32UC3L064).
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

#include <stdint.h>
#include <string.h>
#include "hal.h"
#include "image.h"
#ifdef DEBUG_UART
#include "uart_drv.h"
#endif

/* FLASHCDW (doc32099 section 8) */
#define FLASHCDW_BASE       0xFFFE0000UL
#define FLASHCDW_FCR        (*(volatile uint32_t *)(FLASHCDW_BASE + 0x00))
#define FLASHCDW_FCMD       (*(volatile uint32_t *)(FLASHCDW_BASE + 0x04))
#define FLASHCDW_FSR        (*(volatile uint32_t *)(FLASHCDW_BASE + 0x08))

#define FCR_FWS             (1UL << 6)
#define FCR_SEQBUF          (1UL << 9)
#define FCR_BRBUF           (1UL << 10)
#define FCMD_KEY            (0xA5UL << 24)
#define FCMD_PAGEN_SHIFT    8
#define FCMD_CMD_WP         0x01UL
#define FCMD_CMD_EP         0x02UL
#define FCMD_CMD_CPB        0x03UL
#define FSR_FRDY            (1UL << 0)
#define FSR_LOCKE           (1UL << 2)
#define FSR_PROGE           (1UL << 3)
#define FSR_HSMODE          (1UL << 6)
#define FCMD_CMD_HSEN       0x10UL

/* HMATRIXB: master 1 is CPU instruction fetch, slave 0 is FLASHCDW */
#define HMATRIX_BASE        0xFFFE0400UL
#define HMATRIX_MCFG1       (*(volatile uint32_t *)(HMATRIX_BASE + 0x04))
#define HMATRIX_SCFG0       (*(volatile uint32_t *)(HMATRIX_BASE + 0x40))
#define MCFG_ULBT_MASK      0x07UL
#define SCFG_SLOT_CYCLE_MASK 0xFFUL

/* PM and SCIF (doc32099 sections 12 and 13). Locked registers take an
 * UNLOCK write of 0xAA plus the register offset just before the write. */
#define PM_BASE             0xFFFF1400UL
#define PM_REG(o)           (*(volatile uint32_t *)(PM_BASE + (o)))
#define PM_MCCTRL_OFF       0x00
#define PM_CPUSEL_OFF       0x04
#define PM_PBASEL_OFF       0x0C
#define PM_PBBSEL_OFF       0x10
#define PM_UNLOCK           PM_REG(0x58)
#define PM_SR               PM_REG(0xD4)
#define PM_SR_CKRDY         (1UL << 5)
#define PM_MCSEL_RCSYS      0UL
#define PM_MCSEL_DFLL0      2UL
#define PM_MCSEL_RC120M     3UL
#define PM_SEL_DIV          (1UL << 7)
/* fsel = fmain / 2^(SEL+1) */
#define PM_SEL_DIV2         (PM_SEL_DIV | 0UL)
#define PM_SEL_DIV4         (PM_SEL_DIV | 1UL)
#define PM_SEL_DIV8         (PM_SEL_DIV | 2UL)
#define PM_SEL_HZ(f, div)   ((f) >> (((div) & 7UL) + 1UL))
#define RC120M_HZ           120000000UL
#define DFLL0_HZ            80000000UL

#define SCIF_BASE           0xFFFF1800UL
#define SCIF_REG(o)         (*(volatile uint32_t *)(SCIF_BASE + (o)))
#define SCIF_UNLOCK         SCIF_REG(0x18)
#define SCIF_RC120MCR_OFF   0x58
#define SCIF_RC120MCR_EN    (1UL << 0)
#define SCIF_PCLKSR         SCIF_REG(0x14)
#define SCIF_PCLKSR_OSC32RDY (1UL << 0)
#define SCIF_PCLKSR_DFLL0LOCKF (1UL << 9)
#define SCIF_PCLKSR_DFLL0RDY (1UL << 14)
#define SCIF_OSCCTRL32_OFF  0x20
#define SCIF_DFLL0CONF_OFF  0x24
#define SCIF_DFLL0FMUL_OFF  0x28
#define SCIF_DFLL0STEP_OFF  0x2C
#define SCIF_DFLL0SSG_OFF   0x30
#define SCIF_GCCTRL0        SCIF_REG(0x70)
/* 2-pin crystal, 32 kHz output on, 131072 RCSYS cycles startup (the
 * UC3-L0 Xplained's 32.768 kHz crystal on XIN32/XOUT32) */
#define SCIF_OSCCTRL32_VAL  ((5UL << 16) | (1UL << 8) | (1UL << 2) | 1UL)
#define SCIF_DFLL0CONF_EN   (1UL << 0)
#define SCIF_DFLL0CONF_MODE (1UL << 1)
/* Generic clock 0 is the DFLL reference; source 1 is CLK_32 (OSC32K) */
#define SCIF_GCCTRL_OSC32K  ((1UL << 8) | 1UL)
/* 16.16 multiplier: 80 MHz / 32768 Hz = 2441.40625 */
#define DFLL0_FMUL_80MHZ    0x09896800UL
#define DFLL0_STEP_INIT     ((4UL << 16) | 4UL)
/* (80 - 40) * 255 / (150 - 40) */
#define DFLL0_COARSE_80MHZ  (92UL << 24)
#define PM_PBAMASK_OFF      0x28
#define PM_PBAMASK_FREQM    (1UL << 7)

#define FREQM_BASE          0xFFFF2800UL
#define FREQM_CTRL          (*(volatile uint32_t *)(FREQM_BASE + 0x00))
#define FREQM_MODE          (*(volatile uint32_t *)(FREQM_BASE + 0x04))
#define FREQM_STATUS        (*(volatile uint32_t *)(FREQM_BASE + 0x08))
#define FREQM_VALUE         (*(volatile uint32_t *)(FREQM_BASE + 0x0C))
#define FREQM_CTRL_START    (1UL << 0)
#define FREQM_STATUS_BUSY   (1UL << 0)
#define FREQM_STATUS_RCLKBUSY (1UL << 1)
#define FREQM_CLK_DFLL0     7UL
#define FREQM_CLK_RC120M    15UL
/* REFCEN, REFNUM 128, REFSEL OSC32 (1). The count over 128 periods of
 * 32.768 kHz is the clock in Hz / 256. */
#define FREQM_MODE_VAL(clk) ((1UL << 31) | ((clk) << 16) | (128UL << 8) | 1UL)
#define FREQM_HZ(val)       ((val) << 8)
#define DFLL0_HZ_MIN        (DFLL0_HZ - DFLL0_HZ / 100UL)
#define DFLL0_HZ_MAX        (DFLL0_HZ + DFLL0_HZ / 100UL)
/* Poll bound for the crystal startup and the DFLL lock, in loop
 * iterations at the 30 MHz RC120M clock; well above the 131072 RCSYS
 * cycle startup count */
#define CLK_POLL_MAX        12000000UL
/* Poll bound for a FLASHCDW command: about 0.15 s at 40 MHz, far above
 * the page erase and write times */
#define FLASHCDW_TIMEOUT    1000000UL

#define UNLOCK_KEY          (0xAAUL << 24)

#define FLASH_BASE          0x80000000UL
#define FLASH_SIZE          (64UL * 1024UL)
#define FLASH_PAGE_SIZE     256UL

/* FSR.LOCKE and FSR.PROGE clear on read, so collect them over every read */
static int flashcdw_cmd(uint32_t cmd, uint32_t page)
{
    uint32_t fsr;
    uint32_t err = 0;
    uint32_t n = FLASHCDW_TIMEOUT;

    do {
        fsr = FLASHCDW_FSR;
    } while ((fsr & FSR_FRDY) == 0 && --n != 0);
    if (n == 0)
        return -1;
    FLASHCDW_FCMD = FCMD_KEY | (page << FCMD_PAGEN_SHIFT) | cmd;
    n = FLASHCDW_TIMEOUT;
    do {
        fsr = FLASHCDW_FSR;
        err |= fsr;
    } while ((fsr & FSR_FRDY) == 0 && --n != 0);
    if (n == 0 || (err & (FSR_LOCKE | FSR_PROGE)) != 0)
        return -1;
    return 0;
}

static void __attribute__((noinline)) pm_write(uint32_t off, uint32_t val)
{
    while ((PM_SR & PM_SR_CKRDY) == 0)
        ;
    PM_UNLOCK = UNLOCK_KEY | off;
    PM_REG(off) = val;
}

/* The clock helpers stay out of line: inlined at -Os they push wolfBoot
 * past its 16 KB partition */
static void __attribute__((noinline)) scif_write(uint32_t off, uint32_t val)
{
    SCIF_UNLOCK = UNLOCK_KEY | off;
    SCIF_REG(off) = val;
}

/* Wait until (*reg & mask) == want */
static int __attribute__((noinline)) reg_wait(volatile uint32_t *reg,
    uint32_t mask, uint32_t want)
{
    uint32_t n;

    for (n = 0; n < CLK_POLL_MAX; n++) {
        if ((*reg & mask) == want)
            return 0;
    }
    return -1;
}

#define scif_wait(mask) reg_wait(&SCIF_PCLKSR, (mask), (mask))

/* DFLL0 closed loop at 80 MHz. DFLL0RDY stays low until DFLL0CONF.EN is
 * set; after that every DFLL register write waits for it. The loop starts
 * from the COARSE value for 80 MHz in the 40-150 MHz range, not from the
 * 40 MHz floor. */
static const uint32_t dfll_cfg[][2] = {
    { SCIF_DFLL0STEP_OFF, DFLL0_STEP_INIT },
    { SCIF_DFLL0FMUL_OFF, DFLL0_FMUL_80MHZ },
    { SCIF_DFLL0SSG_OFF, 0 },
    { SCIF_DFLL0CONF_OFF, SCIF_DFLL0CONF_EN | SCIF_DFLL0CONF_MODE |
        DFLL0_COARSE_80MHZ },
};

/* FREQM counts a clock against the 32.768 kHz crystal, independent of the
 * DFLL lock flags */
static int __attribute__((noinline)) clk_measure(uint32_t clk, uint32_t *val)
{
    if ((PM_REG(PM_PBAMASK_OFF) & PM_PBAMASK_FREQM) == 0)
        pm_write(PM_PBAMASK_OFF, PM_REG(PM_PBAMASK_OFF) | PM_PBAMASK_FREQM);
    FREQM_MODE = FREQM_MODE_VAL(clk);
    if (reg_wait(&FREQM_STATUS, FREQM_STATUS_RCLKBUSY, 0) != 0)
        return -1;
    FREQM_CTRL = FREQM_CTRL_START;
    if (reg_wait(&FREQM_STATUS, FREQM_STATUS_BUSY, 0) != 0)
        return -1;
    *val = FREQM_VALUE & 0x00FFFFFFUL;
    return 0;
}

static int dfll_measure(uint32_t *val)
{
    if (clk_measure(FREQM_CLK_DFLL0, val) != 0 ||
            FREQM_HZ(*val) < DFLL0_HZ_MIN || FREQM_HZ(*val) > DFLL0_HZ_MAX)
        return -1;
    return 0;
}

static void __attribute__((noinline)) dfll_stop(void)
{
    /* Slow it to the floor before disabling it */
    scif_write(SCIF_DFLL0CONF_OFF, SCIF_DFLL0CONF_EN);
    (void)scif_wait(SCIF_PCLKSR_DFLL0RDY);
    scif_write(SCIF_DFLL0CONF_OFF, 0);
}

/* The DFLL locks to the 32.768 kHz crystal (pinsel 0, the dedicated
 * XIN32/XOUT32 pins). A warm reset leaves the crystal running, so its
 * startup is waited for only once per power-up. */
#define DFLL_TRIES          4
static int dfll_start(void)
{
    unsigned int i;
    unsigned int t;
    uint32_t val = 0;
    int ret = -1;

    if ((SCIF_PCLKSR & SCIF_PCLKSR_OSC32RDY) == 0) {
        /* Configure first: changing OSC32EN together with MODE or
         * STARTUP is not allowed */
        scif_write(SCIF_OSCCTRL32_OFF, SCIF_OSCCTRL32_VAL & ~1UL);
        scif_write(SCIF_OSCCTRL32_OFF, SCIF_OSCCTRL32_VAL);
        if (scif_wait(SCIF_PCLKSR_OSC32RDY) != 0)
            return -1;
    }
    SCIF_GCCTRL0 = SCIF_GCCTRL_OSC32K;
#ifndef __WOLFBOOT
    /* The application keeps the DFLL wolfBoot started if it measures
     * right; wolfBoot itself always starts after a reset, with it off */
    if ((SCIF_PCLKSR & SCIF_PCLKSR_DFLL0LOCKF) != 0 &&
            dfll_measure(&val) == 0)
        return 0;
#endif
    /* The fine lock flag alone is not trusted: the frequency is measured
     * after every lock, and a wrong one restarts the DFLL */
    for (t = 0; t < DFLL_TRIES && ret != 0; t++) {
        dfll_stop();
        scif_write(SCIF_DFLL0CONF_OFF, SCIF_DFLL0CONF_EN);
        for (i = 0; i < sizeof(dfll_cfg) / sizeof(dfll_cfg[0]); i++) {
            if (scif_wait(SCIF_PCLKSR_DFLL0RDY) != 0)
                break;
            scif_write(dfll_cfg[i][0], dfll_cfg[i][1]);
        }
        val = 0;
        if (i == sizeof(dfll_cfg) / sizeof(dfll_cfg[0]) &&
                scif_wait(SCIF_PCLKSR_DFLL0LOCKF) == 0 &&
                dfll_measure(&val) == 0)
            ret = 0;
    }
    if (ret != 0)
        dfll_stop();
    return ret;
}

/* PBB carries the FLASHCDW interface, which must run at the CPU clock */
static void __attribute__((noinline)) clock_div(uint32_t div)
{
    pm_write(PM_CPUSEL_OFF, div);
    pm_write(PM_PBASEL_OFF, div);
    pm_write(PM_PBBSEL_OFF, div);
    while ((PM_SR & PM_SR_CKRDY) == 0)
        ;
}

/* PBA clock for the UART driver, set by clock_init() */
uint32_t uc3l0_pba_hz;

/* 40 MHz from the DFLL at 80 MHz / 2. One wait state needs high speed read
 * mode above 30 MHz (50 MHz limit); 40 MHz is the 20% margin that Rev. B
 * DFLL erratum 11 asks for. The read mode is switched while running from
 * RCSYS (115 kHz), which covers the 500 ns settling time of the Rev. B
 * erratum whatever clock the loader left. */
static void clock_init(void)
{
    uint32_t n;
    uint32_t div;

    pm_write(PM_MCCTRL_OFF, PM_MCSEL_RCSYS);
    while ((PM_SR & PM_SR_CKRDY) == 0)
        ;

    /* Erratum (doc32099 35.1.2): flash writes from code running in flash
     * may fail with FWS=1 unless instruction fetch uses unlimited bursts
     * and FLASHCDW has the maximum slot cycle limit. */
    HMATRIX_MCFG1 &= ~MCFG_ULBT_MASK;
    HMATRIX_SCFG0 |= SCFG_SLOT_CYCLE_MASK;
    FLASHCDW_FCR |= FCR_FWS | FCR_SEQBUF | FCR_BRBUF;
    /* HSMODE is final once the command completes; polling it longer would
     * take tens of seconds at RCSYS before the fallback */
    n = (flashcdw_cmd(FCMD_CMD_HSEN, 0) == 0 &&
        (FLASHCDW_FSR & FSR_HSMODE) != 0);
    /* RC120M can run up to about 150 MHz, so /4 needs high speed read
     * mode; without it RC120M runs at /8 and the DFLL at /4 (20 MHz),
     * within the 30 MHz normal read mode limit */
    div = (n != 0) ? PM_SEL_DIV4 : PM_SEL_DIV8;

    SCIF_UNLOCK = UNLOCK_KEY | SCIF_RC120MCR_OFF;
    SCIF_REG(SCIF_RC120MCR_OFF) = SCIF_RC120MCR_EN;
    while ((SCIF_REG(SCIF_RC120MCR_OFF) & SCIF_RC120MCR_EN) == 0)
        ;

    /* RC120M must be divided by at least 4 before it becomes the main
     * clock */
    clock_div(div);
    pm_write(PM_MCCTRL_OFF, PM_MCSEL_RC120M);
    while ((PM_SR & PM_SR_CKRDY) == 0)
        ;
    uc3l0_pba_hz = PM_SEL_HZ(RC120M_HZ, div);

    /* RC120M is too far off for a UART (measured about 8% fast on one
     * board). Switch to the DFLL at the same divider when it locks, then
     * speed up; otherwise stay on RC120M at its measured rate. */
    if (dfll_start() == 0) {
        pm_write(PM_MCCTRL_OFF, PM_MCSEL_DFLL0);
        while ((PM_SR & PM_SR_CKRDY) == 0)
            ;
        div = (n != 0) ? PM_SEL_DIV2 : PM_SEL_DIV4;
        clock_div(div);
        uc3l0_pba_hz = PM_SEL_HZ(DFLL0_HZ, div);
    }
    else if (clk_measure(FREQM_CLK_RC120M, &n) == 0) {
        uc3l0_pba_hz = PM_SEL_HZ(FREQM_HZ(n), div);
    }
}

void hal_init(void)
{
    clock_init();
#ifdef DEBUG_UART
    uart_init(57600, 8, 'N', 1);
#endif
}

void hal_prepare_boot(void)
{
}

/* The page buffer is loaded with 64-bit stores at flash addresses inside the
 * page; bytes not stored stay 0xFF and leave the flash cells unchanged. */
int hal_flash_write(uint32_t address, const uint8_t *data, int len)
{
    uint32_t addr = address;
    int i = 0;

    if (addr < FLASH_BASE)
        addr += FLASH_BASE;
    if (len < 0 || addr < FLASH_BASE ||
            (addr - FLASH_BASE) + (uint32_t)len > FLASH_SIZE)
        return -1;

    while (i < len) {
        uint32_t page = (addr - FLASH_BASE) / FLASH_PAGE_SIZE;
        uint32_t page_end = FLASH_BASE + (page + 1) * FLASH_PAGE_SIZE;
        uint32_t dw = addr & ~7UL;

        if (flashcdw_cmd(FCMD_CMD_CPB, 0) != 0)
            return -1;
        while (dw < page_end && i < len) {
            uint8_t buf[8];
            uint32_t w[2];
            int j;

            for (j = 0; j < 8; j++) {
                if ((dw + j) >= addr && i < len) {
                    buf[j] = data[i++];
                    addr++;
                }
                else {
                    buf[j] = 0xFF;
                }
            }
            /* The page buffer takes a doubleword as two word writes, low
             * address first (doc32099 8.4.8) */
            memcpy(w, buf, sizeof(w));
            *(volatile uint32_t *)dw = w[0];
            *(volatile uint32_t *)(dw + 4) = w[1];
            dw += 8;
        }
        if (flashcdw_cmd(FCMD_CMD_WP, page) != 0)
            return -1;
    }
    return 0;
}

int hal_flash_erase(uint32_t address, int len)
{
    uint32_t addr = address;
    uint32_t end;

    if (addr < FLASH_BASE)
        addr += FLASH_BASE;
    if (len <= 0 || addr < FLASH_BASE ||
            (addr - FLASH_BASE) + (uint32_t)len > FLASH_SIZE)
        return -1;
    end = addr + (uint32_t)len;
    addr &= ~(FLASH_PAGE_SIZE - 1);
    while (addr < end) {
        if (flashcdw_cmd(FCMD_CMD_EP, (addr - FLASH_BASE) / FLASH_PAGE_SIZE)
                != 0)
            return -1;
        addr += FLASH_PAGE_SIZE;
    }
    return 0;
}

/* With the sequential and branch target buffers on, page buffer loads are
 * lost and a page write leaves the flash unchanged, so they stay off while
 * the flash is unlocked */
void hal_flash_unlock(void)
{
    FLASHCDW_FCR &= ~(FCR_SEQBUF | FCR_BRBUF);
}

void hal_flash_lock(void)
{
    FLASHCDW_FCR |= FCR_SEQBUF | FCR_BRBUF;
}
