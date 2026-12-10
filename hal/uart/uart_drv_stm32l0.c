/* uart_drv_stm32l0.c
 *
 * Driver for the back-end of the UART_FLASH module.
 *
 * Default: USART2 (RX=PA3, TX=PA2).
 * UART_ALT_CONFIGURATION: USART1 (RX=PA10, TX=PA9).
 * UART_TX_WAIT_COMPLETE: wait until each transmitted byte is complete.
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

#ifdef TARGET_stm32l0

#include <stdint.h>
#include "wolfboot/wolfboot.h"
#include "uart_drv.h"

#ifdef UART_ALT_CONFIGURATION
#define UART_BASE      (0x40013800)
#define UART_RX_PIN    10
#define UART_TX_PIN    9
#define UART_AF_REG    GPIOA_AFH
#define UART_AF_SHIFT(pin) (((pin) - 8) * 4)
#define UART_CLOCK_ER  APB2_CLOCK_ER
#define UART_CLOCK_BIT (1U << 14)
#define UART_CLOCK_SEL_SHIFT 0U
#else
#define UART_BASE      (0x40004400)
#define UART_RX_PIN    3
#define UART_TX_PIN    2
#define UART_AF_REG    GPIOA_AFL
#define UART_AF_SHIFT(pin) ((pin) * 4)
#define UART_CLOCK_ER  APB1_CLOCK_ER
#define UART_CLOCK_BIT (1U << 17)
#define UART_CLOCK_SEL_SHIFT 2U
#endif

#define UART_CR1      (*(volatile uint32_t *)(UART_BASE + 0x00))
#define UART_CR2      (*(volatile uint32_t *)(UART_BASE + 0x04))
#define UART_CR3      (*(volatile uint32_t *)(UART_BASE + 0x08))
#define UART_BRR      (*(volatile uint32_t *)(UART_BASE + 0x0c))
#define UART_ISR      (*(volatile uint32_t *)(UART_BASE + 0x1c))
#define UART_ICR      (*(volatile uint32_t *)(UART_BASE + 0x20))
#define UART_RDR      (*(volatile uint32_t *)(UART_BASE + 0x24))
#define UART_TDR      (*(volatile uint32_t *)(UART_BASE + 0x28))

#define UART_CR1_UART_ENABLE    (1U << 0)
#define UART_CR1_SYMBOL_LEN     (1U << 12)
#define UART_CR1_SYMBOL_LEN_7   (1U << 28)
#define UART_CR1_PARITY_ENABLED (1U << 10)
#define UART_CR1_PARITY_ODD     (1U << 9)
#define UART_CR1_OVER8          (1U << 15)
#define UART_CR1_TX_ENABLE      (1U << 3)
#define UART_CR1_RX_ENABLE      (1U << 2)
#define UART_CR2_STOPBITS       (3U << 12)
#define UART_CR2_LINEN          (1U << 14)
#define UART_CR2_CLKEN          (1U << 11)
#define UART_CR3_HDSEL          (1U << 3)
#define UART_CR3_SCEN           (1U << 5)
#define UART_CR3_IREN           (1U << 1)
#define UART_CR3_CTSE           (1U << 9)
#define UART_CR3_RTSE           (1U << 8)
#define UART_CR3_OVRDIS         (1U << 12)
#define UART_ISR_TX_EMPTY       (1U << 7)
#define UART_ISR_TX_COMPLETE    (1U << 6)
#define UART_ISR_RX_NOTEMPTY    (1U << 5)
#define UART_ISR_RX_ERRORS      0x0FU
#define UART_ICR_PECF           (1U << 0)
#define UART_ICR_FECF           (1U << 1)
#define UART_ICR_NECF           (1U << 2)
#define UART_ICR_ORECF          (1U << 3)
#define UART_ICR_IDLECF         (1U << 4)
#define UART_ICR_TXFECF         (1U << 5)
#define UART_ICR_RX_ERROR_FLAGS (UART_ICR_PECF | UART_ICR_FECF | \
                                 UART_ICR_NECF | UART_ICR_ORECF | \
                                 UART_ICR_IDLECF)

#define UART_TX_TIMEOUT         100000U

#define RCC_IOPENR              (*(volatile uint32_t *)(0x4002102C))
#define APB1_CLOCK_ER           (*(volatile uint32_t *)(0x40021038))
#define APB2_CLOCK_ER           (*(volatile uint32_t *)(0x40021034))
#define IOPAEN                  (1U << 0)

#define GPIOA_BASE 0x50000000
#define GPIOA_MODE  (*(volatile uint32_t *)(GPIOA_BASE + 0x00))
#define GPIOA_OTYPE (*(volatile uint32_t *)(GPIOA_BASE + 0x04))
#define GPIOA_OSPD  (*(volatile uint32_t *)(GPIOA_BASE + 0x08))
#define GPIOA_PUPD  (*(volatile uint32_t *)(GPIOA_BASE + 0x0c))
#define GPIOA_AFL   (*(volatile uint32_t *)(GPIOA_BASE + 0x20))
#define GPIOA_AFH   (*(volatile uint32_t *)(GPIOA_BASE + 0x24))

#define GPIO_MODE_AF 2U
#define UART_PIN_AF 4U

#define RCC_CCIPR (*(volatile uint32_t *)(0x4002104c))
#define UART_CLOCK_SEL_MASK (3U << UART_CLOCK_SEL_SHIFT)
#define UART_PCLK_FREQ 32000000U

static void uart_pins_setup(void)
{
    uint32_t reg;
    RCC_IOPENR |= IOPAEN;
    (void)RCC_IOPENR;
    reg = GPIOA_MODE & ~((3U << (UART_RX_PIN * 2)) |
                         (3U << (UART_TX_PIN * 2)));
    GPIOA_MODE = reg | (GPIO_MODE_AF << (UART_RX_PIN * 2)) |
                       (GPIO_MODE_AF << (UART_TX_PIN * 2));
    reg = UART_AF_REG & ~((15U << UART_AF_SHIFT(UART_RX_PIN)) |
                          (15U << UART_AF_SHIFT(UART_TX_PIN)));
    UART_AF_REG = reg | (UART_PIN_AF << UART_AF_SHIFT(UART_RX_PIN)) |
                        (UART_PIN_AF << UART_AF_SHIFT(UART_TX_PIN));
#ifdef UART_ALT_CONFIGURATION
    GPIOA_OTYPE &= ~((1U << UART_RX_PIN) | (1U << UART_TX_PIN));
    GPIOA_OSPD |= (3U << (UART_RX_PIN * 2)) | (3U << (UART_TX_PIN * 2));
    reg = GPIOA_PUPD & ~((3U << (UART_RX_PIN * 2)) |
                         (3U << (UART_TX_PIN * 2)));
    GPIOA_PUPD = reg | (1U << (UART_RX_PIN * 2));
#endif
}

int uart_init(uint32_t bitrate, uint8_t data, char parity, uint8_t stop)
{
    uint32_t reg;
    uint32_t brr;

    if (bitrate == 0)
        return -1;
    brr = UART_PCLK_FREQ / bitrate;
    if (UART_PCLK_FREQ % bitrate >= bitrate / 2U + bitrate % 2U)
        brr++;
    if (brr < 16U || brr > 65535U)
        return -1;

    uart_pins_setup();
    UART_CLOCK_ER |= UART_CLOCK_BIT;
    UART_CR1 &= ~UART_CR1_UART_ENABLE;
    RCC_CCIPR &= ~UART_CLOCK_SEL_MASK;
    reg = UART_CR1 & ~(UART_CR1_OVER8 | UART_CR1_SYMBOL_LEN |
                        UART_CR1_SYMBOL_LEN_7 | UART_CR1_PARITY_ENABLED |
                        UART_CR1_PARITY_ODD | UART_CR1_TX_ENABLE |
                        UART_CR1_RX_ENABLE);
    if (data == 7)
        reg |= UART_CR1_SYMBOL_LEN_7;
    else if (data == 9)
        reg |= UART_CR1_SYMBOL_LEN;
    if (parity == 'O')
        reg |= UART_CR1_PARITY_ODD | UART_CR1_PARITY_ENABLED;
    else if (parity == 'E')
        reg |= UART_CR1_PARITY_ENABLED;
    UART_CR1 = reg | UART_CR1_TX_ENABLE | UART_CR1_RX_ENABLE;
    reg = UART_CR2 & ~(UART_CR2_STOPBITS | UART_CR2_LINEN | UART_CR2_CLKEN);
    if (stop > 1)
        reg |= 2U << 12;
    UART_CR2 = reg;
    UART_CR3 &= ~(UART_CR3_SCEN | UART_CR3_HDSEL | UART_CR3_IREN |
                  UART_CR3_RTSE | UART_CR3_CTSE | UART_CR3_OVRDIS);
    UART_BRR = brr;
    UART_CR1 |= UART_CR1_UART_ENABLE;
    return 0;
}

static int RAMFUNCTION uart_wait(uint32_t flag)
{
    uint32_t timeout = UART_TX_TIMEOUT;
    while (!(UART_ISR & flag)) {
        if (--timeout == 0)
            return 0;
    }
    return 1;
}

int RAMFUNCTION uart_tx(const uint8_t c)
{
    if (!uart_wait(UART_ISR_TX_EMPTY))
        return 0;
    UART_TDR = c;
#ifdef UART_TX_WAIT_COMPLETE
    return uart_wait(UART_ISR_TX_COMPLETE);
#else
    return 1;
#endif
}

void RAMFUNCTION uart_clear(void)
{
    (void)UART_RDR;
    UART_ICR = UART_ICR_RX_ERROR_FLAGS;
}

int RAMFUNCTION uart_rx(uint8_t *c)
{
    uint32_t reg = UART_ISR;
    if (reg & UART_ISR_RX_ERRORS) {
        uart_clear();
        return -1;
    }
    if (reg & UART_ISR_RX_NOTEMPTY) {
        *c = (uint8_t)UART_RDR;
        return 1;
    }
    return 0;
}

#ifdef DEBUG_UART
void uart_write(const char *buf, unsigned int len)
{
    while (len--) {
        uart_tx(*buf);
        buf++;
    }
}
#endif

#endif /* TARGET_stm32l0 */
