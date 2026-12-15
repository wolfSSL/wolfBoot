/* xmc5200.c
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

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "image.h"
#include "printf.h"
#include <target.h>
#include "hal.h"
#include "hal/xmc5200.h"

#ifdef WOLFSSL_PSOC6_CRYPTO
#include "wolfssl/wolfcrypt/port/cypress/psoc6_crypto.h"
#endif

#include "cy_device_headers.h"
#include "cy_flash.h"
#include "cy_gpio.h"
#include "cy_sysclk.h"
#include "cy_sysint.h"
#include "cy_syslib.h"
#ifdef DEBUG_UART
#include "cy_scb_uart.h"
#endif
#ifdef XMC5200_TIMER
#include "cy_tcpwm_counter.h"
#endif

/* Start of the running image's vector table, from the linker script */
extern const uint32_t _start_text[];

#ifdef __WOLFBOOT
/* SRAM words not written since power-on have no valid ECC, and a 4-byte store
 * reads the rest of the 8-byte ECC word. Turn ECC checks off (RAM0_CTL0 bit 19,
 * cleared again by SystemInit()), then write all SRAM before the stack is used.
 * Must be naked: nothing may touch RAM before the loop. */
__attribute__((naked, used, noreturn))
void isr_reset(void)
{
    __asm__ volatile(
        ".syntax unified\n\t"
        "ldr r0, =%c0\n\t"
        "ldr r1, [r0]\n\t"
        "movs r2, #1\n\t"
        "lsls r2, r2, #19\n\t"
        "orrs r1, r2\n\t"
        "str r1, [r0]\n\t"
        "ldr r0, =_start_ecc_ram\n\t"
        "ldr r1, =_end_ecc_ram\n\t"
        "movs r2, #0\n\t"
        "movs r3, #0\n\t"
        "1:\n\t"
        "stmia r0!, {r2, r3}\n\t"
        "cmp r0, r1\n\t"
        "blo 1b\n\t"
        "ldr r0, =isr_reset_c\n\t"
        "bx r0\n\t"
        ".ltorg\n\t"
        : : "i" (CPUSS_BASE + offsetof(CPUSS_Type, RAM0_CTL0))
        );
}
#endif

/* The ROM reads the data to program from SRAM. The PDL requires a 32-byte
 * aligned source for either program size. */
static uint32_t xmc5200_page[XMC5200_FLASH_PAGE / sizeof(uint32_t)]
    __attribute__((aligned(32)));
static uint32_t xmc5200_word[XMC5200_FLASH_WORD / sizeof(uint32_t)]
    __attribute__((aligned(32)));

/* The ROM runs flash calls in its CM0+ IRQ0 and IRQ1 handlers. SystemInit()
 * copies those two vectors from the ROM into __ramVectors and enables them, so
 * the table has to be in RAM and VTOR has to point at it. */
void xmc5200_system_init(void)
{
    uint32_t i;

    for (i = 0; i < XMC5200_CM0P_VECTORS; i++) {
        __ramVectors[i] = (cy_israddress)(uintptr_t)_start_text[
            (i < 16U) ? i : 3U];
    }
    SCB->VTOR = (uint32_t)(uintptr_t)__ramVectors;
    __DSB();

    /* Also enables SRAM ECC checks and stops the watchdog */
    SystemInit();

    /* An erase or program cut short by a reset leaves words with bad ECC.
     * Return their data instead of a bus fault: wolfBoot reads the trailers of
     * interrupted updates, and verifies every image before starting it. */
    FLASHC->FLASH_CTL |= FLASHC_V2_FLASH_CTL_MAIN_ERR_SILENT_Msk;
}

#ifdef DEBUG_UART
/* Assume ready so non-wolfBoot builds that init the UART elsewhere still emit;
 * uart_init() below clears it when the SCB init fails */
static int xmc5200_uart_ready = 1;

/* Bound the TX polls so a disabled or non-draining FIFO cannot stall the boot */
#ifndef XMC5200_UART_SPIN_MAX
#define XMC5200_UART_SPIN_MAX 10000000UL
#endif

static void xmc5200_uart_putc(char c)
{
    unsigned long spin;

    if (xmc5200_uart_ready == 0)
        return;
    for (spin = 0; spin < XMC5200_UART_SPIN_MAX; spin++) {
        if (Cy_SCB_UART_Put(XMC5200_UART_SCB, (uint32_t)(uint8_t)c) != 0UL)
            return;
    }
    /* A FIFO that stopped draining costs the spin bound once, not per char */
    xmc5200_uart_ready = 0;
}

void uart_write(const char* buf, unsigned int sz)
{
    unsigned int i;

    for (i = 0; i < sz; i++) {
        if (buf[i] == '\n') {
            xmc5200_uart_putc('\r');
        }
        xmc5200_uart_putc(buf[i]);
    }
}

#ifdef __WOLFBOOT
static const cy_stc_scb_uart_config_t xmc5200_uart_cfg = {
    .uartMode           = CY_SCB_UART_STANDARD,
    .oversample         = XMC5200_UART_OVERSAMPLE,
    .dataWidth          = 8UL,
    .parity             = CY_SCB_UART_PARITY_NONE,
    .stopBits           = CY_SCB_UART_STOP_BITS_1,
    .breakWidth         = 11UL,
    .ctsPolarity        = CY_SCB_UART_ACTIVE_LOW,
    .rtsPolarity        = CY_SCB_UART_ACTIVE_LOW,
};

void uart_init(void)
{
    Cy_GPIO_Pin_FastInit(XMC5200_UART_PORT, XMC5200_UART_TX_PIN,
        CY_GPIO_DM_STRONG_IN_OFF, 1UL, XMC5200_UART_TX_MUX);
    Cy_GPIO_Pin_FastInit(XMC5200_UART_PORT, XMC5200_UART_RX_PIN,
        CY_GPIO_DM_HIGHZ, 1UL, XMC5200_UART_RX_MUX);

    if ((Cy_SysClk_PeriphAssignDivider(XMC5200_UART_PCLK,
            CY_SYSCLK_DIV_24_5_BIT, XMC5200_UART_DIV_NUM) ==
            CY_SYSCLK_SUCCESS) &&
        (Cy_SysClk_PeriphSetFracDivider(CY_SYSCLK_DIV_24_5_BIT,
            XMC5200_UART_DIV_NUM, XMC5200_UART_DIV_INT,
            XMC5200_UART_DIV_FRAC) == CY_SYSCLK_SUCCESS) &&
        (Cy_SysClk_PeriphEnableDivider(CY_SYSCLK_DIV_24_5_BIT,
            XMC5200_UART_DIV_NUM) == CY_SYSCLK_SUCCESS) &&
        (Cy_SCB_UART_Init(XMC5200_UART_SCB, &xmc5200_uart_cfg, NULL) ==
            CY_SCB_UART_SUCCESS)) {
        Cy_SCB_UART_Enable(XMC5200_UART_SCB);
        xmc5200_uart_ready = 1;
    }
    else {
        xmc5200_uart_ready = 0;
    }
}

static void xmc5200_uart_flush(void)
{
    unsigned long spin;

    if (xmc5200_uart_ready == 0)
        return;
    for (spin = 0; spin < XMC5200_UART_SPIN_MAX; spin++) {
        if (Cy_SCB_UART_IsTxComplete(XMC5200_UART_SCB))
            return;
    }
}
#endif /* __WOLFBOOT */
#endif /* DEBUG_UART */

#ifdef XMC5200_TIMER
static const cy_stc_tcpwm_counter_config_t xmc5200_timer_cfg = {
    .period             = 0xFFFFFFFFUL,
    .clockPrescaler     = CY_TCPWM_COUNTER_PRESCALER_DIVBY_1,
    .runMode            = CY_TCPWM_COUNTER_CONTINUOUS,
    .countDirection     = CY_TCPWM_COUNTER_COUNT_UP,
    .compareOrCapture   = CY_TCPWM_COUNTER_MODE_CAPTURE,
    .interruptSources   = CY_TCPWM_INT_NONE,
    .captureInputMode   = CY_TCPWM_INPUT_LEVEL,
    .captureInput       = CY_TCPWM_INPUT_0,
    .reloadInputMode    = CY_TCPWM_INPUT_LEVEL,
    .reloadInput        = CY_TCPWM_INPUT_0,
    .startInputMode     = CY_TCPWM_INPUT_LEVEL,
    .startInput         = CY_TCPWM_INPUT_0,
    .stopInputMode      = CY_TCPWM_INPUT_LEVEL,
    .stopInput          = CY_TCPWM_INPUT_0,
    .countInputMode     = CY_TCPWM_INPUT_LEVEL,
    .countInput         = CY_TCPWM_INPUT_1,
};

/* Extends the 32-bit counter in software across wraps */
uint64_t hal_get_timer_us(void)
{
    static int started;
    static uint32_t last;
    static uint32_t high;
    uint32_t now;

    /* started: 0 untried, 1 running, -1 init failed (do not read the counter) */
    if (started == 0) {
        (void)Cy_SysClk_PeriphAssignDivider(XMC5200_TIMER_PCLK,
            CY_SYSCLK_DIV_16_BIT, XMC5200_TIMER_DIV_NUM);
        (void)Cy_SysClk_PeriphSetDivider(CY_SYSCLK_DIV_16_BIT,
            XMC5200_TIMER_DIV_NUM, XMC5200_TIMER_DIV);
        (void)Cy_SysClk_PeriphEnableDivider(CY_SYSCLK_DIV_16_BIT,
            XMC5200_TIMER_DIV_NUM);
        if (Cy_TCPWM_Counter_Init(XMC5200_TIMER_TCPWM, XMC5200_TIMER_CNT,
                &xmc5200_timer_cfg) == CY_TCPWM_SUCCESS) {
            Cy_TCPWM_Counter_Enable(XMC5200_TIMER_TCPWM, XMC5200_TIMER_CNT);
            Cy_TCPWM_TriggerStart_Single(XMC5200_TIMER_TCPWM,
                XMC5200_TIMER_CNT);
            started = 1;
        }
        else {
            started = -1;
        }
    }
    if (started != 1)
        return 0;
    now = Cy_TCPWM_Counter_GetCounter(XMC5200_TIMER_TCPWM, XMC5200_TIMER_CNT);
    if (now < last) {
        high++;
    }
    last = now;
    return ((uint64_t)high << 32) | now;
}
#endif /* XMC5200_TIMER */

#ifdef __WOLFBOOT
/* IMO 8 MHz * 40 / 1 / 2 = 160 MHz */
static const cy_stc_pll_manual_config_t xmc5200_pll_cfg = {
    .feedbackDiv  = 40,
    .referenceDiv = 1,
    .outputDiv    = 2,
    .lfMode       = false,
    .outputMode   = CY_SYSCLK_FLLPLL_OUTPUT_AUTO,
};

/* Stays on the IMO through the PLL's bypass until the PLL locks. On failure
 * the clocks stay at 8 MHz: the boot is slow but still works. */
static int xmc5200_clock_init(void)
{
    int ret = -1;

    Cy_SysLib_SetWaitStates(false, XMC5200_HF0_MHZ);

    (void)Cy_SysClk_ClkFastSetDivider(0U);
    (void)Cy_SysClk_ClkPeriSetDivider(1U);
    (void)Cy_SysClk_ClkSlowSetDivider(0U);

    (void)Cy_SysClk_ClkPathSetSource(1U, CY_SYSCLK_CLKPATH_IN_IMO);
    (void)Cy_SysClk_ClkHfSetDivider(0U, CY_SYSCLK_CLKHF_NO_DIVIDE);
    (void)Cy_SysClk_ClkHfSetSource(0U, CY_SYSCLK_CLKHF_IN_CLKPATH1);

    if ((Cy_SysClk_PllManualConfigure(1U, &xmc5200_pll_cfg) ==
            CY_SYSCLK_SUCCESS) &&
        (Cy_SysClk_PllEnable(1U, 10000U) == CY_SYSCLK_SUCCESS)) {
        ret = 0;
    }
    SystemCoreClockUpdate();
    return ret;
}

void hal_init(void)
{
    int ret;

    xmc5200_system_init();
    ret = xmc5200_clock_init();
#ifdef DEBUG_UART
    uart_init();
#endif
    if (ret != 0) {
        wolfBoot_printf("hal_init: PLL did not lock\n");
    }
#ifdef WOLFSSL_PSOC6_CRYPTO
    psoc6_crypto_port_init();
#endif
}

void hal_prepare_boot(void)
{
#ifdef DEBUG_UART
    xmc5200_uart_flush();
#endif
    /* Enabled for the ROM's flash calls by SystemInit() */
    NVIC_DisableIRQ(NvicMux0_IRQn);
    NVIC_DisableIRQ(NvicMux1_IRQn);
}
#endif /* __WOLFBOOT */

int RAMFUNCTION xmc5200_flash_range_ok(uint32_t address, uint32_t len)
{
    return (len > 0U) && (address >= XMC5200_FLASH_BASE) &&
           (len <= XMC5200_FLASH_SIZE) &&
           ((address - XMC5200_FLASH_BASE) <= (XMC5200_FLASH_SIZE - len));
}

static uint32_t RAMFUNCTION xmc5200_sector_size(uint32_t address)
{
    return ((address - XMC5200_FLASH_BASE) < XMC5200_FLASH_LG_SIZE) ?
        XMC5200_FLASH_LG_SECTOR : XMC5200_FLASH_SM_SECTOR;
}

static int RAMFUNCTION xmc5200_program(uint32_t address, const uint32_t *src,
    cy_en_flash_programrow_datasize_t size)
{
    cy_stc_flash_programrow_config_t cfg;

    cfg.destAddr = (const uint32_t *)(uintptr_t)address;
    cfg.dataAddr = src;
    cfg.blocking = CY_FLASH_PROGRAMROW_BLOCKING;
    cfg.skipBC   = CY_FLASH_PROGRAMROW_SKIP_BLANK_CHECK;
    cfg.dataSize = size;
    cfg.dataLoc  = CY_FLASH_PROGRAMROW_DATA_LOCATION_SRAM;
    cfg.intrMask = CY_FLASH_PROGRAMROW_NOT_SET_INTR_MASK;

    /* wolfBoot checks for negative errors; PDL status codes are positive */
    return (Cy_Flash_Program(&cfg, CY_FLASH_DRIVER_BLOCKING) ==
        CY_FLASH_DRV_SUCCESS) ? 0 : -1;
}

/* Program the words of the page buffer that differ from flash. They must be
 * blank, because their ECC can be written only once. For the same reason the
 * 32-byte program is only used when it has data for all four words. */
static int RAMFUNCTION xmc5200_write_page(uint32_t page)
{
    const uint32_t *cur = (const uint32_t *)XMC5200_FLASH_PTR(page);
    const uint32_t step = XMC5200_FLASH_WORD / sizeof(uint32_t);
    const uint32_t count = XMC5200_FLASH_PAGE / sizeof(uint32_t);
    uint32_t changed = 0;
    uint32_t i;
    int ret = 0;

    for (i = 0; i < count; i += step) {
        if ((cur[i] == xmc5200_page[i]) &&
                (cur[i + 1U] == xmc5200_page[i + 1U])) {
            continue;
        }
        if ((cur[i] != XMC5200_FLASH_ERASED) ||
                (cur[i + 1U] != XMC5200_FLASH_ERASED)) {
            return -1;
        }
        changed += step;
    }
    if (changed == count) {
        return xmc5200_program(page, xmc5200_page,
            CY_FLASH_PROGRAMROW_DATA_SIZE_256BIT);
    }
    for (i = 0; (i < count) && (ret == 0); i += step) {
        if ((cur[i] == xmc5200_page[i]) &&
                (cur[i + 1U] == xmc5200_page[i + 1U])) {
            continue;
        }
        xmc5200_word[0] = xmc5200_page[i];
        xmc5200_word[1] = xmc5200_page[i + 1U];
        ret = xmc5200_program(page + (i * sizeof(uint32_t)), xmc5200_word,
            CY_FLASH_PROGRAMROW_DATA_SIZE_64BIT);
    }
    return ret;
}

int RAMFUNCTION hal_flash_write(uint32_t address, const uint8_t *data, int len)
{
    uint32_t page;
    uint32_t offset;
    uint32_t chunk;
    int ret = 0;

    if ((data == NULL) || (len <= 0) ||
            !xmc5200_flash_range_ok(address, (uint32_t)len)) {
        return -1;
    }

    while ((len > 0) && (ret == 0)) {
        offset = address % XMC5200_FLASH_PAGE;
        page = address - offset;
        chunk = XMC5200_FLASH_PAGE - offset;
        if (chunk > (uint32_t)len) {
            chunk = (uint32_t)len;
        }
        memcpy(xmc5200_page, XMC5200_FLASH_PTR(page), XMC5200_FLASH_PAGE);
        memcpy((uint8_t *)xmc5200_page + offset, data, chunk);
        ret = xmc5200_write_page(page);
        address += chunk;
        data += chunk;
        len -= (int)chunk;
    }
    Cy_SysLib_ClearFlashCacheAndBuffer();

    return ret;
}

int RAMFUNCTION hal_flash_erase(uint32_t address, int len)
{
    uint32_t sector;
    int ret = 0;

    if ((len <= 0) || !xmc5200_flash_range_ok(address, (uint32_t)len) ||
            ((address % xmc5200_sector_size(address)) != 0U)) {
        return -1;
    }

    while ((len > 0) && (ret == 0)) {
        sector = xmc5200_sector_size(address);
        if (Cy_Flash_EraseSector(address) != CY_FLASH_DRV_SUCCESS) {
            ret = -1;
        }
        address += sector;
        len -= (int)sector;
    }
    Cy_SysLib_ClearFlashCacheAndBuffer();

    return ret;
}

void RAMFUNCTION hal_flash_unlock(void)
{
    Cy_Flashc_MainWriteEnable();
}

void RAMFUNCTION hal_flash_lock(void)
{
    Cy_Flashc_MainWriteDisable();
}

/* With RAM_CODE, wolfBoot links the RAM copy from src/boot_arm.c */
#if !defined(RAM_CODE) || !defined(__WOLFBOOT)
void arch_reboot(void)
{
    NVIC_SystemReset();
}
#endif
