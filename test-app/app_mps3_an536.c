/* app_mps3_an536.c
 *
 * Test application for the Arm MPS3 AN536 (Cortex-R52) model in QEMU.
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
#include "printf.h"
#include "target.h"
#include "wolfboot/wolfboot.h"

extern void uart_init(void);
extern void uart_write(const char *buf, unsigned int sz);
extern void arch_reboot(void);

static void print(const char *s)
{
    unsigned int n = 0;

    while (s[n] != '\0')
        n++;
    uart_write(s, n);
}

static void print_uint(uint32_t v)
{
    char num[10];
    int i = (int)sizeof(num);

    do {
        num[--i] = (char)('0' + (v % 10));
        v /= 10;
    } while (v > 0);
    uart_write(&num[i], sizeof(num) - (unsigned int)i);
}

void main(void)
{
    uint32_t version;
    uint32_t update;
    uint32_t cpsr;
    uint8_t state = IMG_STATE_NEW;

    hal_init();
    uart_init();

    asm volatile ("mrs %0, cpsr" : "=r"(cpsr));
    version = wolfBoot_current_firmware_version();
    update = wolfBoot_update_firmware_version();

    print("TEST APP version ");
    print_uint(version);
    print((cpsr & 0x1F) == 0x1A ? " at EL2\r\n" : " not at EL2\r\n");

    /* Still marked as updating: wolfBoot has refused this image */
    if ((wolfBoot_get_partition_state(PART_UPDATE, &state) == 0) &&
            (state == IMG_STATE_UPDATING)) {
        print("Update refused\r\n");
    }
    else if (update > version) {
        print("Update found, rebooting\r\n");
        wolfBoot_update_trigger();
        arch_reboot();
    }
#ifndef TEST_APP_NO_CONFIRM
    wolfBoot_success();
    print("Boot confirmed\r\n");
#else
    if (version > 1) {
        print("Not confirmed, rebooting\r\n");
        arch_reboot();
    }
#endif
    print("DONE\r\n");
    while (1)
        ;
}
