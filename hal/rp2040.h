/* rp2040.h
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

/* Raspberry Pi RP2040: dual Cortex-M0+, no internal flash. Code executes
 * in place from an external QSPI NOR flash mapped at 0x10000000.
 * Reference: RP2040 datasheet.
 */

#ifndef _RP2040_H_
#define _RP2040_H_

#include <stdint.h>

#define RP2040_REG(addr)        (*(volatile uint32_t *)(addr))
/* Atomic set and clear aliases of every APB register. */
#define RP2040_REG_SET(addr)    RP2040_REG((addr) + 0x2000UL)
#define RP2040_REG_CLR(addr)    RP2040_REG((addr) + 0x3000UL)

#define RP2040_XIP_BASE         0x10000000UL
#define RP2040_CLOCKS_BASE      0x40008000UL
#define RP2040_RESETS_BASE      0x4000C000UL
#define RP2040_IO_BANK0_BASE    0x40014000UL
#define RP2040_PADS_BANK0_BASE  0x4001C000UL
#define RP2040_XOSC_BASE        0x40024000UL
#define RP2040_PLL_SYS_BASE     0x40028000UL
#define RP2040_UART0_BASE       0x40034000UL
#define RP2040_TIMER_BASE       0x40054000UL
#define RP2040_WATCHDOG_BASE    0x40058000UL
#define RP2040_SIO_BASE         0xD0000000UL

/* RESETS */
#define RESETS_RESET            (RP2040_RESETS_BASE + 0x00UL)
#define RESETS_RESET_DONE       (RP2040_RESETS_BASE + 0x08UL)
#define RESETS_IO_BANK0         (1UL << 5)
#define RESETS_PADS_BANK0       (1UL << 8)
#define RESETS_PLL_SYS          (1UL << 12)
#define RESETS_TIMER            (1UL << 21)
#define RESETS_UART0            (1UL << 22)

/* CLOCKS */
#define CLK_REF_CTRL            (RP2040_CLOCKS_BASE + 0x30UL)
#define CLK_REF_SELECTED        (RP2040_CLOCKS_BASE + 0x38UL)
#define CLK_SYS_CTRL            (RP2040_CLOCKS_BASE + 0x3CUL)
#define CLK_SYS_SELECTED        (RP2040_CLOCKS_BASE + 0x44UL)
#define CLK_PERI_CTRL           (RP2040_CLOCKS_BASE + 0x48UL)
#define CLK_REF_SRC_XOSC        2UL
#define CLK_SYS_SRC_AUX         1UL
#define CLK_PERI_ENABLE         (1UL << 11)

/* XOSC */
#define XOSC_CTRL               (RP2040_XOSC_BASE + 0x00UL)
#define XOSC_STATUS             (RP2040_XOSC_BASE + 0x04UL)
#define XOSC_STARTUP            (RP2040_XOSC_BASE + 0x0CUL)
#define XOSC_CTRL_ENABLE        (0xFABUL << 12)
#define XOSC_CTRL_1_15MHZ       0xAA0UL
#define XOSC_STATUS_STABLE      (1UL << 31)

/* PLL_SYS */
#define PLL_CS                  (RP2040_PLL_SYS_BASE + 0x00UL)
#define PLL_PWR                 (RP2040_PLL_SYS_BASE + 0x04UL)
#define PLL_FBDIV_INT           (RP2040_PLL_SYS_BASE + 0x08UL)
#define PLL_PRIM                (RP2040_PLL_SYS_BASE + 0x0CUL)
#define PLL_CS_LOCK             (1UL << 31)
#define PLL_PWR_PD              (1UL << 0)
#define PLL_PWR_POSTDIVPD       (1UL << 3)
#define PLL_PWR_VCOPD           (1UL << 5)

/* WATCHDOG tick generator and TIMER (1 MHz) */
#define WATCHDOG_TICK           (RP2040_WATCHDOG_BASE + 0x2CUL)
#define WATCHDOG_TICK_ENABLE    (1UL << 9)
#define TIMER_TIMERAWH          (RP2040_TIMER_BASE + 0x24UL)
#define TIMER_TIMERAWL          (RP2040_TIMER_BASE + 0x28UL)

/* GPIO */
#define IO_BANK0_GPIO_CTRL(n)   (RP2040_IO_BANK0_BASE + 0x04UL + (n) * 8UL)
#define PADS_BANK0_GPIO(n)      (RP2040_PADS_BANK0_BASE + 0x04UL + (n) * 4UL)
#define PADS_GPIO_OD            (1UL << 7)
#define PADS_GPIO_IE            (1UL << 6)
#define GPIO_FUNC_UART          2UL
#define GPIO_FUNC_SIO           5UL
#define SIO_GPIO_OUT_SET        (RP2040_SIO_BASE + 0x14UL)
#define SIO_GPIO_OUT_CLR        (RP2040_SIO_BASE + 0x18UL)
#define SIO_GPIO_OUT_XOR        (RP2040_SIO_BASE + 0x1CUL)
#define SIO_GPIO_OE_SET         (RP2040_SIO_BASE + 0x24UL)

/* UART0 (PL011) */
#define UART0_DR                (RP2040_UART0_BASE + 0x00UL)
#define UART0_FR                (RP2040_UART0_BASE + 0x18UL)
#define UART0_IBRD              (RP2040_UART0_BASE + 0x24UL)
#define UART0_FBRD              (RP2040_UART0_BASE + 0x28UL)
#define UART0_LCR_H             (RP2040_UART0_BASE + 0x2CUL)
#define UART0_CR                (RP2040_UART0_BASE + 0x30UL)
#define UART_FR_RXFE            (1UL << 4)
#define UART_FR_TXFF            (1UL << 5)
#define UART_LCR_H_8N1_FIFO     ((3UL << 5) | (1UL << 4))
#define UART_CR_ENABLE          ((1UL << 0) | (1UL << 8) | (1UL << 9))

/* Flash geometry (W25Q-class QSPI NOR). */
#define RP2040_FLASH_PAGE_SIZE      0x100UL
#define RP2040_FLASH_SECTOR_SIZE    0x1000UL
#define RP2040_FLASH_BLOCK_SIZE     0x10000UL
#define RP2040_FLASH_BLOCK_ERASE    0xD8U
#define RP2040_BOOT2_SIZE           0x100UL

/* Reboot into the boot ROM USB mass-storage loader (BOOTSEL). */
void rp2040_reset_to_usb_boot(void);

#endif /* _RP2040_H_ */
