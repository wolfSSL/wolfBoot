/* imx6sl.h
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

/* NXP i.MX 6SoloLite (single Cortex-A9, ARMv7-A). wolfBoot is the image the
 * boot ROM loads: the DCD in its IVT header trains DDR and opens every CCM
 * clock gate, so the HAL only sets clock muxes, pads and peripherals. */

#ifndef _IMX6SL_H_
#define _IMX6SL_H_

#include <stdint.h>

#define IMX6SL_DDR_BASE             0x80000000UL
#define IMX6SL_DDR_SIZE             0x40000000UL

#define IMX6SL_REG(a)               (*(volatile uint32_t *)(uintptr_t)(a))

/* CCM */
#define IMX6SL_CCM_BASE             0x020C4000UL
#define CCM_CSCMR1                  (IMX6SL_CCM_BASE + 0x1C)
#define CCM_CSCDR1                  (IMX6SL_CCM_BASE + 0x24)
#define CSCMR1_PERCLK_PODF_MASK     0x3FU
#define CSCMR1_PERCLK_SEL_OSC       (1U << 6)   /* 6SL: perclk from 24 MHz OSC */
#define CSCMR1_USDHC2_SEL_PFD0      (1U << 17)  /* clear: PLL2 PFD2 (396 MHz) */
#define CSCDR1_UART_PODF_MASK       0x3FU
#define CSCDR1_UART_SEL_OSC         (1U << 6)   /* clear: pll3_80m */
#define CSCDR1_USDHC2_PODF_SHIFT    16
#define CSCDR1_USDHC2_PODF_MASK     (0x7U << 16)

/* IOMUXC: mux and pad control register offsets */
#define IMX6SL_IOMUXC_BASE          0x020E0000UL
#define MUX_UART1_RXD               0x0298
#define MUX_UART1_TXD               0x029C
#define PAD_UART1_RXD               0x05A0
#define PAD_UART1_TXD               0x05A4
#define SEL_UART1_RXD               0x07FC
#define MUX_SD2_CLK                 0x0254      /* CLK, CMD, DAT0-3 follow */
#define PAD_SD2_CLK                 0x055C      /* CLK, CMD, DAT0-3 follow */
#define SD2_PIN_COUNT               6
#define UART_PAD_CTRL               0x1B0B1     /* 100K up, med, 40 ohm, fast, hys */
#define USDHC_PAD_CTRL              0x17059     /* 22K up, low, 80 ohm, fast, hys */

/* UART1 (i.MX UART, not LPUART) */
#define IMX6SL_UART1_BASE           0x02020000UL
#define UART_UTXD                   0x40
#define UART_UCR1                   0x80
#define UART_UCR2                   0x84
#define UART_UCR3                   0x88
#define UART_UCR4                   0x8C
#define UART_UFCR                   0x90
#define UART_USR2                   0x98
#define UART_UBIR                   0xA4
#define UART_UBMR                   0xA8
#define UART_UTS                    0xB4
#define UCR1_UARTEN                 (1U << 0)
#define UCR2_SRST                   (1U << 0)   /* active low */
#define UCR2_RXEN                   (1U << 1)
#define UCR2_TXEN                   (1U << 2)
#define UCR2_WS                     (1U << 5)   /* 8 data bits */
#define UCR2_IRTS                   (1U << 14)
#define UCR3_RXDMUXSEL              (1U << 2)
#define UCR3_ADNIMP                 (1U << 7)
#define UFCR_RXTL(n)                ((uint32_t)(n) << 0)
#define UFCR_RFDIV_2                (4U << 7)
#define UFCR_TXTL(n)                ((uint32_t)(n) << 10)
#define USR2_TXDC                   (1U << 3)
#define UTS_SOFTRST                 (1U << 0)
#define UTS_TXFULL                  (1U << 4)
#define UART_RESET_POLLS            100000
#define UART_TX_POLLS               100000
#define IMX6SL_UART_CLK_HZ          40000000U   /* pll3_80m / RFDIV 2 */

/* GPT1, run at 1 MHz from the 24 MHz perclk */
#define IMX6SL_GPT1_BASE            0x02098000UL
#define GPT_CR                      (IMX6SL_GPT1_BASE + 0x00)
#define GPT_PR                      (IMX6SL_GPT1_BASE + 0x04)
#define GPT_CNT                     (IMX6SL_GPT1_BASE + 0x24)
#define GPT_CR_EN                   (1U << 0)
#define GPT_CR_CLKSRC_PERCLK        (1U << 6)
#define GPT_CR_FRR                  (1U << 9)
#define GPT_CR_SWR                  (1U << 15)
#define GPT_POLLS                   100000

/* uSDHC2: the SD slot on the EVK and on the ROHM BD71805 EVK */
#define IMX6SL_USDHC2_BASE          0x02194000UL

#include "imx_usdhc_sdhci.h"

#define IMX_USDHC_BASE              IMX6SL_USDHC2_BASE
#define IMX_USDHC_PERCLK_HZ         198000000   /* PLL2 PFD2 396 MHz / 2 */
#ifdef IMX6SL_USDHC_MAX_CLK_KHZ
#define IMX_USDHC_MAX_CLK_KHZ       IMX6SL_USDHC_MAX_CLK_KHZ
#endif

#endif /* _IMX6SL_H_ */
