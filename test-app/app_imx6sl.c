/* app_imx6sl.c
 *
 * Bare-metal Cortex-A9 test app for the i.MX 6SoloLite. Prints a banner on
 * UART1, which wolfBoot has already configured, then a heartbeat.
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

#ifdef TARGET_imx6sl

#define UART1_UTXD  (*(volatile uint32_t*)0x02020040U)
#define UART1_UTS   (*(volatile uint32_t*)0x020200B4U)
#define UTS_TXFULL  (1U << 4)
#define UART_TX_POLLS 100000

static void uart_putc(char c)
{
    int i;

    for (i = 0; i < UART_TX_POLLS; i++) {
        if ((UART1_UTS & UTS_TXFULL) == 0) {
            UART1_UTXD = (uint32_t)(uint8_t)c;
            break;
        }
    }
}

static void uart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n')
            uart_putc('\r');
        uart_putc(*s++);
    }
}

static void delay(volatile uint32_t n)
{
    while (n--) {
        __asm__ volatile("nop");
    }
}

/* do_boot jumps to the first byte of the payload; .boot_entry is kept first
 * by test-app/ARM-imx6sl.ld so main() sits there, on wolfBoot's stack. */
__attribute__((section(".boot_entry"), noreturn))
int main(void)
{
    uart_puts("\n=== i.MX6SL test-app: BOOT OK ===\n");
    while (1) {
        uart_putc('.');
        delay(2000000);
    }
}

#endif /* TARGET_imx6sl */
