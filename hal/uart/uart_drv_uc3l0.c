/* uart_drv_uc3l0.c
 *
 * USART driver for the AT32UC3L0. The default port is USART2 on PA06/PA07
 * (function B), the line to the UC3-L0 Xplained board controller's
 * USB CDC bridge, which runs at 57600 8N1.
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

#ifdef TARGET_uc3l0

#include <stdint.h>
#include "uart_drv.h"

/* PBA clock set by hal_init() */
#ifndef UC3L0_PBA_FREQ
extern uint32_t uc3l0_pba_hz;
#define UC3L0_PBA_FREQ  uc3l0_pba_hz
#endif

#ifndef UART_USART_BASE
#define UART_USART_BASE 0xFFFF3800UL /* USART2 */
#endif
#ifndef UART_GPIO_PORT
#define UART_GPIO_PORT  0            /* PA */
#endif
#ifndef UART_TX_PIN
#define UART_TX_PIN     6
#endif
#ifndef UART_RX_PIN
#define UART_RX_PIN     7
#endif
#ifndef UART_PIN_FUNC
#define UART_PIN_FUNC   1            /* function B */
#endif

#define USART_REG(o)    (*(volatile uint32_t *)(UART_USART_BASE + (o)))
#define USART_CR        USART_REG(0x00)
#define USART_MR        USART_REG(0x04)
#define USART_IDR       USART_REG(0x0C)
#define USART_CSR       USART_REG(0x14)
#define USART_RHR       USART_REG(0x18)
#define USART_THR       USART_REG(0x1C)
#define USART_BRGR      USART_REG(0x20)

#define CR_RSTRX        (1UL << 2)
#define CR_RSTTX        (1UL << 3)
#define CR_RXEN         (1UL << 4)
#define CR_TXEN         (1UL << 6)
#define CR_RSTSTA       (1UL << 8)
#define MR_CHRL_SHIFT   6
#define MR_PAR_SHIFT    9
#define MR_PAR_EVEN     0UL
#define MR_PAR_ODD      1UL
#define MR_PAR_NONE     4UL
#define MR_NBSTOP_2     (2UL << 12)
#define BRGR_FP_SHIFT   16
#define CSR_RXRDY       (1UL << 0)
#define CSR_TXRDY       (1UL << 1)

#define GPIO_BASE       0xFFFF2C00UL
#define GPIO_PORT(o)    (*(volatile uint32_t *)(GPIO_BASE + \
                            (UART_GPIO_PORT * 0x200UL) + (o)))
#define GPIO_GPERC      GPIO_PORT(0x08)
#define GPIO_PMR0S      GPIO_PORT(0x14)
#define GPIO_PMR0C      GPIO_PORT(0x18)
#define GPIO_PMR1S      GPIO_PORT(0x24)
#define GPIO_PMR1C      GPIO_PORT(0x28)
#define GPIO_PMR2S      GPIO_PORT(0x34)
#define GPIO_PMR2C      GPIO_PORT(0x38)

static void uart_pin_mux(uint32_t mask)
{
    if (UART_PIN_FUNC & 1)
        GPIO_PMR0S = mask;
    else
        GPIO_PMR0C = mask;
    if (UART_PIN_FUNC & 2)
        GPIO_PMR1S = mask;
    else
        GPIO_PMR1C = mask;
    if (UART_PIN_FUNC & 4)
        GPIO_PMR2S = mask;
    else
        GPIO_PMR2C = mask;
    GPIO_GPERC = mask;
}

int uart_init(uint32_t bitrate, uint8_t data, char parity, uint8_t stop)
{
    uint32_t mr;
    uint32_t cd8;

    if (bitrate == 0 || bitrate > UC3L0_PBA_FREQ || data < 5 || data > 8)
        return -1;

    uart_pin_mux((1UL << UART_TX_PIN) | (1UL << UART_RX_PIN));

    USART_IDR = 0xFFFFFFFFUL;
    USART_CR = CR_RSTRX | CR_RSTTX | CR_RSTSTA;

    mr = (uint32_t)(data - 5) << MR_CHRL_SHIFT;
    if (parity == 'E')
        mr |= MR_PAR_EVEN << MR_PAR_SHIFT;
    else if (parity == 'O')
        mr |= MR_PAR_ODD << MR_PAR_SHIFT;
    else
        mr |= MR_PAR_NONE << MR_PAR_SHIFT;
    if (stop == 2)
        mr |= MR_NBSTOP_2;
    USART_MR = mr;

    /* 16x oversampling, divider in eighths: CD + FP/8 = PBA / (16 * baud) */
    cd8 = (UC3L0_PBA_FREQ + bitrate) / (2UL * bitrate);
    if ((cd8 >> 3) == 0 || (cd8 >> 3) > 0xFFFFUL)
        return -1;
    USART_BRGR = (cd8 >> 3) | ((cd8 & 7UL) << BRGR_FP_SHIFT);

    USART_CR = CR_RXEN | CR_TXEN;
    return 0;
}

int uart_tx(const uint8_t c)
{
    while ((USART_CSR & CSR_TXRDY) == 0)
        ;
    USART_THR = c;
    return 1;
}

int uart_rx(uint8_t *c)
{
    if ((USART_CSR & CSR_RXRDY) == 0)
        return 0;
    *c = (uint8_t)(USART_RHR & 0xFF);
    return 1;
}

#ifdef DEBUG_UART
void uart_write(const char *buf, unsigned int len)
{
    unsigned int i;

    for (i = 0; i < len; i++) {
        if (buf[i] == '\n')
            uart_tx('\r');
        uart_tx((uint8_t)buf[i]);
    }
}
#endif

#endif /* TARGET_uc3l0 */
