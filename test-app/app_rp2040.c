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
#include "hal/rp2040.h"
#include "wolfboot/wolfboot.h"
#include "target.h"

extern void uart_init(void);
extern void uart_write(const char *buf, unsigned int len);

/* Pico and W5100S-EVB-Pico: user LED on GP25, active high. */
#define LED_PIN         25

#define AIRCR           (*(volatile uint32_t *)0xE000ED0CUL)
#define AIRCR_RESET     0x05FA0004UL

static void uart_print(const char *s)
{
    unsigned int n = 0;

    while (s[n] != 0)
        n++;
    uart_write(s, n);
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
        uart_write(&tmp[--t], 1);
}

static int uart_getc(void)
{
    if ((RP2040_REG(UART0_FR) & UART_FR_RXFE) != 0UL)
        return -1;
    return (int)(RP2040_REG(UART0_DR) & 0xFFUL);
}

static void led_init(void)
{
    RP2040_REG(SIO_GPIO_OUT_CLR) = 1UL << LED_PIN;
    RP2040_REG(SIO_GPIO_OE_SET) = 1UL << LED_PIN;
    RP2040_REG(IO_BANK0_GPIO_CTRL(LED_PIN)) = GPIO_FUNC_SIO;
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
    int c;

    hal_init();
    uart_init();
    led_init();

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

    last = RP2040_REG(TIMER_TIMERAWL);
    while (1) {
        now = RP2040_REG(TIMER_TIMERAWL);
        if ((now - last) >= half_period_us) {
            last = now;
            RP2040_REG(SIO_GPIO_OUT_XOR) = 1UL << LED_PIN;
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
            rp2040_reset_to_usb_boot();
        }
    }
}
