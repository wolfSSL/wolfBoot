/* stm32u5.h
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

/* Assembly helpers */
#define DMB() __asm__ volatile ("dmb")
#define ISB() __asm__ volatile ("isb")
#define DSB() __asm__ volatile ("dsb")

#if (defined (__ARM_FEATURE_CMSE) && (__ARM_FEATURE_CMSE == 3U) && !defined(NONSECURE_APP))
#   define TZ_SECURE() (1)
#else
#   define TZ_SECURE() (0)
#endif

/* STM32 U5 register configuration */
/*** RCC ***/
/*!< Memory & Instance aliases and base addresses for Non-Secure/Secure peripherals */
#if (TZ_SECURE())
/*Secure */
#define RCC_BASE            (0x56020C00)   /* RM0456 - Table 4 */
#else
/*Non-Secure */
#define RCC_BASE            (0x46020C00)   /* RM0456 - Table 4 */
#endif

#define FLASH_SECURE_MMAP_BASE (0x0C000000)

#define RCC_CR              (*(volatile uint32_t *)(RCC_BASE + 0x00))  /* RM0456 - Table 108 */
#define RCC_CR_PLL3RDY              (1 << 29)
#define RCC_CR_PLL3ON               (1 << 28)
#define RCC_CR_PLL2RDY              (1 << 27)
#define RCC_CR_PLL2ON               (1 << 26)
#define RCC_CR_PLL1RDY              (1 << 25)
#define RCC_CR_PLL1ON               (1 << 24)
#define RCC_CR_CSSON                (1 << 19)
#define RCC_CR_HSEBYP               (1 << 18)
#define RCC_CR_HSERDY               (1 << 17)
#define RCC_CR_HSEON                (1 << 16)
#define RCC_CR_HSIRDY               (1 << 10)
#define RCC_CR_HSION                (1 << 8)
#define RCC_CR_HSI48ON              (1 << 12)
#define RCC_CR_HSI48RDY             (1 << 13)
#define RCC_CR_MSIPLLEN             (1 << 3)
#define RCC_CR_MSIRDY               (1 << 2)
#define RCC_CR_MSISON               (1 << 0)

#define RCC_CFGR1            (*(volatile uint32_t *)(RCC_BASE + 0x1C)) /* RM0456 - Table 108 */
#define RCC_CFGR1_SWS               (1 << 2)

/*** APB1&2 PRESCALER ***/
#define RCC_APB_PRESCALER_DIV_NONE  0x0  /* 0xx: HCLK not divided */

/*** AHB PRESCALER ***/
 #define RCC_AHB_PRESCALER_DIV_NONE 0x0  /* 0xxx: SYSCLK not divided */

#define RCC_CFGR_SW_MSI             0x0
#define RCC_CFGR_SW_HSI16           0x1
#define RCC_CFGR_SW_HSE             0x2
#define RCC_CFGR_SW_PLL             0x3

#define RCC_CFGR2            (*(volatile uint32_t *)(RCC_BASE + 0x20)) /* RM0456 - Table 108 */

#define RCC_CFGR2_HPRE_SHIFT        (0x00)
#define RCC_CFGR2_PPRE2_SHIFT       (0x08)
#define RCC_CFGR2_PPRE1_SHIFT       (0x04)

#define RCC_CFGR3            (*(volatile uint32_t *)(RCC_BASE + 0x24)) /* RM0456 - Table 108 */
#define RCC_CFGR3_PPRE3_SHIFT       (0x04)

#define RCC_PLL1CFGR         (*(volatile uint32_t *)(RCC_BASE + 0x28))  /* RM0456 - Table 108 */
#define RCC_PLL1CFGR_PLL1REN          (1 << 18)
#define RCC_PLL1CFGR_PLL1QEN          (1 << 17)
#define RCC_PLL1CFGR_PLL1PEN          (1 << 16)
#define RCC_PLL1CFGR_PLL1FRACEN       (1 << 4)
#define RCC_PLL1CFGR_PLL1RGE_SHIFT    (2)
#define RCC_PLL1VCIRANGE_1            0x03

#define RCC_PLL1CFGR_PLLM_SHIFT       (8)
#define RCC_PLL1CFGR_PLL1MBOOST_SHIFT (12)
#define RCC_PLL1CFGR_PLL1MBOOST_DIV4 0x02

#define RCC_PLLCKSELR_PLLSRC_NONE    0x0
#define RCC_PLLCKSELR_PLLSRC_MSI     0x1
#define RCC_PLLCKSELR_PLLSRC_HSI16   0x2
#define RCC_PLLCKSELR_PLLSRC_HSE     0x3


#define RCC_PLL1DIVR         (*(volatile uint32_t *)(RCC_BASE + 0x34))  /* RM0456 - Table 108 */
#define RCC_PLL1DIVR_PLLN_SHIFT       (0)
#define RCC_PLL1DIVR_PLLP_SHIFT       (9)
#define RCC_PLL1DIVR_PLLQ_SHIFT       (16)
#define RCC_PLL1DIVR_PLLR_SHIFT       (24)

#define RCC_PLL1FRACR         (*(volatile uint32_t *)(RCC_BASE + 0x38))  /* RM0456 - Table 108 */
#define RCC_PLL1FRACR_SHIFT       (3)

#define RCC_CIER         (*(volatile uint32_t *)(RCC_BASE + 0x50))  /* RM0456 - Table 108 */

#define RCC_AHB1ENR             (*(volatile uint32_t *)(RCC_BASE + 0x88)) /* RM0456 - Table 108 */
#define RCC_AHB1ENR_GTZC1EN     (1 << 24)

#define RCC_AHB3ENR             (*(volatile uint32_t *)(RCC_BASE + 0x94)) /* RM0456 - Table 108 */
#define RCC_AHB3ENR_GTZC2EN     (1 << 12)

#define RCC_APB1ENR             (*(volatile uint32_t *)(RCC_BASE + 0x9C)) /* RM0456 - Table 108 */
#define RCC_AHB3ENR_PWREN       (1 << 2)

#define RCC_ICSCR1             (*(volatile uint32_t *)(RCC_BASE + 0x08))
#define RCC_ICSCR1_MSIRANGE_SHIFT       (28)
#define RCC_ICSCR1_MSIRGSEL     (1 << 23)
#define RCC_ICSCR1_MSIRG_0      (0)

#define RCC_ICSCR2             (*(volatile uint32_t *)(RCC_BASE + 0x0C))
#define RCC_ICSCR2_MSITRIM0_SHIFT       (15)
#define RCC_ICSCR2_MSITRIM0_DEFAULT  (0x10)

#define RCC_ICSCR3             (*(volatile uint32_t *)(RCC_BASE + 0x10))
#define RCC_ICSCR3_HSITRIM_SHIFT       (16)
#define RCC_ICSCR3_HSITRIM_DEFAULT  (0x10)

/*** PWR ***/
/*!< Memory & Instance aliases and base addresses for Non-Secure/Secure peripherals */
#if (TZ_SECURE())
/*Secure */
#define PWR_BASE            (0x56020800)   /* RM0456 - Table 4 */
#else
/*Non-Secure */
#define PWR_BASE            (0x46020800)   /* RM0456 - Table 4 */
#endif

#define PWR_VOSR             (*(volatile uint32_t *)(PWR_BASE + 0x0C))
#define PWR_VOSR_BOOSTEN     (1 << 18)
#define PWR_VOSR_VOS_SHIFT   (16)
#define PWR_VOSR_VOS_4       (0x0)
#define PWR_VOSR_VOS_3       (0x1)
#define PWR_VOSR_VOS_2       (0x2)
#define PWR_VOSR_VOS_1       (0x3)

#define PWR_VOSR_VOSRDY      (1 << 15)
#define PWR_VOSR_BOOSTRDY    (1 << 14)

#define PWR_SVMCR             (*(volatile uint32_t *)(PWR_BASE + 0x10))
#define PWR_SVMCR_IOS2V       (1 << 29)

#define PWR_UCPDR             (*(volatile uint32_t *)(PWR_BASE + 0x2C))
#define PWR_UCPDR_DBDIS       (1 << 0)

/*** FLASH ***/
/* Total flash size: 2 for U575/U585, 4 for U59x/U5Ax/U5Fx/U5Gx. The two
 * banks are each half of it. */
#ifndef STM32U5_FLASH_SIZE_MB
#define STM32U5_FLASH_SIZE_MB     2
#endif
#if (STM32U5_FLASH_SIZE_MB != 2) && (STM32U5_FLASH_SIZE_MB != 4)
#error "STM32U5_FLASH_SIZE_MB must be 2 (U575/U585) or 4 (U59x/U5Ax/U5Fx/U5Gx)"
#endif
#define SYSCFG_APB2_CLOCK_ER_VAL    (1 << 0) /* <<RM0438>> - RCC_APB2ENR - SYSCFGEN */


#if (TZ_SECURE())
/*Secure*/
#define FLASH_BASE          (0x50022000)   /* RM0456 - Table 4 */
#define FLASH_KEYR        (*(volatile uint32_t *)(FLASH_BASE + 0x0C))
#define FLASH_OPTKEYR     (*(volatile uint32_t *)(FLASH_BASE + 0x10))
#define FLASH_SR          (*(volatile uint32_t *)(FLASH_BASE + 0x24))
#define FLASH_CR          (*(volatile uint32_t *)(FLASH_BASE + 0x2C))

#define FLASH_SECBB1       ((volatile uint32_t *)(FLASH_BASE + 0x80)) /* Array */
#define FLASH_SECBB2       ((volatile uint32_t *)(FLASH_BASE + 0xA0)) /* Array */
#define FLASH_SECBB_NREGS  (STM32U5_FLASH_SIZE_MB * 2) /* 32 pages per register */

#define FLASH_NS_BASE          (0x40022000)   /* RM0456 - Table 4 */
#define FLASH_NS_KEYR        (*(volatile uint32_t *)(FLASH_NS_BASE + 0x08))
#define FLASH_NS_OPTKEYR     (*(volatile uint32_t *)(FLASH_BASE + 0x10))
#define FLASH_NS_SR          (*(volatile uint32_t *)(FLASH_NS_BASE + 0x20))
#define FLASH_NS_CR          (*(volatile uint32_t *)(FLASH_NS_BASE + 0x28))



#else
/* Non-Secure only */
#define FLASH_BASE          (0x40022000)   /* RM0456 - Table 4 */
#define FLASH_NS_KEYR        (*(volatile uint32_t *)(FLASH_BASE + 0x08))
#define FLASH_NS_OPTKEYR     (*(volatile uint32_t *)(FLASH_BASE + 0x10))
#define FLASH_NS_SR          (*(volatile uint32_t *)(FLASH_BASE + 0x20))
#define FLASH_NS_CR          (*(volatile uint32_t *)(FLASH_BASE + 0x28))
#endif

/* Register values (for both secure and non secure registers) */
#define FLASH_SR_EOP                        (1 << 0)
#define FLASH_SR_OPERR                      (1 << 1)
#define FLASH_SR_PROGERR                    (1 << 3)
#define FLASH_SR_WRPERR                     (1 << 4)
#define FLASH_SR_PGAERR                     (1 << 5)
#define FLASH_SR_SIZERR                     (1 << 6)
#define FLASH_SR_PGSERR                     (1 << 7)
#define FLASH_SR_OPTWERR                    (1 << 13)
#define FLASH_SR_BSY                        (1 << 16)
#define FLASH_SR_WDW                        (1 << 17)
/* Flags that report a failed program or erase operation */
#define FLASH_SR_ERRORS     (FLASH_SR_OPERR | FLASH_SR_PROGERR | \
                             FLASH_SR_WRPERR | FLASH_SR_PGAERR | \
                             FLASH_SR_SIZERR | FLASH_SR_PGSERR)

#define FLASH_CR_PG                         (1 << 0)
#define FLASH_CR_PER                        (1 << 1)
#define FLASH_CR_MER1                       (1 << 2)
/* Page number selection:
 * Up to  31 pages: U535/U545
 * Up to 127 pages: U575/U585
 * Up to 255 pages: U59x/5Ax/5Fx/5Gx
 */
#define FLASH_CR_PNB_SHIFT                  3
#define FLASH_CR_PNB_MASK                   0xFF /* support up to 255 pages */
#define FLASH_CR_BKER                       (1 << 11)
#define FLASH_CR_MER2                       (1 << 15)
#define FLASH_CR_STRT                       (1 << 16)
#define FLASH_CR_OPTSTRT                    (1 << 17)
#define FLASH_CR_EOPIE                      (1 << 24)
#define FLASH_CR_ERRIE                      (1 << 25)
#define FLASH_CR_OBL_LAUNCH                 (1 << 27)
#define FLASH_CR_INV                        (1 << 29)
#define FLASH_CR_OPTLOCK                    (1 << 30)
#define FLASH_CR_LOCK                       (1 << 31)


#define FLASH_ACR           (*(volatile uint32_t *)(FLASH_BASE + 0x00))
#define FLASH_ACR_LATENCY_MASK              (0x0F)
#define FLASH_ACR_PRFTEN    (1<<8)

#define FLASH_OPTR          (*(volatile uint32_t *)(FLASH_BASE + 0x40))
#define FLASH_OPTR_DBANK     (1 << 21)
#define FLASH_OPTR_SWAP_BANK (1 << 20)

#define FLASHMEM_ADDRESS_SPACE    (0x08000000)
#define FLASH_PAGE_SIZE           (0x2000)      /* 8KB */
#define FLASH_BANK2_BASE          (FLASHMEM_ADDRESS_SPACE + \
                                   (STM32U5_FLASH_SIZE_MB * 0x80000)) /*!< Base address of Flash Bank2 */
/* Everything below the BOOT partition: wolfBoot, and with TrustZone also the
 * keyvault and NSC area */
#define BOOTLOADER_SIZE           (WOLFBOOT_PARTITION_BOOT_ADDRESS - \
                                   FLASHMEM_ADDRESS_SPACE)
#define BOOTLOADER_COPY_MEM_SIZE  FLASH_PAGE_SIZE
#define FLASH_TOP                 (FLASHMEM_ADDRESS_SPACE + \
                                   (STM32U5_FLASH_SIZE_MB * 0x100000) - 1) /*!< FLASH end address  */

#define FLASH_KEY1                            (0x45670123)
#define FLASH_KEY2                            (0xCDEF89AB)
#define FLASH_OPTKEY1                         (0x08192A3BU)
#define FLASH_OPTKEY2                         (0x4C5D6E7FU)

/* GPIO*/
#define GPIOC_BASE 0x52020800
#define GPIOD_BASE 0x52020C00
#define GPIOG_BASE 0x52021800
#define GPIOH_BASE 0x52021C00

#define GPIOC_SECCFGR (*(volatile uint32_t *)(GPIOC_BASE + 0x30))
#define GPIOD_SECCFGR (*(volatile uint32_t *)(GPIOD_BASE + 0x30))
#define GPIOG_SECCFGR (*(volatile uint32_t *)(GPIOG_BASE + 0x30))
#define GPIOH_SECCFGR (*(volatile uint32_t *)(GPIOH_BASE + 0x30))

#ifdef STM32_DISCOVERY
#define LED_BOOT_PIN (7) /* PH7 - Discovery - Green Led */
#define LED_USR_PIN (6)  /* PH6 - Discovery  - Red Led */
#else
#define LED_BOOT_PIN (7) /* PC7 - Nucleo-U575ZI-Q - Green Led */
#define LED_USR_PIN (2)  /* PG2 - Nucleo-U575ZI-Q - Red Led */
#endif

#define RCC_AHB2ENR1_CLOCK_ER (*(volatile uint32_t *)(RCC_BASE + 0x8C ))
#define GPIOC_AHB2ENR1_CLOCK_ER (1 << 2)
#define GPIOD_AHB2ENR1_CLOCK_ER (1 << 3)
#define GPIOG_AHB2ENR1_CLOCK_ER (1 << 6)
#define GPIOH_AHB2ENR1_CLOCK_ER (1 << 7)
#define TRNG_AHB2_CLOCK_ER      (1 << 18)

#define RCC_AHB2_CLOCK_ER RCC_AHB2ENR1_CLOCK_ER

/* UART */
#if (TZ_SECURE())
#define UART1 (0x50013800) /* USART1 - RM0456 - Table 4 */
#define GPIOA_BASE (0x52020000)
#else
#define UART1 (0x40013800) /* USART1 - RM0456 - Table 4 */
#define GPIOA_BASE (0x42020000)
#endif

#define UART_CR1(base) (*(volatile uint32_t *)((base) + 0x00))
#define UART_CR2(base) (*(volatile uint32_t *)((base) + 0x04))
#define UART_CR3(base) (*(volatile uint32_t *)((base) + 0x08))
#define UART_BRR(base) (*(volatile uint32_t *)((base) + 0x0c))
#define UART_ISR(base) (*(volatile uint32_t *)((base) + 0x1c))
#define UART_ICR(base) (*(volatile uint32_t *)((base) + 0x20))
#define UART_RDR(base) (*(volatile uint32_t *)((base) + 0x24))
#define UART_TDR(base) (*(volatile uint32_t *)((base) + 0x28))
#define UART_PRE(base) (*(volatile uint32_t *)((base) + 0x2C))

#define UART_CR1_UART_ENABLE    (1 << 0)
#define UART_CR1_OVER8          (1 << 15)
#define UART_CR1_SYMBOL_LEN     (1 << 12)
#define UART_CR1_PARITY_ENABLED (1 << 10)
#define UART_CR1_PARITY_ODD     (1 << 9)
#define UART_CR1_TX_ENABLE      (1 << 3)
#define UART_CR1_RX_ENABLE      (1 << 2)
#define UART_CR2_STOPBITS       (3 << 12)
#define UART_CR2_LINEN          (1 << 14)
#define UART_CR2_CLKEN          (1 << 11)
#define UART_CR3_HDSEL          (1 << 3)
#define UART_CR3_SCEN           (1 << 5)
#define UART_CR3_IREN           (1 << 1)
#define UART_ISR_TX_EMPTY       (1 << 7)
#define UART_ISR_TX_COMPLETE    (1 << 6)
#define UART_ISR_RX_NOTEMPTY    (1 << 5)
#define UART_EPE                (1 << 0)    /* Parity error */
#define UART_EFE                (1 << 1)    /* Framing error */
#define UART_ENE                (1 << 2)    /* Noise error */
#define UART_ORE                (1 << 3)    /* Overrun error */

#define UART1_APB2_CLOCK_ER_VAL (1 << 14) /* RM0456 - RCC_APB2ENR - USART1EN */
#define RCC_APB2ENR             (*(volatile uint32_t *)(RCC_BASE + 0xA4)) /* RM0456 - Table 108 */

#define RCC_CCIPR1              (*(volatile uint32_t *)(RCC_BASE + 0xE0)) /* RM0456 - 11.8.46 */
#define RCC_CCIPR1_USART1SEL_SHIFT (0)
#define RCC_CCIPR1_USART1SEL_MASK  (0x3)
#define RCC_CCIPR1_USART1SEL_HSI16 (0x2)

#define HSI16_FREQ (16000000)

/* USART1 pin configuration: PA9 (TX) / PA10 (RX), AF7.
 * Connected to the ST-LINK VCP on Nucleo-U575ZI-Q. */
#define UART1_PIN_AF 7
#define UART1_TX_PIN 9
#define UART1_RX_PIN 10

#define GPIOA_AHB2ENR1_CLOCK_ER (1 << 0)
#define GPIOA_MODE    (*(volatile uint32_t *)(GPIOA_BASE + 0x00))
#define GPIOA_AFL     (*(volatile uint32_t *)(GPIOA_BASE + 0x20))
#define GPIOA_AFH     (*(volatile uint32_t *)(GPIOA_BASE + 0x24))
#define GPIOA_SECCFGR (*(volatile uint32_t *)(GPIOA_BASE + 0x30))

/* Reset */
#define OPTR_SWAP_BANK (1 << 20)

#define AIRCR *(volatile uint32_t *)(0xE000ED0C)
#define AIRCR_VKEY        (0x05FA << 16)
#define AIRCR_SYSRESETREQ (1 << 2)

/* Cache */
#if (TZ_SECURE())
#define ICACHE_BASE          (0x50030400)   /* RM0456 - Table 4 */
#else
#define ICACHE_BASE          (0x40030400)   /* RM0456 - Table 4 */
#endif
#define ICACHE_CR    *(volatile uint32_t *)(ICACHE_BASE + 0x00)
#define ICACHE_CR_WAYSEL   (1 << 2)
#define ICACHE_CR_1WAY     0U               /* 1-way cache (direct mapped cache) */
#define ICACHE_CR_2WAYS    ICACHE_CR_WAYSEL /* 2-ways set associative cache */

#define ICACHE_CR_CACHEINV (1 << 1)
#define ICACHE_CR_CEN      (1 << 0)

#define ICACHE_SR    *(volatile uint32_t *)(ICACHE_BASE + 0x04)
#define ICACHE_SR_BUSYF    (1 << 0) /* busy flag */
#define ICACHE_SR_BSYENDF  (1 << 1) /* busy end flag */
#define ICACHE_SR_ERRF     (1 << 2) /* cache error flag */

void hal_cache_invalidate(void);
void hal_cache_enable(int way);
void hal_cache_disable(void);
