/* wolfHAL_board.c
 *
 * ROHM EVK_BD71805MWV (NXP i.MX 6SoloLite) wolfHAL devices.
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
#include "hal.h"
#include "wolfHAL_board.h"

uint64_t hal_get_timer_us(void);

/* wolfHAL timeout tick: GPT in us. Wraps after ~71 min, which the
 * unsigned tick difference absorbs. */
static uint32_t imx6sl_tick_us(void)
{
    return (uint32_t)hal_get_timer_us();
}

#define IMX6SL_UART_TIMEOUT_US 100000U

static whal_Timeout imx6sl_uart_timeout = {
    IMX6SL_UART_TIMEOUT_US, 0, imx6sl_tick_us
};

/* Console: UART1, 8N1 at DEBUG_UART_BAUD from the 40 MHz reference. */
whal_Uart g_wbUart = {
    .base = WHAL_IMX6SL_UART1_BASE,
    .cfg = &(whal_Imx_Uart_Cfg) {
        .rfdiv = WHAL_IMX_UART_RFDIV_2,
        .ubir = WHAL_IMX_UART_UBIR,
        .ubmr = WHAL_IMX_UART_UBMR(IMX6SL_UART_REF_HZ, DEBUG_UART_BAUD),
        .format = WHAL_IMX_UART_FORMAT_8N1,
        .timeout = &imx6sl_uart_timeout,
    },
};
