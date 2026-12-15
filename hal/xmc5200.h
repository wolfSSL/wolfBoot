/* xmc5200.h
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


#ifndef WOLFBOOT_HAL_XMC5200_H
#define WOLFBOOT_HAL_XMC5200_H

#include <stdint.h>

/* PLL 160 MHz: CM4 at 160 MHz, peripherals and CM0+ at 80 MHz */
#define XMC5200_HF0_MHZ         160UL
#define XMC5200_CLK_PERI_HZ     80000000UL

/* Code flash: 30 sectors of 32 KB, then 16 of 8 KB */
#define XMC5200_FLASH_BASE      0x10000000UL
#define XMC5200_FLASH_LG_SIZE   0x000F0000UL
#define XMC5200_FLASH_SIZE      0x00110000UL
#define XMC5200_FLASH_LG_SECTOR 0x8000UL
#define XMC5200_FLASH_SM_SECTOR 0x2000UL

/* Flash ECC covers 8 bytes, which can be programmed once per erase. The ROM
 * also programs 32 bytes in one operation. */
#define XMC5200_FLASH_WORD      8U
#define XMC5200_FLASH_PAGE      32U
#define XMC5200_FLASH_ERASED    0xFFFFFFFFUL

/* CM0+ vector table: 16 system exceptions + 32 interrupts */
#define XMC5200_CM0P_VECTORS    48U

#define XMC5200_UART_BAUD       115200U
#define XMC5200_UART_OVERSAMPLE 16U
/* 24.5-bit fractional divider: (int + 1) + frac / 32 */
#define XMC5200_UART_DIV_X32 \
    ((((XMC5200_CLK_PERI_HZ) * 32UL) + \
      (((XMC5200_UART_BAUD) * (XMC5200_UART_OVERSAMPLE)) / 2UL)) / \
     ((XMC5200_UART_BAUD) * (XMC5200_UART_OVERSAMPLE)))
#define XMC5200_UART_DIV_INT    ((XMC5200_UART_DIV_X32 / 32UL) - 1UL)
#define XMC5200_UART_DIV_FRAC   (XMC5200_UART_DIV_X32 % 32UL)
#define XMC5200_UART_DIV_NUM    0U

/* wolfBoot times its boot steps; the test app times wolfCrypt */
#ifdef __WOLFBOOT
    #ifdef BOOT_BENCHMARK
        #define XMC5200_TIMER
    #endif
#elif defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
    #define XMC5200_TIMER
#endif

/* TCPWM0 group 2 counter 0, 32 bits wide */
#define XMC5200_TIMER_HZ        1000000UL
#define XMC5200_TIMER_DIV       ((XMC5200_CLK_PERI_HZ / XMC5200_TIMER_HZ) - 1UL)
#define XMC5200_TIMER_DIV_NUM   0U
#define XMC5200_TIMER_TCPWM     TCPWM0
#define XMC5200_TIMER_CNT       512U
#define XMC5200_TIMER_PCLK      PCLK_TCPWM0_CLOCKS512

/* KIT_XMC52_EVK: KitProg3 USB-UART and user LED */
#define XMC5200_UART_SCB        SCB0
#define XMC5200_UART_PCLK       PCLK_SCB0_CLOCK
#define XMC5200_UART_PORT       GPIO_PRT0
#define XMC5200_UART_RX_PIN     0U
#define XMC5200_UART_TX_PIN     1U
#define XMC5200_UART_RX_MUX     P0_0_SCB0_UART_RX
#define XMC5200_UART_TX_MUX     P0_1_SCB0_UART_TX
#define XMC5200_LED_PORT        GPIO_PRT19
#define XMC5200_LED_PIN         0U
#define XMC5200_LED_ON          0U
#define XMC5200_LED_OFF         1U

/* Host unit tests point flash reads at a model */
#ifndef XMC5200_FLASH_PTR
#define XMC5200_FLASH_PTR(a) ((const void *)(uintptr_t)(a))
#endif

void xmc5200_system_init(void);
int xmc5200_flash_range_ok(uint32_t address, uint32_t len);

#endif /* WOLFBOOT_HAL_XMC5200_H */
