/* nxp_s32k1xx.c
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
 * HAL for NXP S32K1xx (S32K142, S32K144, S32K146, S32K148) and the register
 * compatible NXP MCX E247.
 * Tested on S32K142: Cortex-M4F, 256KB Flash, 32KB SRAM
 */

#include <stdint.h>
#include <string.h>
#include "image.h"
#include "hal.h"
#include "printf.h"

/* Override RAMFUNCTION for test-app: when RAM_CODE is set but not __WOLFBOOT,
 * we still need flash functions to run from RAM for self-programming. */
#if defined(RAM_CODE) && !defined(__WOLFBOOT)
    #undef RAMFUNCTION
    #define RAMFUNCTION __attribute__((used,section(".ramcode"),long_call))
#endif

/* Assembly helpers */
#define DMB() __asm__ volatile ("dmb")
#define DSB() __asm__ volatile ("dsb")
#define ISB() __asm__ volatile ("isb")

/* PRIMASK helpers for critical sections */
#define __get_PRIMASK() ({ \
    uint32_t primask; \
    __asm__ volatile ("mrs %0, primask" : "=r" (primask)); \
    primask; \
})

#define __set_PRIMASK(primask) \
    __asm__ volatile ("msr primask, %0" :: "r" (primask) : "memory")

#define __disable_irq() \
    __asm__ volatile ("cpsid i" ::: "memory")

#define __enable_irq() \
    __asm__ volatile ("cpsie i" ::: "memory")

#include "s32k1xx.h"

/* ============== Flash Configuration Field (FCF) ============== */
/* Located at 0x400-0x40F in flash */

#ifdef __WOLFBOOT

/* Flash Option Byte - override with CFLAGS_EXTRA+=-DWOLFBOOT_FOPT=0xF7 */
#ifndef WOLFBOOT_FOPT
#define WOLFBOOT_FOPT 0xFF
#endif

#define FCF_LEN (16)
const uint8_t __attribute__((section(".flash_config"))) flash_config[FCF_LEN] = {
    /* Backdoor comparison key (8 bytes) */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    /* Program Flash Protection (4 bytes) - all unprotected */
    0xFF, 0xFF, 0xFF, 0xFF,
    /* Flash Security Byte */
    0xFE,  /* SEC=10 (unsecured), FSLACC=11, MEEN=11, KEYEN=11 */
    /* Flash Option Byte */
    WOLFBOOT_FOPT,
    /* EEPROM Protection Byte */
    0xFF,
    /* Data Flash Protection Byte */
    0xFF
};
#endif

/* ============== Watchdog Functions ============== */

/* Disable watchdog - must be called within 128 bus clock cycles after reset
 * or after unlocking. The watchdog is enabled by default after reset.
 */
static void watchdog_disable(void)
{
    /* Unlock watchdog by writing unlock key to CNT register */
    WDOG_CNT = WDOG_CNT_UNLOCK;

    /* Wait for unlock to complete (ULK bit set) */
    while (!(WDOG_CS & WDOG_CS_ULK)) {}

    /* Set timeout to max and disable watchdog */
    WDOG_TOVAL = WDOG_TOVAL_DEFAULT;
    WDOG_CS = WDOG_CS_DISABLE_CFG;

    /* Wait for reconfiguration to complete (RCS bit set) */
    while (!(WDOG_CS & WDOG_CS_RCS)) {}
}

#ifdef WATCHDOG
/* Enable watchdog with specified timeout value
 * timeout_ms: timeout in milliseconds (max ~512ms with LPO clock)
 * LPO clock is 128kHz, so each tick is ~7.8125us
 * For longer timeouts, use PRES bit for 256x prescaler
 */
static void watchdog_enable(uint32_t timeout_ms)
{
    uint32_t toval;
    uint32_t cs_cfg = WDOG_CS_ENABLE_CFG;

    /* Calculate TOVAL from timeout_ms
     * LPO = 128kHz = 128 ticks/ms
     * With PRES=0: max timeout = 65535/128 = 512ms
     * With PRES=1: max timeout = 65535*256/128 = 131 seconds
     */
    if (timeout_ms > 512) {
        /* Use prescaler for longer timeouts */
        cs_cfg |= WDOG_CS_PRES;
        toval = (timeout_ms * 128) / 256;
    } else {
        toval = timeout_ms * 128;
    }

    /* Clamp to max value */
    if (toval > 0xFFFF) {
        toval = 0xFFFF;
    }

    /* Unlock watchdog */
    WDOG_CNT = WDOG_CNT_UNLOCK;
    while (!(WDOG_CS & WDOG_CS_ULK)) {}

    /* Configure and enable */
    WDOG_TOVAL = toval;
    WDOG_CS = cs_cfg;

    /* Wait for reconfiguration to complete */
    while (!(WDOG_CS & WDOG_CS_RCS)) {}
}

#endif /* WATCHDOG */

/* ============== Clock Configuration ============== */

/* SIRC - Slow Internal RC (8 MHz) register fields */
#define SCG_SIRCCSR_SIRCEN      (1UL << 0)
#define SCG_SIRCCSR_SIRCVLD     (1UL << 24)
#define SCG_xCCR_SCS_SIRC       (2UL << SCG_xCCR_SCS_SHIFT)
#define SCG_CSR_SCS_SIRC        (2UL << SCG_CSR_SCS_SHIFT)

#ifdef WOLFBOOT_RESTORE_CLOCK
/* Restore clock to safe default (SIRC 8 MHz) before booting application.
 * This allows the application to configure clocks from a known state.
 */
static void clock_restore_sirc(void)
{
    /* Enable SIRC (8 MHz) if not already enabled */
    SCG_SIRCDIV = (1UL << 8) | (1UL << 0);  /* SIRCDIV1=/1, SIRCDIV2=/1 */
    SCG_SIRCCFG = 0;  /* Range 0: 2 MHz (default) - actually S32K uses 8MHz SIRC */
    SCG_SIRCCSR = SCG_SIRCCSR_SIRCEN;

    /* Wait for SIRC valid */
    while (!(SCG_SIRCCSR & SCG_SIRCCSR_SIRCVLD)) {}

    /* Switch to SIRC as system clock
     * SCS = SIRC (2)
     * DIVCORE = /1 (8 MHz)
     * DIVBUS = /1 (8 MHz)
     * DIVSLOW = /1 (8 MHz)
     */
    SCG_RCCR = SCG_xCCR_SCS_SIRC |
               (0UL << SCG_xCCR_DIVCORE_SHIFT) |
               (0UL << SCG_xCCR_DIVBUS_SHIFT) |
               (0UL << SCG_xCCR_DIVSLOW_SHIFT);

    /* Wait for clock switch */
    while ((SCG_CSR & SCG_CSR_SCS_MASK) != SCG_CSR_SCS_SIRC) {}

    /* Disable FIRC to save power (application can re-enable if needed) */
    SCG_FIRCCSR &= ~SCG_FIRCCSR_FIRCEN;
}
#endif /* WOLFBOOT_RESTORE_CLOCK */

#if defined(S32K1XX_CLOCK_80MHZ) || defined(S32K1XX_CODE_CACHE)
/* Bound for the SOSC, SPLL, system clock, power mode and code cache waits,
 * in reads of the status register: at least about 60 ms at 112 MHz, where
 * the slowest of them, the crystal start, takes a few ms. */
#ifndef S32K1XX_WAIT_LOOPS
#define S32K1XX_WAIT_LOOPS 1000000UL
#endif

/* Wait until (*reg & mask) == val. Returns 0, or -1 after
 * S32K1XX_WAIT_LOOPS reads. In RAM, as the cache helpers run during flash
 * commands. */
static int RAMFUNCTION reg_wait(volatile uint32_t *reg, uint32_t mask,
    uint32_t val)
{
    uint32_t n;
    int ret = -1;

    for (n = 0; n < S32K1XX_WAIT_LOOPS; n++) {
        if ((*reg & mask) == val) {
            ret = 0;
            break;
        }
    }
    return ret;
}
#endif

static void clock_init_firc(void)
{
    /* Enable FIRC (48 MHz) */
    SCG_FIRCDIV = (1UL << 8) | (1UL << 0);  /* FIRCDIV1=/1, FIRCDIV2=/1 */
    SCG_FIRCCFG = 0;  /* Range 0: 48 MHz */
    SCG_FIRCCSR = SCG_FIRCCSR_FIRCEN;

    /* Wait for FIRC valid */
    while (!(SCG_FIRCCSR & SCG_FIRCCSR_FIRCVLD)) {}
}

/* wolfBoot never runs in HSRUN, where flash cannot be programmed or erased.
 * An application enters it with s32k1xx_clock_hsrun() (S32K1XX_CLOCK_80MHZ). */
#ifdef S32K1XX_CLOCK_HSRUN
#error "S32K1XX_CLOCK_HSRUN is removed: use s32k1xx_clock_hsrun()"
#endif

#ifdef S32K1XX_CLOCK_80MHZ

/* Crystal on the SOSC (EXTAL/XTAL) pins */
#ifndef S32K1XX_SOSC_FREQ
#define S32K1XX_SOSC_FREQ 8000000UL
#endif

/* SPLL input divider: the SPLL reference is SOSC / (PREDIV + 1). Set
 * S32K1XX_SPLL_PREDIV when the crystal cannot reach both VCO frequencies
 * below with a multiplier of 16-47 (for 16 MHz, use 1). */
#ifndef S32K1XX_SPLL_PREDIV
#define S32K1XX_SPLL_PREDIV 0UL
#endif
#if S32K1XX_SPLL_PREDIV > 7
#error "S32K1XX_SPLL_PREDIV must be 0-7"
#endif
#define SPLL_REF_FREQ   (S32K1XX_SOSC_FREQ / (S32K1XX_SPLL_PREDIV + 1UL))
#if (S32K1XX_SOSC_FREQ % (S32K1XX_SPLL_PREDIV + 1UL)) != 0
#error "S32K1XX_SOSC_FREQ is not a multiple of S32K1XX_SPLL_PREDIV + 1"
#endif

/* VCO_CLK = SOSC / (PREDIV + 1) * (MULT + 16) = 320 MHz, SPLL_CLK = 160 MHz */
#define SPLL_VCO_FREQ   320000000UL
#define SPLL_MULT       ((SPLL_VCO_FREQ / SPLL_REF_FREQ) - 16UL)
#if (SPLL_VCO_FREQ % SPLL_REF_FREQ) != 0 || \
    (SPLL_VCO_FREQ / SPLL_REF_FREQ) < 16 || \
    (SPLL_VCO_FREQ / SPLL_REF_FREQ) > 47
#error "S32K1XX_SOSC_FREQ cannot produce a 320 MHz VCO: set S32K1XX_SPLL_PREDIV"
#endif

/* HSRUN: VCO_CLK = 224 MHz, SPLL_CLK = 112 MHz (the FRDM-MCXE247 SDK
 * BOARD_BootClockHSRUN configuration) */
#define SPLL_VCO_HSRUN_FREQ 224000000UL
#define SPLL_MULT_HSRUN ((SPLL_VCO_HSRUN_FREQ / SPLL_REF_FREQ) - 16UL)
#if (SPLL_VCO_HSRUN_FREQ % SPLL_REF_FREQ) != 0 || \
    (SPLL_VCO_HSRUN_FREQ / SPLL_REF_FREQ) < 16 || \
    (SPLL_VCO_HSRUN_FREQ / SPLL_REF_FREQ) > 47
#error "S32K1XX_SOSC_FREQ cannot produce a 224 MHz VCO: set S32K1XX_SPLL_PREDIV"
#endif

/* FIRC as system clock: 48 MHz core and bus, 24 MHz flash. Valid in RUN
 * and in HSRUN, so the clock waits there while the SPLL is reprogrammed or
 * the power mode changes. */
#define SCG_xCCR_FIRC_48MHZ     (SCG_xCCR_SCS_FIRC | \
                                 (0UL << SCG_xCCR_DIVCORE_SHIFT) | \
                                 (0UL << SCG_xCCR_DIVBUS_SHIFT) | \
                                 (1UL << SCG_xCCR_DIVSLOW_SHIFT))

/* Wait for the system clock switch to scs. Returns 0, or -1 on timeout. */
static int sysclk_wait(uint32_t scs)
{
    return reg_wait(&SCG_CSR, SCG_CSR_SCS_MASK, scs);
}

/* Wait for the power mode in SMC_PMSTAT. Returns 0, or -1 on timeout. */
static int pmstat_wait(uint32_t mode)
{
    return reg_wait(&SMC_PMSTAT, 0xFFUL, mode);
}

/* SOSC: crystal, high range (required when it feeds the SPLL). Returns 0,
 * or -1 when the crystal does not start. */
static int sosc_start(void)
{
    if ((SCG_SOSCCSR & SCG_SOSCCSR_SOSCVLD) != 0U)
        return 0;
    SCG_SOSCCSR = 0;
    SCG_SOSCDIV = (1UL << 8) | (1UL << 0);  /* SOSCDIV1=/1, SOSCDIV2=/1 */
    SCG_SOSCCFG = SCG_SOSCCFG_RANGE_HIGH | SCG_SOSCCFG_EREFS;
    SCG_SOSCCSR = SCG_SOSCCSR_SOSCEN;
    return reg_wait(&SCG_SOSCCSR, SCG_SOSCCSR_SOSCVLD, SCG_SOSCCSR_SOSCVLD);
}

/* Program and lock the SPLL. SPLLCFG can only be written while the SPLL is
 * disabled, so the system clock must not be running from it. Returns 0, or
 * -1 when the SPLL does not lock. */
static int spll_start(uint32_t mult, uint32_t div1, uint32_t div2)
{
    SCG_SPLLCSR = 0;
    SCG_SPLLDIV = (div1 << SCG_SPLLDIV_SPLLDIV1_SHIFT) |
                  (div2 << SCG_SPLLDIV_SPLLDIV2_SHIFT);
    SCG_SPLLCFG = (mult << SCG_SPLLCFG_MULT_SHIFT) |
                  (S32K1XX_SPLL_PREDIV << SCG_SPLLCFG_PREDIV_SHIFT);
    SCG_SPLLCSR = SCG_SPLLCSR_SPLLEN;
    return reg_wait(&SCG_SPLLCSR, SCG_SPLLCSR_SPLLVLD, SCG_SPLLCSR_SPLLVLD);
}

/* The RCCR/HCCR settings these functions program. SCG_CSR shows the active
 * one in the same layout; with SPLLCFG it fixes the core frequency. */
#define SCG_xCCR_SPLL_80MHZ     (SCG_xCCR_SCS_SPLL | \
                                 (1UL << SCG_xCCR_DIVCORE_SHIFT) | \
                                 (1UL << SCG_xCCR_DIVBUS_SHIFT) | \
                                 (2UL << SCG_xCCR_DIVSLOW_SHIFT))
#define SCG_xCCR_SPLL_112MHZ    (SCG_xCCR_SCS_SPLL | \
                                 (0UL << SCG_xCCR_DIVCORE_SHIFT) | \
                                 (1UL << SCG_xCCR_DIVBUS_SHIFT) | \
                                 (3UL << SCG_xCCR_DIVSLOW_SHIFT))
/* SCS and the DIVCORE, DIVBUS and DIVSLOW fields */
#define SCG_xCCR_FIELDS         0x0F0F00FFUL
/* MULT and PREDIV */
#define SCG_SPLLCFG_FIELDS      ((0x1FUL << SCG_SPLLCFG_MULT_SHIFT) | \
                                 (0x7UL << SCG_SPLLCFG_PREDIV_SHIFT))

/* Non-zero when the core already runs in power mode pmstat with the clock
 * setting xccr and the SPLL at mult, as programmed by this file */
static int clock_is(uint32_t pmstat, uint32_t xccr, uint32_t mult)
{
    return ((SMC_PMSTAT & 0xFFUL) == pmstat) &&
           ((SCG_CSR & SCG_xCCR_FIELDS) == xccr) &&
           ((SCG_SPLLCFG & SCG_SPLLCFG_FIELDS) ==
            ((mult << SCG_SPLLCFG_MULT_SHIFT) |
             (S32K1XX_SPLL_PREDIV << SCG_SPLLCFG_PREDIV_SHIFT)));
}

/* Stop the SPLL and SOSC once the system clock no longer uses them */
static void clock_stop_spll(void)
{
    SCG_SPLLCSR = 0;
    SCG_SOSCCSR = 0;
}

/* Start the FIRC (48 MHz) if it is off. Returns 0, or -1 when it does not
 * become valid. */
static int firc_start(void)
{
    if ((SCG_FIRCCSR & SCG_FIRCCSR_FIRCVLD) != 0U)
        return 0;
    SCG_FIRCDIV = (1UL << 8) | (1UL << 0);  /* FIRCDIV1=/1, FIRCDIV2=/1 */
    SCG_FIRCCFG = 0;  /* Range 0: 48 MHz */
    SCG_FIRCCSR = SCG_FIRCCSR_FIRCEN;
    return reg_wait(&SCG_FIRCCSR, SCG_FIRCCSR_FIRCVLD, SCG_FIRCCSR_FIRCVLD);
}

/* Fall back to RUN mode on the FIRC at 48 MHz, from RUN or HSRUN on any
 * clock, and stop the SPLL. The FIRC is started first if it is off (wolfBoot
 * stops it before the application with WOLFBOOT_RESTORE_CLOCK). Returns 0,
 * or -1 when the FIRC, the clock or the power mode does not switch; the SPLL
 * then stays on. */
static int clock_run_firc(void)
{
    int ret;

    ret = firc_start();
    if (ret == 0) {
        /* HSRUN takes HCCR and RUN takes RCCR: put both on the FIRC */
        SCG_HCCR = SCG_xCCR_FIRC_48MHZ;
        SCG_RCCR = SCG_xCCR_FIRC_48MHZ;
        ret = sysclk_wait(SCG_CSR_SCS_FIRC);
    }
    if (ret == 0 && (SMC_PMSTAT & 0xFFUL) != SMC_PMSTAT_RUN) {
        SMC_PMCTRL = (SMC_PMCTRL & ~(3UL << SMC_PMCTRL_RUNM_SHIFT)) |
                     SMC_PMCTRL_RUNM_RUN;
        ret = pmstat_wait(SMC_PMSTAT_RUN);
    }
    if (ret == 0)
        clock_stop_spll();
    return ret;
}

/* RUN mode at 80 MHz (reference manual "Normal RUN" example):
 * SOSC -> SPLL 160 MHz -> CORE/SYS 80 MHz (/2), BUS 40 MHz (/2 of core),
 * FLASH 26.67 MHz (/3 of core, the RUN mode maximum). Called in RUN mode.
 * Returns 0; -1 when the crystal, the SPLL or the switch fails, with the
 * core back on the FIRC at 48 MHz; or -2 when even that switch fails.
 */
static int clock_init_spll(void)
{
    int ret;

    ret = sosc_start();
    if (ret == 0)
        ret = spll_start(SPLL_MULT, 2UL, 3UL); /* DIV1 /2: 80, DIV2 /4: 40 */
    if (ret == 0) {
        /* Switch the system clock to the SPLL */
        SCG_RCCR = SCG_xCCR_SPLL_80MHZ;
        ret = sysclk_wait(SCG_CSR_SCS_SPLL);
    }
    if (ret != 0 && clock_run_firc() != 0)
        ret = -2;
    return ret;
}

int s32k1xx_clock_80mhz(void)
{
    int ret;

    /* The LPUART runs from the FIRC, which wolfBoot stops before the
     * application with WOLFBOOT_RESTORE_CLOCK. Only from RUN: a failure
     * here must not leave the core in HSRUN, and the way out of HSRUN
     * below starts the FIRC itself (-2 if it does not start). */
    ret = 0;
    if ((SMC_PMSTAT & 0xFFUL) == SMC_PMSTAT_RUN)
        ret = firc_start();
    if (ret == 0 &&
            !clock_is(SMC_PMSTAT_RUN, SCG_xCCR_SPLL_80MHZ, SPLL_MULT)) {
        /* Leave HSRUN, or an SPLL set up some other way, for the FIRC
         * first: the SPLL cannot be reprogrammed while it runs the core */
        if (((SMC_PMSTAT & 0xFFUL) != SMC_PMSTAT_RUN ||
                (SCG_CSR & SCG_CSR_SCS_MASK) == SCG_CSR_SCS_SPLL) &&
                clock_run_firc() != 0)
            ret = -2;
        if (ret == 0)
            ret = clock_init_spll();
    }
    return ret;
}

/* HSRUN at 112 MHz: SOSC -> SPLL 112 MHz -> CORE/SYS 112 MHz (/1), BUS
 * 56 MHz (/2), FLASH 28 MHz (/4), following the SDK sequence: enter HSRUN on
 * the FIRC, then switch to the SPLL. Flash cannot be programmed or erased in
 * HSRUN; call s32k1xx_clock_run() first. */
int s32k1xx_clock_hsrun(void)
{
    int ret;

    if (clock_is(SMC_PMSTAT_HSRUN, SCG_xCCR_SPLL_112MHZ, SPLL_MULT_HSRUN))
        return 0;
    /* HSRUN set up some other way: back to RUN on the FIRC first, since
     * HCCR, not RCCR, picks the clock in HSRUN */
    if ((SMC_PMSTAT & 0xFFUL) == SMC_PMSTAT_HSRUN && clock_run_firc() != 0)
        return -2;
    /* PMPROT can be written once after reset: allow HSRUN unless already
     * allowed, then check that it took */
    if ((SMC_PMPROT & SMC_PMPROT_AHSRUN) == 0U)
        SMC_PMPROT = SMC_PMPROT_AHSRUN;
    if ((SMC_PMPROT & SMC_PMPROT_AHSRUN) == 0U)
        return -1;

    /* Leave the SPLL while its VCO changes. The FIRC may be off: wolfBoot
     * stops it before the application with WOLFBOOT_RESTORE_CLOCK. */
    ret = clock_run_firc();
    if (ret == 0)
        ret = sosc_start();
    if (ret == 0)
        ret = spll_start(SPLL_MULT_HSRUN, 1UL, 2UL); /* /1: 112, /2: 56 */
    if (ret == 0) {
        SCG_HCCR = SCG_xCCR_FIRC_48MHZ;
        SMC_PMCTRL = (SMC_PMCTRL & ~(3UL << SMC_PMCTRL_RUNM_SHIFT)) |
                     SMC_PMCTRL_RUNM_HSRUN;
        ret = pmstat_wait(SMC_PMSTAT_HSRUN);
    }
    if (ret == 0) {
        SCG_HCCR = SCG_xCCR_SPLL_112MHZ;
        ret = sysclk_wait(SCG_CSR_SCS_SPLL);
    }
    if (ret != 0 && clock_run_firc() != 0)
        ret = -2;
    return ret;
}

/* Back from HSRUN to RUN at 80 MHz */
int s32k1xx_clock_run(void)
{
    /* s32k1xx_clock_80mhz() drops to RUN on the FIRC first */
    return s32k1xx_clock_80mhz();
}
#endif /* S32K1XX_CLOCK_80MHZ */

#ifdef S32K1XX_CLOCK_80MHZ
static int clock_err;
#endif
#ifdef S32K1XX_CODE_CACHE
static int cache_err;
#endif

static void clock_init(void)
{
    /* Initialize FIRC to 48 MHz */
    clock_init_firc();

    /* Configure Run mode clock control:
     * SCS = FIRC (3)
     * DIVCORE = /1 (48 MHz)
     * DIVBUS = /1 (48 MHz)
     * DIVSLOW = /2 (24 MHz for flash)
     */
    SCG_RCCR = SCG_xCCR_SCS_FIRC |
               (0UL << SCG_xCCR_DIVCORE_SHIFT) |
               (0UL << SCG_xCCR_DIVBUS_SHIFT) |
               (1UL << SCG_xCCR_DIVSLOW_SHIFT);

    /* Wait for clock switch */
    while ((SCG_CSR & SCG_CSR_SCS_MASK) != SCG_CSR_SCS_FIRC) {}

#ifdef S32K1XX_CLOCK_80MHZ
    /* On -1 wolfBoot carries on at 48 MHz on the FIRC. On -2 the clock is
     * unknown; wolfBoot carries on, since a reset would only repeat it. */
    clock_err = clock_init_spll();
#endif
}

/* ============== Code Cache ============== */

#ifdef S32K1XX_CODE_CACHE
/* The cache is write-through for Program Flash (region 0). Flash erase and
 * program commands bypass it, so it is invalidated after each sector erase
 * and once per hal_flash_write() call. */
/* Returns 0, or -1 when the invalidate does not finish. PCCCR must not be
 * written while a command runs: on the MCXE247 that stalls the code bus
 * (flash and SRAM_L) until reset. */
static int RAMFUNCTION cache_invalidate(void)
{
    int ret = 0;

    if (LMEM_PCCCR & LMEM_PCCCR_ENCACHE) {
        /* An earlier invalidate that timed out may still run */
        ret = reg_wait(&LMEM_PCCCR, LMEM_PCCCR_GO, 0U);
        if (ret == 0) {
            LMEM_PCCCR |= LMEM_PCCCR_INVW0 | LMEM_PCCCR_INVW1 |
                          LMEM_PCCCR_GO;
            ret = reg_wait(&LMEM_PCCCR, LMEM_PCCCR_GO, 0U);
        }
    }
    return ret;
}

/* Returns 0, or -1 with the cache left off when the invalidate does not
 * finish */
static int cache_enable(void)
{
    int ret;

    /* An earlier invalidate that timed out may still run */
    ret = reg_wait(&LMEM_PCCCR, LMEM_PCCCR_GO, 0U);
    if (ret == 0) {
        /* FlexNVM (region 2) must not be cached on MCXE247. A region can
         * only be demoted, until the next reset. */
        LMEM_PCCRMR &= ~LMEM_PCCRMR_R2_MASK;

        /* The tags are not cleared at reset: invalidate, then enable */
        LMEM_PCCCR = LMEM_PCCCR_INVW0 | LMEM_PCCCR_INVW1 | LMEM_PCCCR_GO;
        ret = reg_wait(&LMEM_PCCCR, LMEM_PCCCR_GO, 0U);
    }
    if (ret == 0)
        LMEM_PCCCR = LMEM_PCCCR_ENCACHE;
    DSB();
    ISB();
    return ret;
}

/* Leaves the cache on when its invalidate does not finish (see
 * cache_invalidate()) */
static void cache_disable(void)
{
    /* cache_invalidate() waits only while the cache is on: an invalidate
     * from cache_enable() that timed out may still run with it off */
    if (reg_wait(&LMEM_PCCCR, LMEM_PCCCR_GO, 0U) == 0 &&
            cache_invalidate() == 0) {
        LMEM_PCCCR = 0;
        DSB();
        ISB();
    }
}
#else
#define cache_invalidate() (0)
#endif /* S32K1XX_CODE_CACHE */

#ifdef S32K1XX_CODE_CACHE
int s32k1xx_code_cache_enable(void)
{
    if ((LMEM_PCCCR & LMEM_PCCCR_ENCACHE) != 0U)
        return 0;
    return cache_enable();
}
#endif

/* ============== UART Functions ============== */

#ifdef DEBUG_UART

#ifndef UART_BAUDRATE
#define UART_BAUDRATE 115200
#endif

void uart_init(void)
{
    uint32_t sbr;
    uint32_t osr = 16;  /* Oversampling ratio */
    uint32_t uart_clock = 48000000UL;  /* FIRC 48 MHz */

    /* Enable clock to TX and RX port(s)
     * Note: If TX and RX use different ports, both need clock enabled
     */
    DEBUG_UART_TX_PCC_PORT |= PCC_CGC;
#if !DEBUG_UART_SAME_PORT
    DEBUG_UART_RX_PCC_PORT |= PCC_CGC;
#endif

    /* Configure pins for selected LPUART */
    DEBUG_UART_RX_PCR = DEBUG_UART_RX_MUX;
    DEBUG_UART_TX_PCR = DEBUG_UART_TX_MUX;

    /* Enable clock to selected LPUART, source = FIRC (48 MHz) */
    PCC_LPUART = 0;  /* Disable before changing source */
    PCC_LPUART = PCC_PCS_FIRC | PCC_CGC;

    /* Calculate baud rate:
     * SBR = UART_CLK / (BAUD * OSR)
     */
    sbr = uart_clock / (UART_BAUDRATE * osr);

    /* Disable TX/RX before configuration */
    LPUART_CTRL = 0;

    /* Configure baud rate */
    LPUART_BAUD = ((osr - 1) << LPUART_BAUD_OSR_SHIFT) |
                  (sbr << LPUART_BAUD_SBR_SHIFT);

    /* Enable transmitter and receiver */
    LPUART_CTRL = LPUART_CTRL_TE | LPUART_CTRL_RE;
}

/* Transmit a single byte (raw, no conversion) - RAMFUNCTION for use during flash ops */
void RAMFUNCTION uart_tx(uint8_t byte)
{
    while (!(LPUART_STAT & LPUART_STAT_TDRE)) {}
    LPUART_DATA = byte;
    while (!(LPUART_STAT & LPUART_STAT_TC)) {}
}

/* Used for sending ASCII and CRLF conversions */
void uart_write(const char* buf, unsigned int sz)
{
    unsigned int i;
    for (i = 0; i < sz; i++) {
        /* Handle newline -> CRLF conversion */
        if (buf[i] == '\n') {
            uart_tx('\r');
        }
        uart_tx(buf[i]);
    }

    /* Wait for transmission complete */
    while (!(LPUART_STAT & LPUART_STAT_TC)) {}
}

/* Read a single character from UART (non-blocking) - RAMFUNCTION for use during flash ops
 * Returns: 1 if character read, 0 if no data available
 */
int RAMFUNCTION uart_read(char* c)
{
    uint32_t stat = LPUART_STAT;

    /* Clear any error flags first */
    if (stat & (LPUART_STAT_OR | LPUART_STAT_NF | LPUART_STAT_FE | LPUART_STAT_PF)) {
        LPUART_STAT = stat;  /* Write 1 to clear flags */
    }

    /* Check if data available - read even if there was an error */
    if (stat & LPUART_STAT_RDRF) {
        *c = (char)(LPUART_DATA & 0xFF);
        return 1;
    }

    return 0;  /* No data available */
}

#endif /* DEBUG_UART */

/* ============== Flash Functions ============== */

static void RAMFUNCTION flash_wait_complete(void)
{
    /* Wait for command complete */
    while (!(FTFC_FSTAT & FTFC_FSTAT_CCIF)) {}
}

static void RAMFUNCTION flash_clear_errors(void)
{
    /* Clear error flags by writing 1 */
    if (FTFC_FSTAT & (FTFC_FSTAT_ACCERR | FTFC_FSTAT_FPVIOL)) {
        FTFC_FSTAT = FTFC_FSTAT_ACCERR | FTFC_FSTAT_FPVIOL;
    }
}

static int RAMFUNCTION flash_program_phrase(uint32_t address, const uint8_t *data)
{
    int ret;

    /* Skip if phrase is all 0xFF (erased) */
    if (data[0] == 0xFF && data[1] == 0xFF && data[2] == 0xFF && data[3] == 0xFF &&
        data[4] == 0xFF && data[5] == 0xFF && data[6] == 0xFF && data[7] == 0xFF) {
        return 0;
    }

    /* Wait for previous command to complete */
    flash_wait_complete();
    flash_clear_errors();

    /* Set up Program Phrase command (0x07) */
    /* Programs 8 bytes at the specified address */
    FTFC_FCCOB0 = FTFC_CMD_PROGRAM_PHRASE;
    FTFC_FCCOB1 = (uint8_t)(address >> 16);
    FTFC_FCCOB2 = (uint8_t)(address >> 8);
    FTFC_FCCOB3 = (uint8_t)(address);

    /* Data bytes (big-endian order in FCCOB registers) */
    FTFC_FCCOB4 = data[3];
    FTFC_FCCOB5 = data[2];
    FTFC_FCCOB6 = data[1];
    FTFC_FCCOB7 = data[0];
    FTFC_FCCOB8 = data[7];
    FTFC_FCCOB9 = data[6];
    FTFC_FCCOBA = data[5];
    FTFC_FCCOBB = data[4];

    /* Launch command */
    DSB();
    ISB();
    FTFC_FSTAT = FTFC_FSTAT_CCIF;

    /* Wait for completion. hal_flash_write() invalidates the code cache
     * once, after its last phrase. */
    flash_wait_complete();
    ret = 0;

#ifdef WATCHDOG
    /* Refresh watchdog after flash operation */
    WDOG_CNT = WDOG_CNT_REFRESH;
#endif

    /* Check for errors */
    if (FTFC_FSTAT & (FTFC_FSTAT_ACCERR | FTFC_FSTAT_FPVIOL | FTFC_FSTAT_MGSTAT0)) {
        ret = -1;
    }

    return ret;
}

static int RAMFUNCTION flash_erase_sector_internal(uint32_t address)
{
    uint32_t primask;
    int ret;

    /* Wait for previous command to complete */
    flash_wait_complete();
    flash_clear_errors();

    /* Set up Erase Sector command (0x09) */
    FTFC_FCCOB0 = FTFC_CMD_ERASE_SECTOR;
    FTFC_FCCOB1 = (uint8_t)(address >> 16);
    FTFC_FCCOB2 = (uint8_t)(address >> 8);
    FTFC_FCCOB3 = (uint8_t)(address);

    /* Launch command */
    DSB();
    ISB();

    /* Disable interrupts during flash operation to prevent code fetch from flash */
    primask = __get_PRIMASK();
    __disable_irq();

    FTFC_FSTAT = FTFC_FSTAT_CCIF;

    /* Wait for completion */
    flash_wait_complete();
    ret = cache_invalidate();

    /* Re-enable interrupts */
    __set_PRIMASK(primask);

#ifdef WATCHDOG
    /* Refresh watchdog after potentially long flash operation */
    WDOG_CNT = WDOG_CNT_REFRESH;
#endif

    /* Check for errors */
    if (FTFC_FSTAT & (FTFC_FSTAT_ACCERR | FTFC_FSTAT_FPVIOL | FTFC_FSTAT_MGSTAT0)) {
        ret = -1;
    }

    return ret;
}

/* ============== HAL Interface Functions ============== */

void hal_init(void)
{
    /* Disable watchdog first - must be done early after reset */
    watchdog_disable();

    /* Initialize clocks */
    clock_init();

#ifdef S32K1XX_CODE_CACHE
    cache_err = cache_enable();
#endif

    /* Enable clock to flash controller */
    PCC_FTFC |= PCC_CGC;

#ifdef DEBUG_UART
    uart_init();

#ifdef __WOLFBOOT
#ifdef WOLFBOOT_REPRODUCIBLE_BUILD
    wolfBoot_printf("wolfBoot Version: %s\n", LIBWOLFBOOT_VERSION_STRING);
#else
    wolfBoot_printf("wolfBoot Version: %s (%s %s)\n",
        LIBWOLFBOOT_VERSION_STRING,__DATE__, __TIME__);
#endif
#ifdef S32K1XX_CLOCK_80MHZ
    if (clock_err == -2)
        wolfBoot_printf("SPLL failed, FIRC fallback failed: clock unknown\n");
    else if (clock_err != 0)
        wolfBoot_printf("SPLL failed (%d), running at 48 MHz\n", clock_err);
#endif
#ifdef S32K1XX_CODE_CACHE
    if (cache_err != 0)
        wolfBoot_printf("Code cache invalidate failed, cache off\n");
#endif
#endif
#endif

#ifdef WATCHDOG
    watchdog_enable(WATCHDOG_TIMEOUT_MS);
#endif
}

void hal_prepare_boot(void)
{
#ifdef DEBUG_UART
    /* Wait for any pending UART transmission to complete */
    while (!(LPUART_STAT & LPUART_STAT_TC)) {}

    /* Disable UART before jumping to application.
     * This gives the application a clean UART state to initialize from.
     * Without this, the application may have issues reinitializing the UART.
     */
    LPUART_CTRL = 0;
#endif

#ifdef S32K1XX_CODE_CACHE
    /* Leave the cache as it is after reset (disabled) for the application */
    cache_disable();
#endif

#ifdef WOLFBOOT_RESTORE_CLOCK
    /* Restore clock to SIRC (8 MHz) before booting application.
     * This gives the application a known clock state to start from.
     */
    clock_restore_sirc();
#ifdef S32K1XX_CLOCK_80MHZ
    clock_stop_spll();
#endif
#elif defined(S32K1XX_CLOCK_80MHZ)
    /* Return to the default FIRC 48 MHz RUN configuration and stop the
     * SPLL. If the clock does not switch, nothing more can be done here:
     * the SPLL stays on and the application starts on it. */
    (void)clock_run_firc();
#endif

    /* Re-enable watchdog before booting application.
     * The watchdog is enabled by default after reset, so the application
     * may expect it to be running. Use a generous timeout to give the
     * application time to reconfigure or disable the watchdog.
     */
#ifndef WOLFBOOT_DISABLE_WATCHDOG_ON_BOOT
    {
        /* Unlock watchdog */
        WDOG_CNT = WDOG_CNT_UNLOCK;
        while (!(WDOG_CS & WDOG_CS_ULK)) {}

        /* Enable watchdog with 65535 ticks at 128kHz LPO: ~512ms
         * without the prescaler, ~131 seconds with the 1:256 prescaler
         * (WDOG_CS_PRES). Application should either service or
         * reconfigure the watchdog. */
        WDOG_TOVAL = 0xFFFF;
        WDOG_CS = WDOG_CS_EN | WDOG_CS_UPDATE | WDOG_CS_CMD32EN |
                  WDOG_CS_CLK_LPO | WDOG_CS_PRES;

        /* Wait for reconfiguration to complete */
        while (!(WDOG_CS & WDOG_CS_RCS)) {}
    }
#endif
}

int RAMFUNCTION hal_flash_write(uint32_t address, const uint8_t *data, int len)
{
    int ret = 0, inv, i = 0;
    uint8_t phrase_buf[FLASH_PHRASE_SIZE];

    while (len > 0 && ret == 0) {
        if ((len < FLASH_PHRASE_SIZE) || (address & (FLASH_PHRASE_SIZE - 1))) {
            /* Handle unaligned start or partial phrase */
            uint32_t aligned_addr = address & ~(FLASH_PHRASE_SIZE - 1);
            uint32_t offset = address - aligned_addr;
            int bytes_to_copy = FLASH_PHRASE_SIZE - offset;
            if (bytes_to_copy > len)
                bytes_to_copy = len;

            memcpy(phrase_buf, (void*)aligned_addr, FLASH_PHRASE_SIZE);
            memcpy(phrase_buf + offset, data + i, bytes_to_copy);

            ret = flash_program_phrase(aligned_addr, phrase_buf);
            if (ret != 0)
                break;

            address += bytes_to_copy;
            i += bytes_to_copy;
            len -= bytes_to_copy;
        } else {
            /* Program full phrases */
            while (len >= FLASH_PHRASE_SIZE) {
                ret = flash_program_phrase(address, data + i);
                if (ret != 0)
                    break;
                address += FLASH_PHRASE_SIZE;
                i += FLASH_PHRASE_SIZE;
                len -= FLASH_PHRASE_SIZE;
            }
        }
    }
    /* One code cache invalidate for the whole write, also after a failed
     * phrase: the program commands bypass the cache. A partial phrase reads
     * flash first, but never one this call has already written. */
    inv = cache_invalidate();
    if (ret == 0)
        ret = inv;
    return ret;
}

int RAMFUNCTION hal_flash_erase(uint32_t address, int len)
{
    int ret;

    /* Align address to sector boundary */
    if (address % FLASH_SECTOR_SIZE) {
        address -= (address % FLASH_SECTOR_SIZE);
    }

    while (len > 0) {
        ret = flash_erase_sector_internal(address);
        if (ret != 0) {
            return ret;
        }

        address += FLASH_SECTOR_SIZE;
        len -= FLASH_SECTOR_SIZE;
    }

    return 0;
}

void RAMFUNCTION hal_flash_unlock(void)
{
    /* Ensure flash controller clock is enabled */
    PCC_FTFC |= PCC_CGC;

    /* Clear any pending errors */
    if (FTFC_FSTAT & (FTFC_FSTAT_ACCERR | FTFC_FSTAT_FPVIOL)) {
        FTFC_FSTAT = FTFC_FSTAT_ACCERR | FTFC_FSTAT_FPVIOL;
    }
}

void RAMFUNCTION hal_flash_lock(void)
{
    /* No explicit lock needed */
}

