/* wolfHAL_board.h
 *
 * Infineon XMC4700 Relax Kit wolfHAL board header. Provides the
 * WHAL_CFG_XMC4_X_DEV initializer macros that the upstream chip drivers use
 * to instantiate the whal_Xmc4_X_Dev singletons, plus the BOARD_X_DEV
 * handles that hal/wolfhal.c and wolfHAL_board.c pass into the wolfHAL API.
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

#include <wolfHAL/wolfHAL.h>
#include <wolfHAL/platform/infineon/xmc4700.h>

/* XMC4700 Relax Kit: 12 MHz crystal, fCPU = fPERIPH = 144 MHz */
#define BOARD_OSC_HZ 12000000
#define BOARD_CPU_HZ 144000000

enum {
    BOARD_LED_PIN,
    BOARD_UART_TX_PIN,
    BOARD_UART_RX_PIN,
    BOARD_PIN_COUNT,
};

extern const whal_Gpio  whal_Xmc4_Gpio_Dev;
extern const whal_Flash whal_Xmc4_Flash_Dev;
extern const whal_Uart  whal_Xmc4_Uart_Dev;

#define BOARD_GPIO_DEV   WHAL_INTERNAL_DEV
#define BOARD_UART_DEV   WHAL_INTERNAL_DEV
#define BOARD_FLASH_DEV  WHAL_INTERNAL_DEV

#define WHAL_CFG_XMC4_GPIO_DEV { \
    .base = WHAL_XMC4700_GPIO_BASE, \
    .cfg = (void *)&(const whal_Xmc4_Gpio_Cfg){ \
        .pinCfg = (const whal_Xmc4_Gpio_PinCfg[BOARD_PIN_COUNT]){ \
            /* LED1 on P5.9, active high */ \
            [BOARD_LED_PIN] = WHAL_XMC4_GPIO_PIN(5, 9, \
                WHAL_XMC4_GPIO_MODE_OUTPUT, 0, \
                WHAL_XMC4_GPIO_STRENGTH_MEDIUM), \
            /* USIC0 CH0 to the J-Link virtual COM port: */ \
            /* TX P1.5 (ALT2 U0C0.DOUT0), RX P1.4 (U0C0.DX0B) */ \
            [BOARD_UART_TX_PIN] = WHAL_XMC4_GPIO_PIN(1, 5, \
                WHAL_XMC4_GPIO_MODE_ALT(2), 1, \
                WHAL_XMC4_GPIO_STRENGTH_STRONG_SOFT), \
            [BOARD_UART_RX_PIN] = WHAL_XMC4_GPIO_PIN(1, 4, \
                WHAL_XMC4_GPIO_MODE_INPUT_PULLUP, 0, 0), \
        }, \
        .pinCount = BOARD_PIN_COUNT, \
    }, \
}

/* Places the flash erase/program routine in RAM; the linker script must put
 * .ramfunc there. */
#define WHAL_CFG_XMC4_FLASH_RAMFUNC \
    __attribute__((section(".ramfunc"), noinline))

#define WHAL_CFG_XMC4_FLASH_DEV { \
    .base = WHAL_XMC4700_FLASH_BASE, \
    .cfg = (void *)&(const whal_Xmc4_Flash_Cfg){ \
        .startAddr = WHAL_XMC4700_FLASH_BASE, \
        .size      = WHAL_XMC4700_FLASH_SIZE, \
    }, \
}

#define WHAL_CFG_XMC4_UART_DEV { \
    .base = WHAL_XMC4700_USIC0_CH0_BASE, \
    .cfg = (void *)&(const whal_Xmc4_Uart_Cfg){ \
        .clockHz = BOARD_CPU_HZ, \
        .baud    = 115200, \
        .rxSel   = WHAL_XMC4_UART_DX0B, \
        .timeout = NULL, \
    }, \
}

#endif /* WOLFHAL_BOARD_H */
