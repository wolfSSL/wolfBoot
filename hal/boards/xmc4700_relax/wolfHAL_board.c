/* wolfHAL_board.c
 *
 * Infineon XMC4700 Relax Kit board configuration using upstream wolfHAL
 * drivers. The clock (SCU) helpers are header-inlined.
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

#include <stddef.h>
#include <stdint.h>
#include "hal.h"
#include "wolfHAL_board.h"

/* PFLASH access time is 22 ns: 4 cycles at 144 MHz */
#define BOARD_FLASH_WAIT_STATES 4
/* Reset value of FCON.WSPFLASH, safe at the boot ROM's fOFI */
#define BOARD_FLASH_WAIT_STATES_RESET 6

#define SCB_CCR (*(volatile uint32_t *)0xE000ED14)
#define SCB_CCR_UNALIGN_TRP (1UL << 3)

void hal_init(void)
{
    /* The boot ROM sets CCR.UNALIGN_TRP; GCC emits unaligned LDR/STR */
    SCB_CCR &= ~SCB_CCR_UNALIGN_TRP;

    whal_Xmc4_Flash_Ext_SetWaitStates(BOARD_FLASH_WAIT_STATES);
    /* 12 MHz / 2 * 48 = 288 MHz VCO, fPLL = fSYS = 288 MHz / 2 */
    whal_Xmc4_Clock_EnablePll(&(whal_Xmc4_Clock_PllCfg){
        .oscHz = BOARD_OSC_HZ, .ndiv = 47, .pdiv = 1, .k2div = 1,
        .sysdiv = 0,
    });
    whal_Flash_Init(BOARD_FLASH_DEV);
#ifdef DEBUG_UART
    whal_Xmc4_Clock_EnablePeriph(WHAL_XMC4_PERIPH_USIC0);
    /* UART before its pin: an unconfigured channel drives TX low */
    whal_Uart_Init(BOARD_UART_DEV);
    whal_Gpio_Init(BOARD_GPIO_DEV);
#endif
}

void hal_prepare_boot(void)
{
#ifdef DEBUG_UART
    whal_Uart_Deinit(BOARD_UART_DEV);
    whal_Gpio_Deinit(BOARD_GPIO_DEV);
    whal_Xmc4_Clock_DisablePeriph(WHAL_XMC4_PERIPH_USIC0);
#endif
    whal_Flash_Deinit(BOARD_FLASH_DEV);
#ifdef WOLFBOOT_RESTORE_CLOCK
    whal_Xmc4_Clock_DisablePll();
    whal_Xmc4_Flash_Ext_SetWaitStates(BOARD_FLASH_WAIT_STATES_RESET);
#endif
}
