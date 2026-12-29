/* boot_avr32.c
 *
 * AVR32 UC (UC3) boot code: entry from the start file, reboot, and the jump
 * to the application.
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
#include "wolfboot/wolfboot.h"
#include "hal.h"
#include "image.h"
#include "loader.h"

/* AVR32 has no reset instruction: reset through the watchdog. CTRL takes
 * the 0x55 then 0xAA key sequence. DAR disables the watchdog after the
 * reset it causes; FCD is kept as it is. PSEL=10 (2^11 RCSYS cycles, about
 * 18 ms) is the factory loader's own value: after a reset with PSEL=0 the
 * watchdog cannot be enabled again until an external or power-on reset. */
#define WDT_BASE        0xFFFF2000UL
#define WDT_CTRL        (*(volatile uint32_t *)(WDT_BASE + 0x00))
#define WDT_CTRL_EN     (1UL << 0)
#define WDT_CTRL_DAR    (1UL << 1)
#define WDT_CTRL_FCD    (1UL << 7)
#define WDT_CTRL_PSEL   (10UL << 8)
#define WDT_CTRL_CEN    (1UL << 16)
#define WDT_CTRL_KEY1   (0x55UL << 24)
#define WDT_CTRL_KEY2   (0xAAUL << 24)

void RAMFUNCTION arch_reboot(void)
{
    uint32_t ctrl = (WDT_CTRL & WDT_CTRL_FCD) | WDT_CTRL_PSEL | WDT_CTRL_DAR |
        WDT_CTRL_EN | WDT_CTRL_CEN;

    WDT_CTRL = WDT_CTRL_KEY1 | ctrl;
    WDT_CTRL = WDT_CTRL_KEY2 | ctrl;
    while (1)
        ;
}

void do_boot(const uint32_t *app_offset)
{
#ifdef BOOT_ENTRY_OFFSET
    app_offset += BOOT_ENTRY_OFFSET / sizeof(uint32_t);
#endif
    /* Mask interrupts (SR.GM); the application sets up its own EVBA, stack
     * and C runtime. */
    __asm__ volatile ("ssrf 16\n\tnop\n\tnop" ::: "memory");
    __asm__ volatile ("mov pc, %0" :: "r"(app_offset));
    while (1)
        ;
}

void main(void);

void avr32_c_entry(void)
{
    main();
}
