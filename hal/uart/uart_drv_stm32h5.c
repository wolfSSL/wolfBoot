/* uart_drv_stm32l5.c
 *
 * Driver for the back-end of the UART_FLASH module.
 *
 * Example implementation for stm32L5 Nucleo
 * using LPUART1 (VCS port through USB).
 *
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

#ifdef TARGET_stm32h5

#include <stdint.h>
#include "hal/stm32h5.h"

#ifdef STM32H573I_DK
static void uart_pins_setup(void)
{
    uint32_t reg;
    RCC_AHB2ENR_CLOCK_ER |= GPIOA_AHB2ENR1_CLOCK_ER;
    /* Set mode = AF */
    reg = GPIOA_MODE & ~ (0x03 << (USART1_RX_PIN * 2));
    GPIOA_MODE = reg | (2 << (USART1_RX_PIN * 2));
    reg = GPIOA_MODE & ~ (0x03 << (USART1_TX_PIN * 2));
    GPIOA_MODE = reg | (2 << (USART1_TX_PIN * 2));

    /* Alternate function: use hi pins (9 and 10) */
    reg = GPIOA_AFH & ~(0xf << ((USART1_TX_PIN - 8) * 4));
    GPIOA_AFH = reg | (USART1_PIN_AF << ((USART1_TX_PIN - 8) * 4));
    reg = GPIOA_AFH & ~(0xf << ((USART1_RX_PIN - 8) * 4));
    GPIOA_AFH = reg | (USART1_PIN_AF << ((USART1_RX_PIN - 8) * 4));

}
#elif defined(USE_UART1) && USE_UART1 == 1
static void uart_pins_setup(void)
{
    uint32_t reg;
    RCC_AHB2ENR_CLOCK_ER |= GPIOB_AHB2ENR1_CLOCK_ER;
    /* Set mode = AF */
    reg = GPIOB_MODE & ~ (0x03 << (UART1_RX_PIN * 2));
    GPIOB_MODE = reg | (2 << (UART1_RX_PIN * 2));
    reg = GPIOB_MODE & ~ (0x03 << (UART1_TX_PIN * 2));
    GPIOB_MODE = reg | (2 << (UART1_TX_PIN * 2));

    /* Alternate function: use low pins (6 and 7) */
    reg = GPIOB_AFL & ~(0xf << (UART1_TX_PIN * 4));
    GPIOB_AFL = reg | (UART1_PIN_AF << (UART1_TX_PIN * 4));
    reg = GPIOB_AFL & ~(0xf << ((UART1_RX_PIN) * 4));
    GPIOB_AFL = reg | (UART1_PIN_AF << ((UART1_RX_PIN) * 4));

}
#else
static void uart_pins_setup(void)
{
    uint32_t reg;
    RCC_AHB2ENR_CLOCK_ER |= GPIOD_AHB2ENR1_CLOCK_ER;
    /* Set mode = AF */
    reg = GPIOD_MODE & ~ (0x03 << (UART3_RX_PIN * 2));
    GPIOD_MODE = reg | (2 << (UART3_RX_PIN * 2));
    reg = GPIOD_MODE & ~ (0x03 << (UART3_TX_PIN * 2));
    GPIOD_MODE = reg | (2 << (UART3_TX_PIN * 2));

    /* Alternate function: use hi pins (8 and 9) */
    reg = GPIOD_AFH & ~(0xf << ((UART3_TX_PIN - 8) * 4));
    GPIOD_AFH = reg | (UART3_PIN_AF << ((UART3_TX_PIN - 8) * 4));
    reg = GPIOD_AFH & ~(0xf << ((UART3_RX_PIN - 8) * 4));
    GPIOD_AFH = reg | (UART3_PIN_AF << ((UART3_RX_PIN - 8) * 4));

}
#endif

/* Kernel clock is the PCLK of the bus the UART sits on (xSEL = 0) */
#ifdef STM32H573I_DK
#define UART_PPRE_SHIFT RCC_CFGR2_PPRE2_SHIFT
#elif defined(USE_UART1) && USE_UART1 == 1
#define UART_PPRE_SHIFT RCC_CFGR2_PPRE3_SHIFT
#else
#define UART_PPRE_SHIFT RCC_CFGR2_PPRE1_SHIFT
#endif

uint32_t stm32h5_get_hclk(void)
{
    uint32_t clk, src, divr, pre;

    switch ((RCC_CFGR1 >> RCC_CFGR1_SWS_SHIFT) & RCC_CFGR1_SW_MASK) {
        case RCC_CFGR1_SW_CSI:
            clk = CSI_FREQ;
            break;
        case RCC_CFGR1_SW_HSE:
            clk = HSE_FREQ;
            break;
        case RCC_CFGR1_SW_PLL1:
            src = RCC_PLL1CFGR & 0x3;
            if (src == RCC_PLLCFGR_PLLSRC_HSE)
                clk = HSE_FREQ;
            else if (src == RCC_PLLCFGR_PLLSRC_CSI)
                clk = CSI_FREQ;
            else
                clk = HSI_FREQ >> ((RCC_CR >> RCC_CR_HSIDIV_SHIFT) & 0x3);
            divr = RCC_PLL1DIVR;
            clk /= (RCC_PLL1CFGR >> RCC_PLLCFGR_PLLM_SHIFT) & 0x3F;
            clk *= ((divr >> RCC_PLLDIVR_DIVN_SHIFT) & 0x1FF) + 1;
            clk /= ((divr >> RCC_PLLDIVR_DIVP_SHIFT) & 0x7F) + 1;
            break;
        default:
            clk = HSI_FREQ >> ((RCC_CR >> RCC_CR_HSIDIV_SHIFT) & 0x3);
            break;
    }
    pre = (RCC_CFGR2 >> RCC_CFGR2_HPRE_SHIFT) & 0xF;
    if (pre & 0x8) {
        pre &= 0x7;
        clk >>= pre + ((pre < 4) ? 1 : 2); /* no divide by 32 */
    }
    return clk;
}

static uint32_t uart_kernel_clock(void)
{
    uint32_t clk = stm32h5_get_hclk();
    uint32_t pre;

    pre = (RCC_CFGR2 >> UART_PPRE_SHIFT) & 0x7;
    if (pre & 0x4)
        clk >>= (pre & 0x3) + 1;
    return clk;
}

/* USART_PRESC/LPUART_PRESC settings 0-11 */
static const uint16_t uart_presc_div[] = {
    1, 2, 4, 6, 8, 10, 12, 16, 32, 64, 128, 256
};

static int uart_base_init(uint32_t base, uint32_t bitrate, uint8_t data,
    char parity, uint8_t stop)
{
    uint32_t reg, clk, presc;
    /* BRR is 16 bits; LPUART's BRR is 20 bits and holds 256x the ratio */
    uint32_t max_ratio = (base == UART1) ? 0xFFFU : 0xFFFFU;

    /* BRR and PRESC are only writable with UE = 0 */
    if (UART_CR1(base) & UART_CR1_UART_ENABLE) {
        while ((UART_ISR(base) & UART_ISR_TC) == 0)
            ;
        UART_CR1(base) &= ~UART_CR1_UART_ENABLE;
    }

    /* Smallest prescaler that keeps the divisor within BRR */
    clk = uart_kernel_clock();
    for (presc = 0; presc < (sizeof(uart_presc_div) /
            sizeof(uart_presc_div[0])) - 1; presc++) {
        if (clk / uart_presc_div[presc] / bitrate <= max_ratio)
            break;
    }
    UART_PRE(base) = presc;
    clk /= uart_presc_div[presc];

    /* Configure clock */
    if (base == UART1) {
        /* LPUART: BRR = 256 * clk / bitrate, without a 64-bit divide */
        UART_BRR(base) = ((clk / bitrate) << 8) +
            (((clk % bitrate) << 8) + bitrate / 2) / bitrate;
    }
    else {
        UART_BRR(base) = (uint16_t)((clk + bitrate / 2) / bitrate);
    }

    /* Configure data bits */
    if (data == 8)
        UART_CR1(base) &= ~UART_CR1_SYMBOL_LEN;
    else
        UART_CR1(base) |= UART_CR1_SYMBOL_LEN;

    /* Configure parity */
    switch (parity) {
        case 'O':
            UART_CR1(base) |= UART_CR1_PARITY_ODD;
            /* fall through to enable parity */
            /* FALL THROUGH */
        case 'E':
            UART_CR1(base) |= UART_CR1_PARITY_ENABLED;
            break;
        default:
            UART_CR1(base) &= ~(UART_CR1_PARITY_ENABLED | UART_CR1_PARITY_ODD);
    }
    /* Set stop bits */
    reg = UART_CR2(base) & ~UART_CR2_STOPBITS;
    if (stop > 1)
        UART_CR2(base) = reg & (2 << 12);
    else
        UART_CR2(base) = reg;

    /* Configure for RX+TX, turn on. */
    UART_CR1(base) |= UART_CR1_TX_ENABLE | UART_CR1_RX_ENABLE | UART_CR1_UART_ENABLE;

    return 0;
}

static void uart_clear_errors(uint32_t base)
{
    UART_ICR(base) = UART_ISR(base) & (UART_ENE | UART_EPE | UART_ORE | UART_EFE);
}

int uart_tx(const uint8_t c)
{
    volatile uint32_t reg;
    do {
        reg = UART_ISR(USE_UART);
        if (reg & (UART_ENE | UART_EPE | UART_ORE | UART_EFE))
        uart_clear_errors(USE_UART);
    } while ((reg & UART_ISR_TX_EMPTY) == 0);
    UART_TDR(USE_UART) = c;
    return 1;
}

int uart_rx(uint8_t *c)
{
    volatile uint32_t reg;
    reg = UART_ISR(USE_UART);
    if (reg & (UART_ENE | UART_EPE | UART_ORE | UART_EFE))
        uart_clear_errors(USE_UART);
    if (reg & UART_ISR_RX_NOTEMPTY) {
        *c = (uint8_t)UART_RDR(USE_UART);
        return 1;
    }
    return 0;
}

int uart_init(uint32_t bitrate, uint8_t data, char parity, uint8_t stop)
{
    uint32_t reg;
    uart_pins_setup();
#ifdef STM32H573I_DK
    RCC_APB2_CLOCK_ER |= USART1_APB2_CLOCK_ER_VAL;
    reg = RCC_CCIPR1 & (~ (RCC_CCIPR1_USART1SEL_MASK << RCC_CCIPR1_USART1SEL_SHIFT));
    RCC_CCIPR1 = reg | (0 << RCC_CCIPR1_USART1SEL_SHIFT); /* PCLK2 */
#elif defined(USE_UART1) && USE_UART1 == 1
    RCC_APB3_CLOCK_ER |= UART1_APB3_CLOCK_ER_VAL;
    reg = RCC_CCIPR3 & (~ (RCC_CCIPR3_LPUART1SEL_MASK << RCC_CCIPR3_LPUART1SEL_SHIFT));
    RCC_CCIPR3 = reg | (0 << RCC_CCIPR3_LPUART1SEL_SHIFT); /* PCLK3 */
#else
    RCC_APB1L_CLOCK_ER |= UART3_APB1L_CLOCK_ER_VAL;
    reg = RCC_CCIPR1 & (~ (RCC_CCIPR1_USART3SEL_MASK << RCC_CCIPR1_USART3SEL_SHIFT));
    RCC_CCIPR1 = reg | (0 << RCC_CCIPR1_USART3SEL_SHIFT); /* PCLK1 */
#endif
    return uart_base_init(USE_UART, bitrate, data, parity, stop);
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

#endif /* TARGET_stm32h5 */
