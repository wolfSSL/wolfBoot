/* mps3_an536.c
 *
 * Arm MPS3 with the AN536 FPGA image (Cortex-R52), as modeled by QEMU
 * (-M mps3-an536). DDR stands in for flash.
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
#include "printf.h"
#include "wolfboot/wolfboot.h"

/* CMSDK APB UART private to CPU 0 */
#define UART0_BASE      0xE7C00000UL
#define UART0_DATA      (*(volatile uint32_t *)(UART0_BASE + 0x00))
#define UART0_STATE     (*(volatile uint32_t *)(UART0_BASE + 0x04))
#define UART0_CTRL      (*(volatile uint32_t *)(UART0_BASE + 0x08))
#define UART0_BAUDDIV   (*(volatile uint32_t *)(UART0_BASE + 0x10))
#define UART_STATE_TXFULL   (1 << 0)
#define UART_CTRL_TX_EN     (1 << 0)

#define UART_CLOCK_HZ   50000000UL
#define UART_BAUD       115200UL

#define FLASH_ERASED    0xFF

extern void armv8r_handoff(uint32_t entry);

#if defined(DEBUG_UART) || !defined(__WOLFBOOT)
void uart_init(void)
{
    UART0_BAUDDIV = UART_CLOCK_HZ / UART_BAUD;
    UART0_CTRL = UART_CTRL_TX_EN;
}

void uart_write(const char *buf, unsigned int sz)
{
    unsigned int i;

    for (i = 0; i < sz; i++) {
        while ((UART0_STATE & UART_STATE_TXFULL) != 0)
            ;
        UART0_DATA = (uint32_t)buf[i];
    }
}
#endif

void hal_init(void)
{
#if defined(DEBUG_UART) && defined(__WOLFBOOT)
    uart_init();
#endif
}

void hal_prepare_boot(void)
{
}

int hal_flash_write(uint32_t address, const uint8_t *data, int len)
{
    memcpy((void *)address, data, (size_t)len);
    return 0;
}

int hal_flash_erase(uint32_t address, int len)
{
    memset((void *)address, FLASH_ERASED, (size_t)len);
    return 0;
}

void hal_flash_unlock(void)
{
}

void hal_flash_lock(void)
{
}

/* A QEMU system reset reloads the images given on the command line and would
 * undo an update, so restart wolfBoot in place. */
void arch_reboot(void)
{
    armv8r_handoff(ARCH_FLASH_OFFSET);
}
