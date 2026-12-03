/* zynq.h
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

#ifndef _ZYNQMP_H_
#define _ZYNQMP_H_

#ifndef USE_BUILTIN_STARTUP
/* Macros needs for boot_aarch64_startup.S */

/* By default expect EL2 at startup */
#ifndef EL3_SECURE
#define EL3_SECURE     0
#endif
#ifndef EL2_HYPERVISOR
#define EL2_HYPERVISOR 1
#endif

/* Cache line size for Cortex-A53 (AArch64) */
#define CACHE_LINE_SIZE         64
/* Region size to flush before booting application */
#define APP_CACHE_FLUSH_SIZE    (1 * 1024 * 1024)  /* 1MB */
#ifndef EL1_NONSECURE
#define EL1_NONSECURE  0
#endif

#ifndef HYP_GUEST
/* ZEN Hypervisor guest format support */
#define HYP_GUEST      0
#endif

/* Floating Point Trap Enable */
#ifndef FPU_TRAP
#define FPU_TRAP       0
#endif

/* Errata: 855873: An eviction might overtake a cache clean operation */
#define CONFIG_ARM_ERRATA_855873 1

#define XPAR_PSU_DDR_0_S_AXI_BASEADDR 0x00000000
#define XPAR_PSU_DDR_0_S_AXI_HIGHADDR 0x7FFFFFFF
#define XPAR_PSU_DDR_1_S_AXI_BASEADDR 0x800000000
#define XPAR_PSU_DDR_1_S_AXI_HIGHADDR 0x87FFFFFFF

#endif /* USE_BUILTIN_STARTUP */


/* IOP System-level Control */
#define IOU_SLCR_BASE              0xFF180000
#define IOU_TAPDLY_BYPASS_ADDR     (IOU_SLCR_BASE + 0x390)
#define IOU_TAPDLY_BYPASS          (*((volatile uint32_t*)IOU_TAPDLY_BYPASS_ADDR))
#define IOU_TAPDLY_BYPASS_LQSPI_RX (1UL << 2) /* LQSPI Tap Delay Enable on Rx Clock signal. 0: enable. 1: disable (bypass tap delay). */

/* QSPI bare-metal driver */
/* Generic Quad-SPI */
#define QSPI_BASE          0xFF0F0000UL
#define LQSPI_EN           (*((volatile uint32_t*)(QSPI_BASE + 0x14)))  /* SPI enable: 0: disable the SPI, 1: enable the SPI */
#define GQSPI_CFG          (*((volatile uint32_t*)(QSPI_BASE + 0x100))) /* configuration register. */
#define GQSPI_ISR          (*((volatile uint32_t*)(QSPI_BASE + 0x104))) /* interrupt status register. */
#define GQSPI_IER          (*((volatile uint32_t*)(QSPI_BASE + 0x108))) /* interrupt enable register. */
#define GQSPI_IDR          (*((volatile uint32_t*)(QSPI_BASE + 0x10C))) /* interrupt disable register. */
#define GQSPI_IMR          (*((volatile uint32_t*)(QSPI_BASE + 0x110))) /* interrupt unmask register. */
#define GQSPI_EN           (*((volatile uint32_t*)(QSPI_BASE + 0x114))) /* enable register. */
#define GQSPI_TXD          (*((volatile uint32_t*)(QSPI_BASE + 0x11C))) /* TX data register. Keyhole addresses for the transmit data FIFO. */
#define GQSPI_RXD          (*((volatile uint32_t*)(QSPI_BASE + 0x120))) /* RX data register. */
#define GQSPI_TX_THRESH    (*((volatile uint32_t*)(QSPI_BASE + 0x128))) /* TXFIFO Threshold Level register: (bits 5:0) Defines the level at which the TX_FIFO_NOT_FULL interrupt is generated */
#define GQSPI_RX_THRESH    (*((volatile uint32_t*)(QSPI_BASE + 0x12C))) /* RXFIFO threshold level register: (bits 5:0) Defines the level at which the RX_FIFO_NOT_EMPTY interrupt is generated */
#define GQSPI_GPIO         (*((volatile uint32_t*)(QSPI_BASE + 0x130)))
#define GQSPI_LPBK_DLY_ADJ (*((volatile uint32_t*)(QSPI_BASE + 0x138))) /* adjusting the internal loopback clock delay for read data capturing */
#define GQSPI_GEN_FIFO     (*((volatile uint32_t*)(QSPI_BASE + 0x140))) /* generic FIFO data register. Keyhole addresses for the generic FIFO. */
#define GQSPI_SEL          (*((volatile uint32_t*)(QSPI_BASE + 0x144))) /* select register. */
#define GQSPI_FIFO_CTRL    (*((volatile uint32_t*)(QSPI_BASE + 0x14C))) /* FIFO control register. */
#define GQSPI_GF_THRESH    (*((volatile uint32_t*)(QSPI_BASE + 0x150))) /* generic FIFO threshold level register: (bits 4:0) Defines the level at which the GEN_FIFO_NOT_FULL interrupt is generated */
#define GQSPI_POLL_CFG     (*((volatile uint32_t*)(QSPI_BASE + 0x154))) /* poll configuration register */
#define GQSPI_P_TIMEOUT    (*((volatile uint32_t*)(QSPI_BASE + 0x158))) /* poll timeout register. */
#define GQSPI_XFER_STS     (*((volatile uint32_t*)(QSPI_BASE + 0x15C))) /* transfer status register. */
#define GQSPI_DATA_DLY_ADJ (*((volatile uint32_t*)(QSPI_BASE + 0x1F8))) /* adjusting the internal receive data delay for read data capturing */
#define GQSPI_MOD_ID       (*((volatile uint32_t*)(QSPI_BASE + 0x1FC)))
/* DMA Registers */
#define GQSPIDMA_DST       (*((volatile uint32_t*)(QSPI_BASE + 0x800))) /* Destination memory address for DMA stream -> memory data transfer */
#define GQSPIDMA_DST_MSB   (*((volatile uint32_t*)(QSPI_BASE + 0x828))) /* Destination memory address (MSBs) for DMA stream -> memory data transfer */
#define GQSPIDMA_SIZE      (*((volatile uint32_t*)(QSPI_BASE + 0x804))) /* DMA transfer payload for DMA stream -> memory data transfer */
#define GQSPIDMA_STS       (*((volatile uint32_t*)(QSPI_BASE + 0x808))) /* General DST DMA status */
#define GQSPIDMA_CTRL      (*((volatile uint32_t*)(QSPI_BASE + 0x80C))) /* General DST DMA control */
#define GQSPIDMA_ISR       (*((volatile uint32_t*)(QSPI_BASE + 0x814))) /* DST DMA interrupt status register */
#define GQSPIDMA_IER       (*((volatile uint32_t*)(QSPI_BASE + 0x818))) /* DST DMA interrupt enable */
#define GQSPIDMA_IDR       (*((volatile uint32_t*)(QSPI_BASE + 0x81C))) /* DST DMA interrupt disable */
#define GQSPIDMA_IMR       (*((volatile uint32_t*)(QSPI_BASE + 0x820))) /* DST DMA interrupt mask */
#define GQSPIDMA_CTRL2     (*((volatile uint32_t*)(QSPI_BASE + 0x824))) /* General DST DMA control register 2 */

#define GQSPI_LPBK_DLY_ADJ_USE_LPBK        (1UL << 5)
#define GQSPI_LPBK_DLY_ADJ_DIV0(x)         (((x) & 0x7) << 0)
#define GQSPI_LPBK_DLY_ADJ_DLY1(x)         (((x) & 0x3) << 3)
#define GQSPI_DATA_DLY_ADJ_USE_DATA_DLY    (1UL << 31)
#define GQSPI_DATA_DLY_ADJ_DATA_DLY_ADJ(x) (((x) & 0x7) << 28)

/* GQSPI Registers */
/* GQSPI_CFG: Configuration registers */
/* Clock Phase and Polarity. Only mode 3 and 0 are support (11b or 00b) */
#define GQSPI_CFG_CLK_POL             (1UL << 1) /* Clock polarity: 1: QSPI clock is quiescent high,            0: QSPI clock is quiescent low,                  */
#define GQSPI_CFG_CLK_PH              (1UL << 2) /* Clock phase:    1: QSPI clock is inactive outside the word, 0: QSPI clock is active outside the word */
/* 000: divide by 2,   001: divide by 4,  010: divide by 8,
   011: divide by 16,  100: divide by 32, 101: divide by 64,
   110: divide by 128, 111: divide by 256 */
#define GQSPI_CFG_BAUD_RATE_DIV_MASK  (7UL << 3)
#define GQSPI_CFG_BAUD_RATE_DIV(d)    ((d << 3) & GQSPI_CFG_BAUD_RATE_DIV_MASK)
#define GQSPI_CFG_WP_HOLD             (1UL << 19) /* If set, Holdb and WPn pins are actively driven by the qspi controller in 1-bit and 2-bit modes. */
#define GQSPI_CFG_EN_POLL_TIMEOUT     (1UL << 20) /* Poll Timeout Enable: 0: disable, 1: enable */
#define GQSPI_CFG_ENDIAN              (1UL << 26) /* Endian format transmit data register: 0: little endian, 1: big endian */
#define GQSPI_CFG_START_GEN_FIFO      (1UL << 28) /* Trigger Generic FIFO Command Execution: 0:disable executing requests, 1: enable executing requests */
#define GQSPI_CFG_GEN_FIFO_START_MODE (1UL << 29) /* Start mode of Generic FIFO: 0: Auto Start Mode, 1: Manual Start Mode */
#define GQSPI_CFG_MODE_EN_MASK        (3UL << 30) /* Flash memory interface mode control: 00: IO mode, 10: DMA mode */
#define GQSPI_CFG_MODE_EN(m)          ((m << 30) & GQSPI_CFG_MODE_EN_MASK)
#define GQSPI_CFG_MODE_EN_IO          GQSPI_CFG_MODE_EN(0)
#define GQSPI_CFG_MODE_EN_DMA         GQSPI_CFG_MODE_EN(2)

/* GQSPI_ISR / GQSPI_IER / GQSPI_IDR / GQSPI_IMR: Interrupt registers */
#define GQSPI_IXR_RX_FIFO_EMPTY     (1UL << 11)
#define GQSPI_IXR_GEN_FIFO_FULL     (1UL << 10)
#define GQSPI_IXR_GEN_FIFO_NOT_FULL (1UL <<  9)
#define GQSPI_IXR_TX_FIFO_EMPTY     (1UL <<  8)
#define GQSPI_IXR_GEN_FIFO_EMPTY    (1UL <<  7)
#define GQSPI_IXR_RX_FIFO_FULL      (1UL <<  5)
#define GQSPI_IXR_RX_FIFO_NOT_EMPTY (1UL <<  4)
#define GQSPI_IXR_TX_FIFO_FULL      (1UL <<  3)
#define GQSPI_IXR_TX_FIFO_NOT_FULL  (1UL <<  2)
#define GQSPI_IXR_POLL_TIME_EXPIRE  (1UL <<  1)

#define GQSPI_IXR_ALL_MASK (GQSPI_IXR_POLL_TIME_EXPIRE | GQSPI_IXR_TX_FIFO_NOT_FULL | \
    GQSPI_IXR_TX_FIFO_FULL | GQSPI_IXR_RX_FIFO_NOT_EMPTY | GQSPI_IXR_RX_FIFO_FULL | \
    GQSPI_IXR_TX_FIFO_EMPTY | GQSPI_IXR_GEN_FIFO_NOT_FULL | GQSPI_IXR_GEN_FIFO_FULL | \
    GQSPI_IXR_RX_FIFO_EMPTY)
#define GQSPI_ISR_WR_TO_CLR_MASK 0x00000002U

/* GQSPI_GEN_FIFO: FIFO data register */
/* bits 0-7: Length in bytes (except when GQSPI_GEN_FIFO_EXP_MASK is set length as 255 chunks) */
#define GQSPI_GEN_FIFO_IMM_MASK    (0xFFUL) /* Immediate Data Field */
#define GQSPI_GEN_FIFO_IMM(imm)    (imm & GQSPI_GEN_FIFO_IMM_MASK)
#define GQSPI_GEN_FIFO_DATA_XFER   (1UL << 8) /* Indicates IMM is size, otherwise byte is sent directly in IMM reg */
#define GQSPI_GEN_FIFO_EXP_MASK    (1UL << 9) /* Length is Exponent (length / 255) */
#define GQSPI_GEN_FIFO_MODE_MASK   (3UL << 10)
#define GQSPI_GEN_FIFO_MODE(m)     ((m << 10) & GQSPI_GEN_FIFO_MODE_MASK)
#define GQSPI_GEN_FIFO_MODE_SPI    GQSPI_GEN_FIFO_MODE(1)
#define GQSPI_GEN_FIFO_MODE_DSPI   GQSPI_GEN_FIFO_MODE(2)
#define GQSPI_GEN_FIFO_MODE_QSPI   GQSPI_GEN_FIFO_MODE(3)
#define GQSPI_GEN_FIFO_CS_MASK     (3UL << 12)
#define GQSPI_GEN_FIFO_CS(c)       ((c << 12) & GQSPI_GEN_FIFO_CS_MASK)
#define GQSPI_GEN_FIFO_CS_LOWER    GQSPI_GEN_FIFO_CS(1)
#define GQSPI_GEN_FIFO_CS_UPPER    GQSPI_GEN_FIFO_CS(2)
#define GQSPI_GEN_FIFO_CS_BOTH     GQSPI_GEN_FIFO_CS(3)
#define GQSPI_GEN_FIFO_BUS_MASK    (3UL << 14)
#define GQSPI_GEN_FIFO_BUS(b)      ((b << 14) & GQSPI_GEN_FIFO_BUS_MASK)
#define GQSPI_GEN_FIFO_BUS_LOW     GQSPI_GEN_FIFO_BUS(1)
#define GQSPI_GEN_FIFO_BUS_UP      GQSPI_GEN_FIFO_BUS(2)
#define GQSPI_GEN_FIFO_BUS_BOTH    GQSPI_GEN_FIFO_BUS(3)
#define GQSPI_GEN_FIFO_TX          (1UL << 16)
#define GQSPI_GEN_FIFO_RX          (1UL << 17)
#define GQSPI_GEN_FIFO_STRIPE      (1UL << 18) /* Stripe data across the lower and upper data buses. */
#define GQSPI_GEN_FIFO_POLL        (1UL << 19)

/* GQSPI_FIFO_CTRL */
#define GQSPI_FIFO_CTRL_RST_GEN_FIFO (1UL << 0)
#define GQSPI_FIFO_CTRL_RST_TX_FIFO  (1UL << 1)
#define GQSPI_FIFO_CTRL_RST_RX_FIFO  (1UL << 2)

/* GQSPIDMA_CTRL */
#define GQSPIDMA_CTRL_DEF  0x403FFA00UL
#define GQSPIDMA_CTRL2_DEF 0x081BFFF8UL

/* GQSPIDMA_STS */
#define GQSPIDMA_STS_WTC   (7UL << 13)
#define GQSPIDMA_STS_BUSY  (1UL << 0)

/* GQSPIDMA_ISR */
#define GQSPIDMA_ISR_DONE      0x02
#define GQSPIDMA_ISR_ALL_MASK  0xFEU

/* QSPI Configuration (bare-metal only) */
#ifndef GQSPI_CLK_REF
#define GQSPI_CLK_REF          125000000 /* QSPI Reference Clock */
#endif
#ifndef GQSPI_CLK_DIV
#define GQSPI_CLK_DIV          2 /* (QSPI_REF_CLK (125MHZ) / (2 << DIV) = BUS): 0=DIV2, 1=DIV4, 2=DIV8 */
#endif
#define GQSPI_CS_ASSERT_CLOCKS   5 /* CS Setup Time (tCSS) */
#define GQSPI_CS_DEASSERT_CLOCKS 4 /* CS Hold Time */

#define GQSPI_FIFO_WORD_SZ     4
#define QQSPI_DMA_ALIGN        64 /* L1 cache size */
/* Maximum bytes per GQSPI DMA transfer. The controller does not reliably
 * complete a single very large (>=128KB) DMA read into DDR on ZynqMP -- the
 * large chunk lands as zeros -- so cap each transfer and let the flash stream
 * continuously across multiple RX gen-FIFO entries. 32KB is well within the
 * working range and keeps the one-time boot read fast. */
#ifndef GQSPI_DMA_MAX_CHUNK
#define GQSPI_DMA_MAX_CHUNK    0x8000U
#endif
#ifndef GQSPI_DMA_TMPSZ
    /* Use larger of WOLFBOOT_SHA_BLOCK_SIZE or IMAGE_HEADER_SIZE */
    #if defined(WOLFBOOT_SHA_BLOCK_SIZE) && \
            WOLFBOOT_SHA_BLOCK_SIZE > IMAGE_HEADER_SIZE
        #define GQSPI_DMA_TMPSZ WOLFBOOT_SHA_BLOCK_SIZE
    #else
        #define GQSPI_DMA_TMPSZ IMAGE_HEADER_SIZE
    #endif
#endif
#define GQSPI_TIMEOUT_TRIES    100000
#define GQSPIDMA_TIMEOUT_TRIES 100000000
#define QSPI_FLASH_READY_TRIES 1000

/* QSPI Configuration */
#ifndef GQSPI_QSPI_MODE
#define GQSPI_QSPI_MODE        GQSPI_GEN_FIFO_MODE_QSPI
#endif
#ifndef GQPI_USE_DUAL_PARALLEL
#define GQPI_USE_DUAL_PARALLEL 1 /* 0=no stripe, 1=stripe */
#endif
#ifndef GQPI_USE_4BYTE_ADDR
#define GQPI_USE_4BYTE_ADDR    1
#endif
#ifndef GQSPI_DUMMY_READ
#define GQSPI_DUMMY_READ       (8) /* Number of dummy clock cycles for reads */
#endif


/* Flash Parameters:
 * Micron Serial NOR Flash Memory 4K Sector Erase MT25QU512ABB
 * ZCU102 uses dual Parallel (stacked device 2*64MB)
 * MT25QU512 - Read FlashID: 20 BB 20 (64MB)
 * MT25QU01G - Read FlashID: 20 BB 21 (128MB)
 * MT25QU02G - Read FlashID: 20 BB 22 (256MB)
 */
#ifndef FLASH_PAGE_SIZE
    #if defined(GQPI_USE_DUAL_PARALLEL) && GQPI_USE_DUAL_PARALLEL == 1
        /* each flash page size is 256 bytes, for dual parallel double it */
        #define FLASH_PAGE_SIZE 512
    #else
        #define FLASH_PAGE_SIZE 256
    #endif
#endif


/* Flash Commands */
#define WRITE_ENABLE_CMD       0x06U
#define READ_SR_CMD            0x05U
#define WRITE_DISABLE_CMD      0x04U
#define READ_ID_CMD            0x9FU
#define MULTI_IO_READ_ID_CMD   0xAFU
#define READ_FSR_CMD           0x70U
#define ENTER_QSPI_MODE_CMD    0x35U
#define EXIT_QSPI_MODE_CMD     0xF5U
#define ENTER_4B_ADDR_MODE_CMD 0xB7U
#define EXIT_4B_ADDR_MODE_CMD  0xE9U

#define FAST_READ_CMD          0x0BU
#define DUAL_READ_CMD          0x3BU
#define QUAD_READ_CMD          0x6BU
#define FAST_READ_4B_CMD       0x0CU
#define DUAL_READ_4B_CMD       0x3CU
#define QUAD_READ_4B_CMD       0x6CU

#define PAGE_PROG_CMD          0x02U
#define DUAL_PROG_CMD          0xA2U
#define QUAD_PROG_CMD          0x22U
#define PAGE_PROG_4B_CMD       0x12U
#define DUAL_PROG_4B_CMD       0x12U
#define QUAD_PROG_4B_CMD       0x34U

#define SEC_ERASE_CMD          0xD8U
#define SEC_4K_ERASE_CMD       0x20U
#define RESET_ENABLE_CMD       0x66U
#define RESET_MEMORY_CMD       0x99U

#define WRITE_EN_MASK          0x02 /* 0=Write Enabled, 1=Disabled Write */
#define FLASH_READY_MASK       0x80 /* 0=Busy, 1=Ready */


/* Return Codes */
#define GQSPI_CODE_SUCCESS     0
#define GQSPI_CODE_FAILED      -100
#define GQSPI_CODE_TIMEOUT     -101



/* eFUSE support */
#define ZYNQMP_EFUSE_BASE       0xFFCC0000
#define ZYNQMP_EFUSE_STATUS     (ZYNQMP_EFUSE_BASE + 0x0008)
#define ZYNQMP_EFUSE_PUF_CHASH  (ZYNQMP_EFUSE_BASE + 0x1050)
/* 0x1054 is PUF_MISC: the 24-bit AUX field with the PUF control bits above
 * it, not a bare AUX register. */
#define ZYNQMP_EFUSE_PUF_MISC   (ZYNQMP_EFUSE_BASE + 0x1054)
#define ZYNQMP_EFUSE_PUF_MISC_REG_DIS    (1UL << 31) /* registration disabled for good */
#define ZYNQMP_EFUSE_PUF_MISC_SYN_WRLK   (1UL << 30) /* helper data locked from programming */
#define ZYNQMP_EFUSE_PUF_MISC_SYN_INVLD  (1UL << 29) /* eFuse helper data invalidated */
#define ZYNQMP_EFUSE_PUF_MISC_AUX_MASK   0x00FFFFFF
#define ZYNQMP_EFUSE_SEC_CTRL   (ZYNQMP_EFUSE_BASE + 0x1058)
#define ZYNQMP_EFUSE_PPK0_0     (ZYNQMP_EFUSE_BASE + 0x10A0)
#define ZYNQMP_EFUSE_PPK0_1     (ZYNQMP_EFUSE_BASE + 0x10A4)
#define ZYNQMP_EFUSE_PPK0_2     (ZYNQMP_EFUSE_BASE + 0x10A8)
#define ZYNQMP_EFUSE_PPK0_3     (ZYNQMP_EFUSE_BASE + 0x10AC)
#define ZYNQMP_EFUSE_PPK0_4     (ZYNQMP_EFUSE_BASE + 0x10B0)
#define ZYNQMP_EFUSE_PPK0_5     (ZYNQMP_EFUSE_BASE + 0x10B4)
#define ZYNQMP_EFUSE_PPK0_6     (ZYNQMP_EFUSE_BASE + 0x10B8)
#define ZYNQMP_EFUSE_PPK0_7     (ZYNQMP_EFUSE_BASE + 0x10BC)
#define ZYNQMP_EFUSE_PPK0_8     (ZYNQMP_EFUSE_BASE + 0x10C0)
#define ZYNQMP_EFUSE_PPK0_9     (ZYNQMP_EFUSE_BASE + 0x10C4)
#define ZYNQMP_EFUSE_PPK0_10    (ZYNQMP_EFUSE_BASE + 0x10C8)
#define ZYNQMP_EFUSE_PPK0_11    (ZYNQMP_EFUSE_BASE + 0x10CC)

/* eFUSE STATUS Registers */
#define ZYNQMP_EFUSE_STATUS_CACHE_DONE    (1UL << 5)
#define ZYNQMP_EFUSE_STATUS_CACHE_LOAD    (1UL << 4)

/* eFUSE SEC_CTRL Registers */
#define ZYNQMP_EFUSE_SEC_CTRL_PPK1_INVLD  (3UL  << 30) /* Revokes PPK1 */
#define ZYNQMP_EFUSE_SEC_CTRL_PPK1_WRLK   (1UL  << 29) /* Locks writing to PPK1 eFuses */
#define ZYNQMP_EFUSE_SEC_CTRL_PPK0_INVLD  (3UL  << 27) /* Revokes PPK0 */
#define ZYNQMP_EFUSE_SEC_CTRL_PPK0_WRLK   (1UL  << 26) /* Locks writing to PPK0 eFuses */
/* RSA_EN is SEC_CTRL[25:11], a redundant field: xilskey programs all 15 bits
 * and treats any bit as enabled, and 1.0/2.0 silicon uses only bits 24:25.
 * Programming any one of them enforces authenticated boot for good. */
#define ZYNQMP_EFUSE_SEC_CTRL_RSA_EN      (0x7FFFUL << 11) /* Enables RSA Authentication during boot. All boots must be authenticated */
#define ZYNQMP_EFUSE_SEC_CTRL_SEC_LOCK    (1UL  << 10) /* Disables the reboot into JTAG mode when doing a secure lockdown. */
#define ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS    (1UL  << 5)  /* Disables the JTAG controller. The only instructions available are BYPASS and IDCODE. */
#define ZYNQMP_EFUSE_SEC_CTRL_ENC_ONLY    (1UL  << 2)  /* Requires all boots to be encrypted using the eFuse key. */
#define ZYNQMP_EFUSE_SEC_CTRL_BBRAM_DIS   (1UL  << 3)  /* Disables use of the AES key stored in BBRAM. */
#define ZYNQMP_EFUSE_SEC_CTRL_AES_WRLK    (1UL  << 1)  /* Locks writing to the AES key section of eFuse */
#define ZYNQMP_EFUSE_SEC_CTRL_AES_RDLK    (1UL  << 0)  /* Locks the AES key CRC check function */

/* PPK hash is SHA3-384, held in 12 consecutive eFuse cache words */
#define ZYNQMP_EFUSE_PPK0_WORDS  12

/* Fuses that remove a recovery path if programmed with a wrong or lost key:
 * every boot must then be signed (RSA_EN) or encrypted (ENC_ONLY), JTAG is
 * gone (JTAG_DIS, SEC_LOCK), a wrong key or hash can no longer be replaced
 * (the WRLK bits), the key in use is revoked (the INVLD bits), or the key
 * source itself is withdrawn (BBRAM_DIS). wolfBoot does not program these;
 * the write path rejects them. */
#define ZYNQMP_EFUSE_SEC_CTRL_BRICK_MASK ( \
    ZYNQMP_EFUSE_SEC_CTRL_PPK1_INVLD | ZYNQMP_EFUSE_SEC_CTRL_PPK1_WRLK | \
    ZYNQMP_EFUSE_SEC_CTRL_PPK0_INVLD | ZYNQMP_EFUSE_SEC_CTRL_PPK0_WRLK | \
    ZYNQMP_EFUSE_SEC_CTRL_RSA_EN     | ZYNQMP_EFUSE_SEC_CTRL_SEC_LOCK  | \
    ZYNQMP_EFUSE_SEC_CTRL_JTAG_DIS   | ZYNQMP_EFUSE_SEC_CTRL_ENC_ONLY  | \
    ZYNQMP_EFUSE_SEC_CTRL_BBRAM_DIS  | \
    ZYNQMP_EFUSE_SEC_CTRL_AES_WRLK   | ZYNQMP_EFUSE_SEC_CTRL_AES_RDLK)

/* eFuse controller (programming side). The cache registers above are the
 * read path; these drive the OTP itself. */
#define ZYNQMP_EFUSE_WR_LOCK     (ZYNQMP_EFUSE_BASE + 0x0000)
#define ZYNQMP_EFUSE_CFG         (ZYNQMP_EFUSE_BASE + 0x0004)
#define ZYNQMP_EFUSE_PGM_ADDR    (ZYNQMP_EFUSE_BASE + 0x000C)
#define ZYNQMP_EFUSE_TPGM        (ZYNQMP_EFUSE_BASE + 0x0018)
#define ZYNQMP_EFUSE_TRD         (ZYNQMP_EFUSE_BASE + 0x001C)
#define ZYNQMP_EFUSE_TSU_H_PS    (ZYNQMP_EFUSE_BASE + 0x0020)
#define ZYNQMP_EFUSE_TSU_H_PS_CS (ZYNQMP_EFUSE_BASE + 0x0024)
#define ZYNQMP_EFUSE_TSU_H_CS    (ZYNQMP_EFUSE_BASE + 0x002C)
#define ZYNQMP_EFUSE_ISR         (ZYNQMP_EFUSE_BASE + 0x0030)
#define ZYNQMP_EFUSE_CACHE_LOAD  (ZYNQMP_EFUSE_BASE + 0x0040)

#define ZYNQMP_EFUSE_WR_UNLOCK_VAL     0xDF0D
/* Writing the reset value back re-locks the controller */
#define ZYNQMP_EFUSE_WR_LOCK_VAL       0x0
#define ZYNQMP_EFUSE_CFG_CLK_SEL       (1UL << 0)
/* Gates the programming strobe; clear out of reset */
#define ZYNQMP_EFUSE_CFG_PGM_EN        (1UL << 1)
#define ZYNQMP_EFUSE_CFG_MARGIN_RD_SHIFT 2
#define ZYNQMP_EFUSE_CFG_MARGIN_RD_MASK  (3UL << 2)
#define ZYNQMP_EFUSE_CFG_MARGIN_2_RD   0x02
#define ZYNQMP_EFUSE_CACHE_LOAD_VAL    0x1

#define ZYNQMP_EFUSE_PGM_ADDR_PAGE_SHIFT 11
#define ZYNQMP_EFUSE_PGM_ADDR_ROW_SHIFT  5
#define ZYNQMP_EFUSE_PGM_ADDR_COL_MASK   0x1F
#define ZYNQMP_EFUSE_PGM_ADDR_ROW_MASK   0x3F
#define ZYNQMP_EFUSE_PGM_ADDR_PAGE_MASK  0x03

#define ZYNQMP_EFUSE_ISR_PGM_DONE      (1UL << 0)
#define ZYNQMP_EFUSE_ISR_PGM_ERR       (1UL << 1)

/* Row of SEC_CTRL in the OTP array, used to reject tier-D programming. This
 * is the programming coordinate (page 0, row 22); it is unrelated to the
 * cache-read offset 0x1058 the state accessor uses. */
#define ZYNQMP_EFUSE_ROW_SEC_CTRL      22
#define ZYNQMP_EFUSE_PAGE_SEC_CTRL     0

/* T-bit pattern in STATUS. The controller only reads the array correctly when
 * all three are set, so it is checked before any programming strobe. */
#define ZYNQMP_EFUSE_STATUS_TBIT0      (1UL << 0)
#define ZYNQMP_EFUSE_STATUS_TBIT2      (1UL << 1)
#define ZYNQMP_EFUSE_STATUS_TBIT3      (1UL << 2)
#define ZYNQMP_EFUSE_STATUS_TBITS_ALL  (ZYNQMP_EFUSE_STATUS_TBIT0 | \
    ZYNQMP_EFUSE_STATUS_TBIT2 | ZYNQMP_EFUSE_STATUS_TBIT3)

/* PS_REF_CLK the controller timing derives from. Override per board. */
#ifndef ZYNQMP_PS_REF_CLK_HZ
#define ZYNQMP_PS_REF_CLK_HZ 33333000UL
#endif

/* ceil(a * F / d), integer only (no FP in the bootloader) */
#define ZYNQMP_EFUSE_TIMER(a, d) \
    (uint32_t)((((uint64_t)(a) * ZYNQMP_PS_REF_CLK_HZ) + ((d) - 1)) / (d))
#define ZYNQMP_EFUSE_TPGM_VAL        ZYNQMP_EFUSE_TIMER(5UL,  1000000UL)
#define ZYNQMP_EFUSE_TRD_VAL         ZYNQMP_EFUSE_TIMER(15UL, 100000000UL)
#define ZYNQMP_EFUSE_TSU_H_PS_VAL    ZYNQMP_EFUSE_TIMER(67UL, 1000000000UL)
#define ZYNQMP_EFUSE_TSU_H_PS_CS_VAL ZYNQMP_EFUSE_TIMER(46UL, 1000000000UL)
#define ZYNQMP_EFUSE_TSU_H_CS_VAL    ZYNQMP_EFUSE_TIMER(30UL, 1000000000UL)

/* PS SysMon. Data registers sit at base + PS block + channel * 4. Supply
 * channels read 0 until the sequencer is configured, so these are only
 * meaningful on a booted system. */
#define ZYNQMP_SYSMON_BASE       0xFFA50000
#define ZYNQMP_SYSMON_PS_OFFSET  0x0800
#define ZYNQMP_SYSMON_CH_TEMP        0
#define ZYNQMP_SYSMON_CH_VCC_PSINTLP 1
#define ZYNQMP_SYSMON_CH_VCC_PSAUX   6

/* raw = V * 65536 / 3.0, expressed in millivolts with integer math */
#define ZYNQMP_SYSMON_MV_TO_RAW(mv) \
    (uint32_t)(((uint64_t)(mv) * 65536UL) / 3000UL)
/* raw = ((T + 280.23) * 65536) / 509.3140064, T in whole degrees C.
 * Scaled by 1000 so it stays integer; c may be negative. */
#define ZYNQMP_SYSMON_C_TO_RAW(c) \
    (uint32_t)(((((int64_t)(c) * 1000) + 280230) * 65536) / 509314)

/* Limits XilSKey enforces before any eFuse program */
#define ZYNQMP_EFUSE_TEMP_MIN_RAW        ZYNQMP_SYSMON_C_TO_RAW(-40)
#define ZYNQMP_EFUSE_TEMP_MAX_RAW        ZYNQMP_SYSMON_C_TO_RAW(125)
#define ZYNQMP_EFUSE_VCC_PSAUX_MIN_RAW   ZYNQMP_SYSMON_MV_TO_RAW(1620)
#define ZYNQMP_EFUSE_VCC_PSAUX_MAX_RAW   ZYNQMP_SYSMON_MV_TO_RAW(1980)
#define ZYNQMP_EFUSE_VCC_PSINTLP_MIN_RAW ZYNQMP_SYSMON_MV_TO_RAW(675)
#define ZYNQMP_EFUSE_VCC_PSINTLP_MAX_RAW ZYNQMP_SYSMON_MV_TO_RAW(935)

/* BBRAM support. Battery-backed 256-bit AES key store; the CSU selects it as
 * the device key when the boot header names BBRAM as the encryption key
 * source. Unlike the eFuse key this is erasable and re-programmable, and it
 * has no temperature or supply-voltage precondition. */
#define ZYNQMP_BBRAM_BASE        0xFFCD0000
#define ZYNQMP_BBRAM_STS         (ZYNQMP_BBRAM_BASE + 0x0000)
#define ZYNQMP_BBRAM_CTRL        (ZYNQMP_BBRAM_BASE + 0x0004)
#define ZYNQMP_BBRAM_PGM_MODE    (ZYNQMP_BBRAM_BASE + 0x0008)
#define ZYNQMP_BBRAM_AES_CRC     (ZYNQMP_BBRAM_BASE + 0x000C)
#define ZYNQMP_BBRAM_KEY_0       (ZYNQMP_BBRAM_BASE + 0x0010)

#define ZYNQMP_BBRAM_STS_PGM_MODE      (1UL << 0)
#define ZYNQMP_BBRAM_STS_ZEROIZED      (1UL << 4)
#define ZYNQMP_BBRAM_STS_AES_CRC_DONE  (1UL << 8)
#define ZYNQMP_BBRAM_STS_AES_CRC_PASS  (1UL << 9)

#define ZYNQMP_BBRAM_CTRL_ZEROIZE      (1UL << 0)

/* Written to PGM_MODE to enter programming mode; 0 leaves it */
#define ZYNQMP_BBRAM_PGM_MODE_MAGIC    0x757BDF0D

#define ZYNQMP_BBRAM_KEY_WORDS   8
#define ZYNQMP_BBRAM_KEY_SZ      (ZYNQMP_BBRAM_KEY_WORDS * (int)sizeof(uint32_t))

/* CRC-32C in reversed form, and the width of the row address folded in after
 * each key word (see zynqmp_bbram_key_crc) */
#define ZYNQMP_BBRAM_CRC_POLY      0x82F63B78
#define ZYNQMP_BBRAM_CRC_ROW_BITS  5

#define ZYNQMP_BBRAM_POLL_TRIES    100000

/* eFuse programming poll bound, kept separate from the BBRAM one so the two
 * features cannot retune each other. */
#define ZYNQMP_EFUSE_POLL_TRIES    100000


/* UART Support */
#define ZYNQMP_UART0_BASE  0xFF000000
#define ZYNQMP_UART1_BASE  0xFF010000

#define ZYNQMP_UART_CR          (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x00)))
#define ZYNQMP_UART_MR          (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x04)))
#define ZYNQMP_UART_IDR         (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x0C))) /* Interrupt Disable Register */
#define ZYNQMP_UART_ISR         (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x14))) /* Interrupt Status Register */
#define ZYNQMP_UART_RXTOUT      (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x1C)))
#define ZYNQMP_UART_RXWM        (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x20)))
#define ZYNQMP_UART_TXWM        (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x44)))
#define ZYNQMP_UART_SR          (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x2C)))
#define ZYNQMP_UART_FIFO        (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x30)))
#define ZYNQMP_UART_BR_GEN      (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x18))) /* 2 - 65535: baud_sample */
#define ZYNQMP_UART_BR_DIV      (*((volatile uint32_t*)(DEBUG_UART_BASE + 0x34))) /* 4 - 255: Baud rate */


/* UART Control Registers */
#define ZYNQMP_UART_CR_TX_DIS      0x00000020  /* TX disable */
#define ZYNQMP_UART_CR_TX_EN       0x00000010  /* TX enabled */
#define ZYNQMP_UART_CR_RX_DIS      0x00000008  /* RX disable */
#define ZYNQMP_UART_CR_RX_EN       0x00000004  /* RX enabled */
#define ZYNQMP_UART_CR_TXRST       0x00000002  /* TX logic reset */
#define ZYNQMP_UART_CR_RXRST       0x00000001  /* RX logic reset */

/* UART ISR Mask 0-13 bits */
#define ZYNQMP_UART_ISR_MASK       0x3FFF

/* UART Mode Registers */
#define ZYNQMP_UART_MR_PARITY_NONE 0x00000020  /* No parity */

/* UART Channel Status Register (read only) */
#define ZYNQMP_UART_SR_TXFULL   0x00000010U /* TX FIFO full */
#define ZYNQMP_UART_SR_TXEMPTY  0x00000008U /* TX FIFO empty */
#define ZYNQMP_UART_SR_RXFULL   0x00000004U /* RX FIFO full */
#define ZYNQMP_UART_SR_RXEMPTY  0x00000002U /* RX FIFO empty */

/* UART Configuration */
#if defined(DEBUG_UART_NUM) && DEBUG_UART_NUM == 0
    #define DEBUG_UART_BASE     ZYNQMP_UART0_BASE
#elif defined(DEBUG_UART_NUM) && DEBUG_UART_NUM == 1
    #define DEBUG_UART_BASE     ZYNQMP_UART1_BASE
#endif
#ifndef DEBUG_UART_BASE
    /* default to UART0 */
    #define DEBUG_UART_BASE     ZYNQMP_UART0_BASE
#endif

#ifndef UART_CLK_REF
    #define UART_CLK_REF        100000000
#endif

#ifndef DEBUG_UART_BAUD
    #define DEBUG_UART_BAUD     115200
    #define DEBUG_UART_DIV      6
#endif


#define GICD_BASE       0xF9010000
#define GICC_BASE       0xF9020000


/* Clock - Full Power Domain */
#define CRL_APB_BASE  0xFF5E0000UL
#define QSPI_REF_CTRL (*((volatile uint32_t*)(CRL_APB_BASE + 0x68)))

#define QSPI_REF_CTRL_SRCSEL_MASK   0x7
#define QSPI_REF_CTRL_SRCSEL(n)     ((n) & QSPI_REF_CTRL_SRCSEL_MASK)
#define QSPI_REF_CTRL_SRCSEL_IOPLL  QSPI_REF_CTRL_SRCSEL(0)
#define QSPI_REF_CTRL_SRCSEL_RPLL   QSPI_REF_CTRL_SRCSEL(2)
#define QSPI_REF_CTRL_SRCSEL_DPLL   QSPI_REF_CTRL_SRCSEL(3) /* DPLL_CLK_TO_LPD */

#define QSPI_REF_CTRL_DIVISOR0_MASK (0x3F << 8)
#define QSPI_REF_CTRL_DIVISOR0(n)   (((n) << 8) & QSPI_REF_CTRL_DIVISOR0_MASK)

#define QSPI_REF_CTRL_DIVISOR1_MASK (0x3F << 16)
#define QSPI_REF_CTRL_DIVISOR1(n)   (((n) << 16) & QSPI_REF_CTRL_DIVISOR1_MASK)

/* SD/SDHCI Controller Base Addresses */
#define ZYNQMP_SD0_BASE     0xFF160000UL
#define ZYNQMP_SD1_BASE     0xFF170000UL

/* SD/SDIO Reference Clock Control (CRL_APB) */
#define SDIO0_REF_CTRL      (*((volatile uint32_t*)(CRL_APB_BASE + 0x6C)))
#define SDIO1_REF_CTRL      (*((volatile uint32_t*)(CRL_APB_BASE + 0x70)))

/* SD/SDIO Reset Control (CRL_APB RST_LPD_IOU2) */
#define RST_LPD_IOU2        (*((volatile uint32_t*)(CRL_APB_BASE + 0x0238)))
#define RST_LPD_IOU2_SDIO0  (1UL << 5)
#define RST_LPD_IOU2_SDIO1  (1UL << 6)

/* IOU_SLCR SD Configuration (feeds into SDHCI Capabilities register) */
#define IOU_SLCR_SD_CONFIG_REG2  (*((volatile uint32_t*)(IOU_SLCR_BASE + 0x320)))
/* SD1 Slot Type: 00=Removable, 01=Embedded, 10=Shared Bus */
#define SD_CONFIG_REG2_SD1_SLOTTYPE_SHIFT  28
#define SD_CONFIG_REG2_SD1_SLOTTYPE_MASK   0x30000000UL
/* SD0 Slot Type */
#define SD_CONFIG_REG2_SD0_SLOTTYPE_SHIFT  12
#define SD_CONFIG_REG2_SD0_SLOTTYPE_MASK   0x00003000UL


#ifdef WOLFBOOT_ZYNQMP_PHY_INIT
/* Ethernet PHY init over the GEM MDIO management interface.
 *
 * wolfBoot has no Ethernet stack; this brings up only the MDIO management
 * plane so a board-specific register sequence (normally run from U-Boot's
 * "mii"/"mw" commands) can configure the PHY before the OS starts. Every
 * magic value below is behind an #ifndef so a board can override it from
 * CFLAGS_EXTRA. Register layout mirrors the Cadence GEM driver in the
 * separate wolfIP project (src/port/amd/common/gem_regs.h there).
 *
 * The defaults target the ZCU102 on-board PHY (TI DP83867 at MDIO address
 * 0x0C on GEM3) and just read the PHY ID as a diagnostic.
 *
 * A board keeps its own values (GEM base, PHY address, PL poke, and the
 * ZYNQMP_PHY_INIT_STEPS sequence) in a small header and selects it with one
 * config line, which keeps the efficient step array without editing this file:
 *   CFLAGS_EXTRA+=-DZYNQMP_PHY_INIT_HEADER='"myboard_phy.h"'
 * That header just #defines the macros it wants to change; anything it omits
 * falls back to the ZCU102 defaults below. Individual scalars can also be set
 * directly with -D. Where the PHY sits behind the PL, the boot image must
 * include the FPGA bitstream so the FSBL configures it before this runs,
 * otherwise the transactions are no-ops. */

#ifdef ZYNQMP_PHY_INIT_HEADER
#include ZYNQMP_PHY_INIT_HEADER
#endif

/* GEM instance used for MDIO. Default is GEM3 (ZCU102 on-board PHY). */
#ifndef ZYNQMP_GEM_BASE
#define ZYNQMP_GEM_BASE     0xFF0E0000UL   /* GEM3 */
#endif
#define GEM_NWCTRL          (*((volatile uint32_t*)(ZYNQMP_GEM_BASE + 0x000)))
#define GEM_NWCFG           (*((volatile uint32_t*)(ZYNQMP_GEM_BASE + 0x004)))
#define GEM_NWSR            (*((volatile uint32_t*)(ZYNQMP_GEM_BASE + 0x008)))
#define GEM_PHYMNTNC        (*((volatile uint32_t*)(ZYNQMP_GEM_BASE + 0x034)))

#define GEM_NWCTRL_MDEN         (1UL << 4)  /* enable MDIO management port */
#define GEM_NWSR_PHY_IDLE       (1UL << 2)  /* MDIO logic idle */
#define GEM_NWCFG_MDCDIV_SHIFT  18          /* NWCFG[20:18] MDC clock divisor */
#define GEM_PHYMNTNC_CLAUSE22   0x40020000UL
#define GEM_PHYMNTNC_OP_R       (2UL << 28)
#define GEM_PHYMNTNC_OP_W       (1UL << 28)

/* MDC divisor selector. 5 => pclk/96, keeping MDC below the 2.5 MHz max. */
#ifndef ZYNQMP_GEM_MDC_DIV
#define ZYNQMP_GEM_MDC_DIV      5
#endif

/* PHY MDIO address (clause-22). Default 0x0C = ZCU102 on-board DP83867. */
#ifndef ZYNQMP_PHY_ADDR
#define ZYNQMP_PHY_ADDR         0x0C
#endif

/* Optional PL register address poked by a ZYNQMP_PHY_OP_GPIO step. Default 0
 * disables the poke (ZCU102 has no such register). A board can set this to its
 * own PL address; note a PL address only responds once the FPGA bitstream is
 * loaded. */
#ifndef ZYNQMP_PHY_GPIO_ADDR
#define ZYNQMP_PHY_GPIO_ADDR    0
#endif

/* Op codes for the configurable init sequence. */
#define ZYNQMP_PHY_OP_GPIO      0   /* write arg1 to ZYNQMP_PHY_GPIO_ADDR */
#define ZYNQMP_PHY_OP_WR        1   /* MDIO write: reg=arg0, val=arg1 */
#define ZYNQMP_PHY_OP_RD        2   /* MDIO read:  reg=arg0 (arg1 ignored) */
#define ZYNQMP_PHY_OP_DELAY     3   /* delay arg1 ms, max 65535 (arg0
                                     * ignored); e.g. PHY reset settle */

/* Default sequence: read the PHY ID registers (2, 3) as a diagnostic. With
 * DEBUG_UART=1 this prints the ID and confirms MDIO reached the PHY. Override
 * ZYNQMP_PHY_INIT_STEPS with {op, arg0, arg1} rows to replay a board's own
 * "mii"/"mw" sequence (ZYNQMP_PHY_OP_WR writes, then an optional
 * ZYNQMP_PHY_OP_GPIO poke of ZYNQMP_PHY_GPIO_ADDR). */
#ifndef ZYNQMP_PHY_INIT_STEPS
#define ZYNQMP_PHY_INIT_STEPS \
    { ZYNQMP_PHY_OP_RD,   0x02, 0 }, \
    { ZYNQMP_PHY_OP_RD,   0x03, 0 }
#endif
#endif /* WOLFBOOT_ZYNQMP_PHY_INIT */


/* Configuration Security Unit (CSU) */
/* Triple-Dedundant MicroBlaze processor */
/* 128 KB CSU ROM (immutable) */
/* 32 KB CSU RAM (with ECC) */
/* Internal clock source */
/* CSU must be called through PMUFW. */
/* PMUFW must be built with SECURE_ACCESS_VAL=1 */
#define CSU_BASE          0xFFCA0000UL

#define CSU_STATUS        (CSU_BASE + 0x0000U)
#define CSU_STATUS_BOOT_ENC  (1 << 1)
#define CSU_STATUS_BOOT_AUTH (1 << 0)

/* See JTAG IDCODE in TRM */
#define CSU_IDCODE        (CSU_BASE + 0x0040U)
/* 2473_8093h=ZU9EG */
/* 1471_1093h=ZU2CG/EG */

#define CSU_VERSION       (CSU_BASE + 0x0044U)
/* 0: XCZU9EG-ES1,
 * 1: XCZU3EG-ES1, XCZU15EG-ES1,
 * 2: XCZU7EV-ES1, XCZU9EG-ES2, XCZU19EG-ES1,
 * 3: All devices as of October 2017 (Production Level) */
#define CSU_VERSION_MASK  0xF

#define CSU_TAMPER_STATUS (CSU_BASE + 0x5000U)
#define CSU_TAMPER_TRIG   (CSU_BASE + 0x0014U) /* set =1 to trigger tamber event for testing */

/* SSS - Secure Stream Switch */
#define CSU_SSS_CFG           (CSU_BASE + 0x0008U)
#define CSU_SSS_CFG_PCAP_MASK 0x0000000FU
#define CSU_SSS_CFG_PCAP(n)   (((n) << 0) & CSU_SSS_CFG_PCAP_MASK)
#define CSU_SSS_CFG_DMA_MASK  0x000000F0U
#define CSU_SSS_CFG_DMA(n)    (((n) << 4) & CSU_SSS_CFG_DMA_MASK)
#define CSU_SSS_CFG_AES_MASK  0x00000F00U
#define CSU_SSS_CFG_AES(n)    (((n) << 8) & CSU_SSS_CFG_AES_MASK)
#define CSU_SSS_CFG_SHA_MASK  0x0000F000U
#define CSU_SSS_CFG_SHA(n)    (((n) << 12) & CSU_SSS_CFG_SHA_MASK)
/* Data Sources */
#define CSU_SSS_CFG_SRC_NONE  0x0
#define CSU_SSS_CFG_SRC_PCAP  0x3 /* Processor Configuration Access Port */
#define CSU_SSS_CFG_SRC_DMA   0x5
#define CSU_SSS_CFG_SRC_AES   0xA

/* AES-GCM 256-bit */
#define CSU_AES_STATUS    (CSU_BASE + 0x1000U)
#define CSU_AES_KEY_SRC   (CSU_BASE + 0x1004U) /* AES key source selection */
#define CSU_AES_KEY_LOAD  (CSU_BASE + 0x1008U) /* Loads the key selected by AES_KEY_SRC into the AES (self clearing) */
#define CSU_AES_START_MSG (CSU_BASE + 0x100CU) /* Starts the decryption process. The IV must be loaded before the AES will decrypt a payload (self clearing) */
#define CSU_AES_RESET     (CSU_BASE + 0x1010U)
#define CSU_AES_KEY_CLEAR (CSU_BASE + 0x1014U)
#define CSU_AES_CFG       (CSU_BASE + 0x1018U) /* 0=Dec, 1=Enc */
/* AES-GCM engine sizes (Xilinx CSU): 16-byte IV block and 16-byte GCM tag,
 * and a 256-bit key held as eight 32-bit words. */
#define CSU_AES_IV_SZ      16
#define CSU_AES_GCM_TAG_SZ 16
#define CSU_AES_KEY_SZ     32
#define CSU_AES_KUP_WR    (CSU_BASE + 0x101CU)
/* Route AES output straight into the KUP (and IV) registers instead of
 * memory. This is how a black key is unwrapped without the red key ever
 * being visible to software. */
#define CSU_AES_KUP_WR_KEY       (1UL << 0)
#define CSU_AES_KUP_WR_IV        (1UL << 1)
#define CSU_AES_KUP       (CSU_BASE + 0x1020U) /* 32 bytes - through 0x40 */
#define CSU_AES_IV        (CSU_BASE + 0x1040U) /* 16 bytes - through 0x50 */

#define CSU_AES_STATUS_OKR_ZEROED     (1 << 11)
#define CSU_AES_STATUS_BOOT_ZEROED    (1 << 10)
#define CSU_AES_STATUS_KUP_ZEROED     (1 << 9)
#define CSU_AES_STATUS_AES_KEY_ZEROED (1 << 8)
#define CSU_AES_STATUS_KEY_INIT_DONE  (1 << 4)
#define CSU_AES_STATUS_GCM_TAG_PASS   (1 << 3)
#define CSU_AES_STATUS_DONE           (1 << 2)
#define CSU_AES_STATUS_READY          (1 << 1)
#define CSU_AES_STATUS_BUSY           (1 << 0)

#define CSU_AES_KEY_SRC_DEVICE_KEY    1 /* Device key is selected and locked by the CSU ROM during boot */
#define CSU_AES_KEY_SRC_KUP           0 /* User provided key source */

#define CSU_AES_KEY_CLEAR_KUP         (1 << 1) /* Zeroize KUP key */
#define CSU_AES_KEY_CLEAR_EXP         (1 << 0) /* Zeroize expanded key */

#define CSU_AES_CFG_DEC 0
#define CSU_AES_CFG_ENC 1


/* PUF */
#define CSU_PUF_CMD     (CSU_BASE + 0x4000U)
#define CSU_PUF_CFG0    (CSU_BASE + 0x4004U)
#define CSU_PUF_CFG1    (CSU_BASE + 0x4008U)
#define CSU_PUF_SHUTTER (CSU_BASE + 0x400CU)
#define CSU_PUF_STATUS  (CSU_BASE + 0x4010U)
#define CSU_PUF_DBG     (CSU_BASE + 0x4014U)
#define CSU_PUF_WORD    (CSU_BASE + 0x4018U)

#define CSU_PUF_CMD_CLEAR        0x6 /* Clear PUF status */
#define CSU_PUF_CMD_STATUS       0x5 /* Read out regeneration status */
#define CSU_PUF_CMD_REGENERATION 0x4 /* Key regeneration */
#define CSU_PUF_CMD_REGISTRATION 0x1 /* Key registration */

#define CSU_PUF_CFG0_INIT        0x2
#define CSU_PUF_CFG1_INIT        0x0C230090U /* 4K */
#define CSU_PUF_SHUTTER_INIT     0x00100005E

#define CSU_PUF_STATUS_OVERFLOW_MASK    (0x3U << 28)     /* Overflow, if bits are not 0. Reduce SHUT[SOPEN] value. */
#define CSU_PUF_STATUS_AUX_MASK         (0xFFFFFFU << 4) /* During provisioning, auxiliary sundrome bits are stored here and must be written to the eFuse or boot image. */
#define CSU_PUF_STATUS_KEY_RDY_MASK     (0x1U << 3)      /* Indicates that the key is ready */
#define CSU_PUF_STATUS_KEY_ZERO_MASK    (0x1U << 1)      /* Indicates that the PUF key has been zeroized */
#define CSU_PUF_STATUS_SYN_WRD_RDY_MASK (0x1U << 0)      /* Indicates a syndrome word is ready in the PUF_WORD register */

/* SHA3 */
#define CSU_SHA_START  (CSU_BASE + 0x2000U)
#define CSU_SHA_RESET  (CSU_BASE + 0x2004U)
#define CSU_SHA_DONE   (CSU_BASE + 0x2008U)
#define CSU_SHA_DIGEST (CSU_BASE + 0x2010U) /* 48 bytes (through 0x40) */
#define CSU_SHA_START  (CSU_BASE + 0x2000U)
#define CSU_SHA_START  (CSU_BASE + 0x2000U)

/* CSU DMA */
/* Addresses and sizes must be word aligned last two bits = 0 */
/* 128 x 32-bit data FIFO for each channel (two channels) */
#define CSUDMA_BASE(ch)     (0xFFC80000UL + (((ch) & 0x1) * 0x800))
#define CSUDMA_ADDR(ch)     (CSUDMA_BASE(ch) + 0x0000U) /* Mem address (lower 32-bits) */
#define CSUDMA_ADDR_MSB(ch) (CSUDMA_BASE(ch) + 0x0028U) /*             (upper 17 bits) */
#define CSUDMA_SIZE(ch)     (CSUDMA_BASE(ch) + 0x0004U) /* DMA transfer payload size */
#define CSUDMA_STS(ch)      (CSUDMA_BASE(ch) + 0x0008U)
#define CSUDMA_CTRL(ch)     (CSUDMA_BASE(ch) + 0x000CU)
#define CSUDMA_CTRL2(ch)    (CSUDMA_BASE(ch) + 0x0024U)
#define CSUDMA_CRC(ch)      (CSUDMA_BASE(ch) + 0x0010U)
#define CSUDMA_ISTS(ch)     (CSUDMA_BASE(ch) + 0x0014U)
#define CSUDMA_IEN(ch)      (CSUDMA_BASE(ch) + 0x0018U)
#define CSUDMA_IDIS(ch)     (CSUDMA_BASE(ch) + 0x001CU)
#define CSUDMA_IMASK(ch)    (CSUDMA_BASE(ch) + 0x0020U)

#define CSUDMA_SIZE_LAST_WORD     (1 << 0)

#define CSUDMA_STS_DONE_CNT       (0x07 << 13)
#define CSUDMA_STS_SRC_FIFO_LEVEL (0xFF << 5)
#define CSUDMA_STS_RD_OUTSTANDING (0x0F << 1)
#define CSUDMA_STS_BUSY           (0x01 << 0)

#define CSUDMA_CTRL_FIFO_THRESH_MASK (0xF << 2)
#define CSUDMA_CTRL_FIFO_THRESH(n)   (((n) << 2) & CSUDMA_CTRL_FIFO_THRESH_MASK)
#define CSUDMA_CTRL_TIMEOUT_VAL_MASK (0xFFF << 10)
#define CSUDMA_CTRL_TIMEOUT_VAL(n)   (((n) << 10) & CSUDMA_CTRL_TIMEOUT_VAL_MASK)
#define CSUDMA_CTRL_ENDIANNESS       (1 << 23)
#define CSUDMA_CTRL_AXI_BRST_TYPE    (1 << 22)

#define CSUDMA_CTRL2_ARCACHE_MASK       (0x7 << 24)
#define CSUDMA_CTRL2_ARCACHE(n)         (((n) << 24) & CSUDMA_CTRL2_ARCACHE_MASK)
#define CSUDMA_CTRL2_ROUTE_BIT          (1 << 23)
#define CSUDMA_CTRL2_TIMEOUT_EN         (1 << 22)
#define CSUDMA_CTRL2_TIMEOUT_PRE_MASK   (0xFFF << 4)
#define CSUDMA_CTRL2_TIMEOUT_PRE(n)     (((n) << 4) & CSUDMA_CTRL2_TIMEOUT_PRE_MASK)
#define CSUDMA_CTRL2_MAX_OUTS_CMDS_MASK (0xF << 0)
#define CSUDMA_CTRL2_MAX_OUTS_CMDS(n)   (((n) << 0) & CSUDMA_CTRL2_MAX_OUTS_CMDS_MASK)

#define CSUDMA_ISR_INVALID_APB  (1 << 6)
#define CSUDMA_ISR_THRESH_HIT   (1 << 5)
#define CSUDMA_ISR_TIMEOUT_MEM  (1 << 4)
#define CSUDMA_ISR_TIMEOUT_STRM (1 << 3)
#define CSUDMA_ISR_AXI_RDERR    (1 << 2)
#define CSUDMA_ISR_DONE         (1 << 1)
#define CSUDMA_ISR_MEM_DONE     (1 << 0)

/* CSU DMA Channels */
#define CSUDMA_CH_SRC 0
#define CSUDMA_CH_DST 1

/* CSU JTAG */
#define CSU_JTAG_CHAIN_CFG    (CSU_BASE + 0x0030U)
#define CSU_JTAG_CHAIN_STATUS (CSU_BASE + 0x0034U)
#define CSU_JTAG_SEC          (CSU_BASE + 0x0038U)
#define CSU_JTAG_DAP_CFG      (CSU_BASE + 0x003CU)

#define CSU_PCAP_PROG         (CSU_BASE + 0x3000U)

/* Clock and Reset Control */
#define CRL_APB_BASE 0xFF5E0000UL
#define CRL_APB_DBG_LPD_CTRL (CRL_APB_BASE + 0x00B0U)
#define CRL_APB_RST_LPD_DBG  (CRL_APB_BASE + 0x0240U)

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <stddef.h>

/* 2MB: the smallest granule this translation table can re-attribute. */
#define ZYNQMP_L2_BLOCK_SHIFT 21
/* Four contiguous 512-entry tables covering 0x0-0xFFFFFFFF. */
#define ZYNQMP_L2_ENTRIES     2048

/* [start,end) to the inclusive 2MB block indices covering it. Split out so
 * it can be unit tested: these indices decide which physical blocks get
 * re-attributed. Returns 0, or -1 for an empty range or one past 4GB. */
static inline int zynqmp_l2_block_range(uint64_t start, uint64_t end,
    uint64_t* first, uint64_t* last)
{
    uint64_t f, l;

    if (end <= start || first == NULL || last == NULL) {
        return -1;
    }
    f = start >> ZYNQMP_L2_BLOCK_SHIFT;
    l = (end - 1) >> ZYNQMP_L2_BLOCK_SHIFT;
    if (l >= ZYNQMP_L2_ENTRIES) {
        return -1;
    }
    /* Only on success, so a caller that ignores the return does not act on
     * half-written indices. */
    *first = f;
    *last = l;
    return 0;
}

/* Device security state, and BBRAM AES key provisioning. Defined in hal/zynq.c
 * under WOLFBOOT_ZYNQMP_FSBL_SEC or WOLFBOOT_ZYNQMP_SEC_STATE, and
 * WOLFBOOT_ZYNQMP_BBRAM respectively. */
#if defined(WOLFBOOT_ZYNQMP_FSBL_SEC) || defined(WOLFBOOT_ZYNQMP_SEC_STATE)
void zynqmp_efuse_dump(void);
/* 0 when every bit in "required" is set in SEC_CTRL */
int zynqmp_sec_policy_check(uint32_t required);
#endif

#ifdef WOLFBOOT_ZYNQMP_EFUSE_WRITE
/* 0 when temperature and supplies are inside the programming window */
int zynqmp_efuse_prog_allowed(void);
/* True for the SEC_CTRL fuses that are never programmable */
/* Names a brick-class SEC_CTRL bit. The write path refuses the whole SEC_CTRL
 * row regardless, so this is a query rather than the gate. */
int zynqmp_efuse_is_brick_fuse(uint32_t page, uint32_t row, uint32_t col);
/* Burn one OTP bit. Rejects the brick-class SEC_CTRL fuses unconditionally;
 * without ZYNQMP_EFUSE_BURN it only reports what it would program. */
int zynqmp_efuse_write_bit(uint32_t page, uint32_t row, uint32_t col);
#ifdef WOLFBOOT_ZYNQMP_EFUSE_SELFTEST
int zynqmp_efuse_gate_test(void);
#endif
#endif

#ifdef WOLFBOOT_ZYNQMP_BBRAM
int zynqmp_bbram_status(uint32_t* sts);
int zynqmp_bbram_zeroize(void);
/* Programs and CRC-verifies in one step; the key cannot be read back */
int zynqmp_bbram_program(const uint8_t* key, uint32_t keySz);
void zynqmp_bbram_key_words(const uint8_t* key, uint32_t* words);
uint32_t zynqmp_bbram_key_crc(const uint32_t* key);
#ifdef WOLFBOOT_ZYNQMP_BBRAM_SELFTEST
int zynqmp_bbram_test(void);
#endif
#endif

/* PUF / CSU key handling, defined in hal/zynq.c. */
#if defined(WOLFBOOT_ZYNQMP_CSU) || defined(WOLFBOOT_ZYNQMP_FSBL_SEC)
/* AES-GCM with a selectable key source; see hal/zynq.c for buffer sizes */
int csu_aes_ex(int enc, const uint8_t* iv, const uint8_t* in, uint8_t* out,
    uint32_t sz, int keySrc, const uint8_t* kupKey);
int csu_aes_key_zero(void);
#endif

#if (defined(WOLFBOOT_ZYNQMP_CSU) || defined(WOLFBOOT_ZYNQMP_FSBL_SEC)) && \
    (defined(CSU_PUF_ROT) || defined(WOLFBOOT_ZYNQMP_FSBL_SEC))
int csu_puf_register(uint32_t* syndrome, uint32_t* chash, uint32_t* aux);
/* Returns -1 when CHASH is zero (nothing to regenerate from) or unreadable,
 * and -2 when the command ran but no key arrived (KEY_RDY clear or OVERFLOW) */
int csu_puf_regeneration(void);
/* Unwrap a black key into the KUP. Needs a provisioned part; the recovered
 * key is never returned to the caller. The KUP routing and the tag-failure
 * zeroize are validated on a ZCU102; the PUF key source itself is not. */
int csu_puf_black_key_unwrap(const uint8_t* blackKey, const uint8_t* iv);
#endif

#endif /* !__ASSEMBLER__ */

#endif /* _ZYNQMP_H_ */
