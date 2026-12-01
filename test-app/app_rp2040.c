/* app_rp2040.c
 *
 * Test bare-metal application for the Raspberry Pi RP2040.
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
#include "wolfboot/wolfboot.h"
#include "target.h"
#include "wolfHAL_board.h"

#define AIRCR           (*(volatile uint32_t *)0xE000ED0CUL)
#define AIRCR_RESET     0x05FA0004UL

static void uart_putc(char c)
{
    if (c == '\n')
        (void)whal_Uart_Send(BOARD_UART_DEV, "\r", 1);
    (void)whal_Uart_Send(BOARD_UART_DEV, &c, 1);
}

static void uart_print(const char *s)
{
    while (*s != 0)
        uart_putc(*s++);
}

static void uart_print_u32(uint32_t v)
{
    char tmp[10];
    int t = 0;

    do {
        tmp[t++] = (char)('0' + (v % 10U));
        v /= 10U;
    } while (v > 0U);
    while (t > 0)
        uart_putc(tmp[--t]);
}

/* Waits up to the board UART timeout for a key. */
static int uart_getc(void)
{
    uint8_t c;

    if (whal_Uart_Recv(BOARD_UART_DEV, &c, 1) != WHAL_SUCCESS)
        return -1;
    return (int)c;
}

static void system_reset(void)
{
    AIRCR = AIRCR_RESET;
    while (1)
        ;
}

void main(void)
{
    uint32_t version;
    uint32_t half_period_us;
    uint32_t last;
    uint32_t now;
    size_t led = 0;
    int c;

    hal_init();

    version = wolfBoot_current_firmware_version();
    uart_print("TEST APP\n");
    uart_print("App version: ");
    uart_print_u32(version);
    uart_print("\n");

    /* An updated image confirms itself; left unconfirmed, wolfBoot rolls
     * back to the previous one on the next reset. */
    if (version >= 2U) {
        wolfBoot_success();
        uart_print("update OK -- success confirmed\n");
        half_period_us = 100000U;
    }
    else {
        half_period_us = 500000U;
    }
    uart_print("keys: u = trigger update, r = reset, b = USB BOOTSEL\n");

    last = board_timer_us();
    while (1) {
        now = board_timer_us();
        if ((now - last) >= half_period_us) {
            last = now;
            led ^= 1U;
            (void)whal_Gpio_Set(BOARD_GPIO_DEV, BOARD_LED_PIN, led);
        }
        c = uart_getc();
        if (c == 'u') {
            uart_print("triggering update -> reset\n");
            wolfBoot_update_trigger();
            system_reset();
        }
        else if (c == 'r') {
            system_reset();
        }
        else if (c == 'b') {
            board_reset_to_usb_boot();
        }
    }
}
