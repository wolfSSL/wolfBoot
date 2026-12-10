/* wolfHAL_board.h
 *
 * wolfHAL board configuration for the WIZnet W5100S-EVB-Pico and the
 * Raspberry Pi Pico (RP2040, 12 MHz crystal, 2 MB QSPI flash).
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

#ifndef WOLFHAL_BOARD_H
#define WOLFHAL_BOARD_H

#include <stdint.h>
#include <stddef.h>
#include <wolfHAL/wolfHAL.h>
#include <wolfHAL/platform/raspberrypi/rp2040.h>

/* clk_sys in MHz: 12 runs from the crystal, 63..133 from PLL_SYS. */
#ifndef RP2040_SYS_MHZ
#define RP2040_SYS_MHZ 125
#endif
#if (RP2040_SYS_MHZ != 12) && ((RP2040_SYS_MHZ < 63) || (RP2040_SYS_MHZ > 133))
#error "RP2040_SYS_MHZ must be 12 or 63..133 (PLL VCO range 750..1600 MHz)"
#endif
#if defined(RP2040_XIP_QUAD) && ((RP2040_XIP_QUAD < 2) || \
    (RP2040_XIP_QUAD > 65534) || ((RP2040_XIP_QUAD) & 1))
#error "RP2040_XIP_QUAD must be an even clk_sys divider from 2 to 65534"
#endif

#define BOARD_XOSC_HZ   12000000UL
#define BOARD_SYS_HZ    ((uint32_t)RP2040_SYS_MHZ * 1000000UL)

#ifndef RP2040_UART_BAUD
#define RP2040_UART_BAUD    115200UL
#endif
#ifndef RP2040_UART_TX_PIN
#define RP2040_UART_TX_PIN  0
#endif
#ifndef RP2040_UART_RX_PIN
#define RP2040_UART_RX_PIN  1
#endif

extern whal_Uart g_wbUart;

enum {
    LED_PIN,
    UART_TX_PIN,
    UART_RX_PIN,
    PIN_COUNT,
};

#define BOARD_LED_PIN LED_PIN

#define BOARD_GPIO_DEV     WHAL_INTERNAL_DEV
#define BOARD_UART_DEV     (&g_wbUart)
#define BOARD_FLASH_DEV    ((whal_Flash *)&whal_Rp2040_Flash_Dev)
#define BOARD_WATCHDOG_DEV WHAL_INTERNAL_DEV

#define WHAL_CFG_RP2040_GPIO_DEV { \
    .base = WHAL_RP2040_GPIO_BASE, \
    .cfg = (void *)&(const whal_Rp2040_Gpio_Cfg){ \
        .pinCfg = (const whal_Rp2040_Gpio_PinCfg[PIN_COUNT]){ \
            /* User LED on GP25, active high */ \
            [LED_PIN] = WHAL_RP2040_GPIO_PIN(25, WHAL_RP2040_GPIO_FUNC_SIO, \
                WHAL_RP2040_GPIO_DIR_OUT, WHAL_RP2040_GPIO_PULL_NONE, 0), \
            [UART_TX_PIN] = WHAL_RP2040_GPIO_PIN(RP2040_UART_TX_PIN, \
                WHAL_RP2040_GPIO_FUNC_UART, 0, WHAL_RP2040_GPIO_PULL_NONE, 0), \
            [UART_RX_PIN] = WHAL_RP2040_GPIO_PIN(RP2040_UART_RX_PIN, \
                WHAL_RP2040_GPIO_FUNC_UART, 0, WHAL_RP2040_GPIO_PULL_UP, 0), \
        }, \
        .pinCount = PIN_COUNT, \
    }, \
}

#define WHAL_CFG_RP2040_FLASH_DEV { \
    /* .driver: direct API mapping */ \
    .cfg    = (void *)&(const whal_Rp2040_Flash_Cfg){ \
        .startAddr = 0x10000000, \
        .size      = 0x200000, \
    }, \
}

/* Boot guard: long enough for the slowest verify (about 0.2 s for ECC256)
 * and for a 64 KB block erase, which wolfBoot does between feeds. */
#define WHAL_CFG_RP2040_WATCHDOG_DEV { \
    .base = WHAL_RP2040_WATCHDOG_BASE, \
    .cfg  = (void *)&(const whal_Rp2040_Watchdog_Cfg){ \
        .timeoutUs = WHAL_RP2040_WATCHDOG_MAX_US, \
        .pauseDbg  = 1, \
    }, \
}

/* 1 MHz count of the RP2040 TIMER, which also drives the wolfHAL timeouts. */
uint32_t board_timer_us(void);

/* Hand over to the boot ROM USB mass-storage loader. Does not return. */
void board_reset_to_usb_boot(void);

#endif /* WOLFHAL_BOARD_H */
