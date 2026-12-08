/* wolfHAL_board.h
 *
 * ROHM EVK_BD71805MWV (NXP i.MX 6SoloLite) board configuration for the
 * wolfHAL drivers: i.MX UART console on UART1. hal/imx6sl.c keeps the rest
 * of the HAL and sets the UART clock and pads before whal_Uart_Init().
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
#include <wolfHAL/platform/nxp/imx6sl.h>
#include <wolfHAL/uart/imx_uart.h>

/* UART module clock: pll3_80m / 1 (hal/imx6sl.c), divided by 2 in UFCR. */
#define IMX6SL_UART_MODULE_HZ   80000000UL
#define IMX6SL_UART_REF_HZ      (IMX6SL_UART_MODULE_HZ / 2)

#ifndef DEBUG_UART_BAUD
    #define DEBUG_UART_BAUD     115200
#endif

/* Devices (wolfHAL_board.c), used by hal/wolfhal.c */
extern whal_Uart g_wbUart;

#define BOARD_UART_DEV      (&g_wbUart)

#endif /* WOLFHAL_BOARD_H */
