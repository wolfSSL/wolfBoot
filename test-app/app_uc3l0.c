/* app_uc3l0.c
 *
 * Test application for the AT32UC3L0 (UC3-L0 Xplained). Prints on USART2,
 * the board controller's USB CDC port, at 57600 8N1.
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
#include "wolfboot/wolfboot.h"
#include "target.h"
#include "uart_drv.h"

void arch_reboot(void);

static void print(const char *s)
{
    while (*s != '\0') {
        if (*s == '\n')
            uart_tx('\r');
        uart_tx((uint8_t)*s++);
    }
}

static void print_hex32(uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char buf[11];
    int i;

    buf[0] = '0';
    buf[1] = 'x';
    for (i = 0; i < 8; i++)
        buf[2 + i] = hex[(v >> (28 - 4 * i)) & 0xF];
    buf[10] = '\0';
    print(buf);
}

void main(void)
{
    uint32_t version;
    uint32_t update_version;
    uint8_t c;

    hal_init();
    uart_init(57600, 8, 'N', 1);

    version = wolfBoot_current_firmware_version();
    update_version = wolfBoot_update_firmware_version();

    print("\nwolfBoot test app (AT32UC3L064)\n");
    print("Boot partition version: ");
    print_hex32(version);
    print("\nUpdate partition version: ");
    print_hex32(update_version);
    print("\n");

    wolfBoot_success();
    print("Boot marked successful\n");
    if (update_version > version)
        print("Send 'u' to trigger the update\n");

    while (1) {
        if (uart_rx(&c) != 1)
            continue;
        if (c == 'u' && update_version > version) {
            print("Triggering update, rebooting\n");
            wolfBoot_update_trigger();
            arch_reboot();
        }
        uart_tx(c);
    }
}
