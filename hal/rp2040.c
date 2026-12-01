/* rp2040.c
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

/* Raspberry Pi RP2040 (Pico, W5100S-EVB-Pico, ...), bare metal with no
 * pico-sdk dependency.
 *
 * The boot ROM loads the first 256 bytes of flash (the "boot2" second
 * stage, below) into RAM, checks its CRC32 and runs it. boot2 sets the SSI
 * controller up for execute-in-place and jumps to the wolfBoot vector
 * table that follows it at 0x10000100.
 *
 * Flash is erased and programmed with the boot ROM routines. They need XIP
 * switched off, so the one function that calls them runs from RAM with
 * interrupts masked and restores XIP with a RAM copy of boot2.
 *
 * The RP2040 has no secure boot and no OTP: the ROM runs whatever boot2
 * passes its checksum and always offers the USB loader. wolfBoot here
 * authenticates and rolls back firmware updates; it is not a hardware
 * root of trust.
 */

#include <stdint.h>
#include <string.h>
#include <image.h>
#include "hal.h"
#include "hal/rp2040.h"
#include "printf.h"

#ifndef RP2040_SYS_MHZ
#define RP2040_SYS_MHZ          125
#endif
#if (RP2040_SYS_MHZ != 12) && ((RP2040_SYS_MHZ < 63) || (RP2040_SYS_MHZ > 133))
#error "RP2040_SYS_MHZ must be 12 or 63..133 (PLL VCO range 750..1600 MHz)"
#endif
#if defined(RP2040_XIP_QUAD) && ((RP2040_XIP_QUAD < 2) || \
    (RP2040_XIP_QUAD > 65534) || ((RP2040_XIP_QUAD) & 1))
#error "RP2040_XIP_QUAD must be an even clk_sys divider from 2 to 65534"
#endif
#define RP2040_XOSC_MHZ         12UL
#define RP2040_SYS_HZ           ((uint32_t)RP2040_SYS_MHZ * 1000000UL)

#ifndef RP2040_UART_BAUD
#define RP2040_UART_BAUD        115200UL
#endif
#ifndef RP2040_UART_TX_PIN
#define RP2040_UART_TX_PIN      0
#endif
#ifndef RP2040_UART_RX_PIN
#define RP2040_UART_RX_PIN      1
#endif

/* Startup delay in units of 256 crystal cycles: about 1 ms at 12 MHz. */
#define XOSC_STARTUP_DELAY      47UL
/* VCO = 12 MHz * RP2040_SYS_MHZ, then /6 /2. */
#define PLL_POSTDIV1            6UL
#define PLL_POSTDIV2            2UL
#define CLOCK_WAIT_SPINS        2000000UL

#define RP2040_RAMCODE \
    __attribute__((used, noinline, section(".ramcode"), long_call))

#define WATCHDOG_CTRL           (RP2040_WATCHDOG_BASE + 0x00UL)
#define WATCHDOG_LOAD           (RP2040_WATCHDOG_BASE + 0x04UL)
#define WATCHDOG_SCRATCH1       (RP2040_WATCHDOG_BASE + 0x10UL)
#define WATCHDOG_CTRL_ENABLE    (1UL << 30)
#define WATCHDOG_CTRL_PAUSE_DBG (7UL << 24)
#define WATCHDOG_LOAD_MAX       0x00FFFFFFUL
#define PSM_WDSEL               0x40010008UL
/* Everything except the oscillators is reset by the watchdog. */
#define PSM_WDSEL_ALL           0x0001FFFCUL
#define BOOT_GUARD_MAGIC        0x77424744UL

/* Console text kept in the SRAM4 scratch bank, which neither wolfBoot's
 * nor the test application's linker script uses, so that the application
 * can read it back after the hand-off. */
#define RAM_LOG_BASE            0x20040000UL
#define RAM_LOG_SIZE            0x1000UL
#define RAM_LOG_MAGIC           0x474C4257UL
struct ram_log {
    uint32_t magic;
    uint32_t len;
    char text[RAM_LOG_SIZE - 2U * sizeof(uint32_t)];
};

/* Boot ROM: 16-bit pointers to the function table and its lookup routine. */
#define ROM_FUNC_TABLE_PTR      0x14UL
#define ROM_LOOKUP_PTR          0x18UL
#define ROM_CODE(a, b)          ((uint32_t)(a) | ((uint32_t)(b) << 8))

typedef void *(*rom_lookup_fn)(uint16_t *table, uint32_t code);
typedef void (*rom_void_fn)(void);
typedef void (*rom_erase_fn)(uint32_t off, uint32_t count,
    uint32_t block_size, uint8_t block_cmd);
typedef void (*rom_program_fn)(uint32_t off, const uint8_t *data,
    uint32_t count);
typedef void (*rom_usb_boot_fn)(uint32_t gpio_mask, uint32_t disable_mask);

static rom_void_fn rom_connect_internal_flash;
static rom_void_fn rom_flash_exit_xip;
static rom_erase_fn rom_flash_range_erase;
static rom_program_fn rom_flash_range_program;
static rom_void_fn rom_flash_flush_cache;
static uint32_t boot2_copy[RP2040_BOOT2_SIZE / sizeof(uint32_t)];
static uint8_t flash_buf[RP2040_FLASH_SECTOR_SIZE];
static int flash_ready;

#ifdef __WOLFBOOT
/* Second-stage boot for any SPI NOR flash: XIP with the plain 03h read
 * command (24-bit address, no dummy cycles), SCK = clk_sys / 4. Position
 * independent, because the ROM runs it from RAM. When entered from the ROM
 * (LR == 0) it starts the image at 0x10000100, otherwise it returns.
 * The last word is the CRC32 the ROM checks; after changing the code
 * recompute it with tools/scripts/rp2040/rp2040_uf2.py boot2-crc.
 */
__asm__(
    ".section .boot2, \"ax\"\n"
    ".syntax unified\n"
    ".thumb\n"
    ".thumb_func\n"
    ".global rp2040_boot2\n"
    "rp2040_boot2:\n"
    "    push  {lr}\n"
    "    ldr   r3, =0x18000000\n"       /* XIP_SSI_BASE */
    "    movs  r0, #0\n"
    "    str   r0, [r3, #0x08]\n"       /* SSIENR = 0 */
    "    movs  r1, #4\n"
    "    str   r1, [r3, #0x14]\n"       /* BAUDR = 4 */
    "    ldr   r1, =0x001F0300\n"       /* 32-bit frames, EEPROM-read mode */
    "    str   r1, [r3, #0x00]\n"       /* CTRLR0 */
    "    str   r0, [r3, #0x04]\n"       /* CTRLR1 = 0 */
    "    ldr   r1, =0x03000218\n"       /* cmd 03h, 8-bit cmd, 24-bit addr */
    "    ldr   r2, =0x180000F4\n"
    "    str   r1, [r2]\n"              /* SPI_CTRLR0 */
    "    movs  r1, #1\n"
    "    str   r1, [r3, #0x10]\n"       /* SER = 1 */
    "    str   r1, [r3, #0x08]\n"       /* SSIENR = 1 */
    "    pop   {r0}\n"
    "    cmp   r0, #0\n"
    "    beq   1f\n"
    "    bx    r0\n"
    "1:\n"
    "    ldr   r0, =0x10000100\n"
    "    ldr   r1, =0xE000ED08\n"       /* VTOR */
    "    str   r0, [r1]\n"
    "    ldr   r1, [r0, #0]\n"
    "    ldr   r2, [r0, #4]\n"
    "    msr   msp, r1\n"
    "    bx    r2\n"
    ".ltorg\n"
    ".org 252\n"
    ".word 0xBD6FA940\n"
    ".text\n"
);
#endif /* __WOLFBOOT */

static int wait_bits(uint32_t addr, uint32_t mask)
{
    uint32_t spins;

    for (spins = 0; spins < CLOCK_WAIT_SPINS; spins++) {
        if ((RP2040_REG(addr) & mask) == mask)
            return 1;
    }
    return 0;
}

static void reset_release(uint32_t bits)
{
    RP2040_REG_CLR(RESETS_RESET) = bits;
    (void)wait_bits(RESETS_RESET_DONE, bits);
}

static void clock_init(void)
{
    RP2040_REG(XOSC_STARTUP) = XOSC_STARTUP_DELAY;
    RP2040_REG(XOSC_CTRL) = XOSC_CTRL_ENABLE | XOSC_CTRL_1_15MHZ;
    if (!wait_bits(XOSC_STATUS, XOSC_STATUS_STABLE))
        return;

    RP2040_REG(CLK_REF_CTRL) = CLK_REF_SRC_XOSC;
    (void)wait_bits(CLK_REF_SELECTED, 1UL << CLK_REF_SRC_XOSC);
    RP2040_REG_CLR(CLK_SYS_CTRL) = CLK_SYS_SRC_AUX;
    (void)wait_bits(CLK_SYS_SELECTED, 1UL << 0);

#if RP2040_SYS_MHZ != 12
    RP2040_REG_SET(RESETS_RESET) = RESETS_PLL_SYS;
    reset_release(RESETS_PLL_SYS);
    RP2040_REG(PLL_CS) = 1UL;
    RP2040_REG(PLL_FBDIV_INT) = (uint32_t)RP2040_SYS_MHZ;
    RP2040_REG_CLR(PLL_PWR) = PLL_PWR_PD | PLL_PWR_VCOPD;
    if (wait_bits(PLL_CS, PLL_CS_LOCK)) {
        RP2040_REG(PLL_PRIM) = (PLL_POSTDIV1 << 16) | (PLL_POSTDIV2 << 12);
        RP2040_REG_CLR(PLL_PWR) = PLL_PWR_POSTDIVPD;
        RP2040_REG(CLK_SYS_CTRL) = 0UL;
        RP2040_REG(CLK_SYS_CTRL) = CLK_SYS_SRC_AUX;
        (void)wait_bits(CLK_SYS_SELECTED, 1UL << CLK_SYS_SRC_AUX);
    }
#endif

    RP2040_REG(CLK_PERI_CTRL) = 0UL;
    RP2040_REG(CLK_PERI_CTRL) = CLK_PERI_ENABLE;

    /* TIMER counts the watchdog tick: clk_ref / 12 = 1 MHz. */
    RP2040_REG(WATCHDOG_TICK) = WATCHDOG_TICK_ENABLE | RP2040_XOSC_MHZ;
    reset_release(RESETS_TIMER | RESETS_IO_BANK0 | RESETS_PADS_BANK0);
}

static void *rom_func(uint32_t code)
{
    volatile uintptr_t table_ptr = ROM_FUNC_TABLE_PTR;
    volatile uintptr_t lookup_ptr = ROM_LOOKUP_PTR;
    uint16_t *table;
    rom_lookup_fn lookup;

    table = (uint16_t *)(uintptr_t)(*(const uint16_t *)table_ptr);
    lookup = (rom_lookup_fn)(uintptr_t)(*(const uint16_t *)lookup_ptr);
    return lookup(table, code);
}

void rp2040_reset_to_usb_boot(void)
{
    rom_usb_boot_fn fn = (rom_usb_boot_fn)rom_func(ROM_CODE('U', 'B'));

    if (fn != NULL)
        fn(0, 0);
}

#if defined(RP2040_BOOT_GUARD) && defined(__WOLFBOOT)
/* Development aid for a board without a debug probe. The watchdog is armed
 * and a flag set in SCRATCH1; both are dropped just before the image is
 * started. If wolfBoot instead hangs or panics (no bootable image), the
 * watchdog resets the chip, the flag is still set, and wolfBoot hands over
 * to the boot ROM USB loader so a new image can be flashed. */
static void boot_guard_arm(void)
{
    if (RP2040_REG(WATCHDOG_SCRATCH1) == BOOT_GUARD_MAGIC) {
        RP2040_REG(WATCHDOG_SCRATCH1) = 0;
        rp2040_reset_to_usb_boot();
    }
    RP2040_REG(WATCHDOG_SCRATCH1) = BOOT_GUARD_MAGIC;
    RP2040_REG(PSM_WDSEL) = PSM_WDSEL_ALL;
    RP2040_REG(WATCHDOG_LOAD) = WATCHDOG_LOAD_MAX;
    RP2040_REG(WATCHDOG_CTRL) = WATCHDOG_CTRL_ENABLE | WATCHDOG_CTRL_PAUSE_DBG;
}

static void boot_guard_disarm(void)
{
    RP2040_REG_CLR(WATCHDOG_CTRL) = WATCHDOG_CTRL_ENABLE;
    RP2040_REG(WATCHDOG_SCRATCH1) = 0;
}

void wolfBoot_watchdog_feed(void)
{
    RP2040_REG(WATCHDOG_LOAD) = WATCHDOG_LOAD_MAX;
}
#endif /* RP2040_BOOT_GUARD && __WOLFBOOT */

#if defined(RP2040_XIP_QUAD) || defined(RP2040_BOOT_LOCK)
/* The second-stage boot leaves the flash in single-bit 03h read mode, which
 * every SPI NOR flash understands. RP2040_XIP_QUAD=n moves a W25Q-compatible
 * flash to Fast Read Quad I/O (EBh) in continuous read mode at clk_sys / n:
 * four data lines and no command byte per access. The application inherits
 * the mode. */
#define SSI_BASE            0x18000000UL
#define SSI_CTRLR0          (SSI_BASE + 0x00UL)
#define SSI_CTRLR1          (SSI_BASE + 0x04UL)
#define SSI_SSIENR          (SSI_BASE + 0x08UL)
#define SSI_SER             (SSI_BASE + 0x10UL)
#define SSI_BAUDR           (SSI_BASE + 0x14UL)
#define SSI_SR              (SSI_BASE + 0x28UL)
#define SSI_DR0             (SSI_BASE + 0x60UL)
#define SSI_RX_SAMPLE_DLY   (SSI_BASE + 0xF0UL)
#define SSI_SPI_CTRLR0      (SSI_BASE + 0xF4UL)

#define SSI_SR_BUSY         (1UL << 0)
#define SSI_SR_TFE          (1UL << 2)
#define SSI_SR_RFNE         (1UL << 3)

/* CTRLR0: frame format (21), data frame size - 1 (16), transfer mode (8) */
#define CTRLR0_STD_8BIT     (7UL << 16)
#define CTRLR0_QUAD_READ    ((2UL << 21) | (31UL << 16) | (3UL << 8))
#define CTRLR0_STD_READ     ((31UL << 16) | (3UL << 8))
/* SPI_CTRLR0: XIP command (24), wait cycles (11), instruction length (8),
 * address length in nibbles (2), transfer type (0) */
#define SPI_CTRLR0_ADDR32   (8UL << 2)
#define SPI_CTRLR0_INST8    (2UL << 8)
#define SPI_CTRLR0_WAIT4    (4UL << 11)
#define SPI_CTRLR0_CMD_STD_ADDR_QUAD  1UL
#define SPI_CTRLR0_ALL_QUAD           2UL
#define SPI_CTRLR0_CFG_MASK           0x00FFFFFFUL
/* 03h read as set up by the second-stage boot above */
#define SPI_CTRLR0_READ_03H 0x03000218UL
#define BAUDR_READ_03H      4UL

#define FLASH_CMD_READ_SR2  0x35UL
#endif /* RP2040_XIP_QUAD || RP2040_BOOT_LOCK */

#ifdef RP2040_XIP_QUAD
#define FLASH_SR2_QE        0x02UL
#define FLASH_CMD_QUAD_READ 0xEBUL
/* Mode bits after the address that keep the flash in continuous read. */
#define FLASH_MODE_CONTINUOUS 0xA0UL

/* Returns 0 in quad read mode. Returns -1, with the 03h mode restored,
 * when the flash does not have its Quad Enable bit set; that bit is
 * non-volatile and is deliberately not written here. */
static int RP2040_RAMCODE xip_quad(uint32_t baud_div)
{
    const uint32_t quad_xip = (FLASH_MODE_CONTINUOUS << 24) |
        SPI_CTRLR0_ADDR32 | SPI_CTRLR0_WAIT4 | SPI_CTRLR0_ALL_QUAD;
    uint32_t primask;
    uint32_t sr2;
    int ret = 0;

    /* Already there, as when wolfBoot made the switch before this image.
     * Running the sequence again would send a serial command to a flash
     * that expects quad address bits. The XIP command field reads back as
     * zero, so it is left out of the comparison. */
    if (RP2040_REG(SSI_CTRLR0) == CTRLR0_QUAD_READ &&
            (RP2040_REG(SSI_SPI_CTRLR0) & SPI_CTRLR0_CFG_MASK) ==
            (quad_xip & SPI_CTRLR0_CFG_MASK))
        return 0;

    __asm__ volatile("mrs %0, primask" : "=r"(primask));
    __asm__ volatile("cpsid i");

    RP2040_REG(SSI_SSIENR) = 0;
    RP2040_REG(SSI_SER) = 1;
    RP2040_REG(SSI_BAUDR) = baud_div;
    RP2040_REG(SSI_RX_SAMPLE_DLY) = 1;
    RP2040_REG(SSI_CTRLR0) = CTRLR0_STD_8BIT;
    RP2040_REG(SSI_SSIENR) = 1;
    RP2040_REG(SSI_DR0) = FLASH_CMD_READ_SR2;
    RP2040_REG(SSI_DR0) = 0;
    while ((RP2040_REG(SSI_SR) & (SSI_SR_TFE | SSI_SR_BUSY)) != SSI_SR_TFE)
        ;
    (void)RP2040_REG(SSI_DR0);
    sr2 = RP2040_REG(SSI_DR0) & 0xFFUL;

    RP2040_REG(SSI_SSIENR) = 0;
    if ((sr2 & FLASH_SR2_QE) == 0UL) {
        RP2040_REG(SSI_BAUDR) = BAUDR_READ_03H;
        RP2040_REG(SSI_RX_SAMPLE_DLY) = 0;
        RP2040_REG(SSI_CTRLR0) = CTRLR0_STD_READ;
        RP2040_REG(SSI_SPI_CTRLR0) = SPI_CTRLR0_READ_03H;
        ret = -1;
    }
    else {
        /* One read with the command byte puts the flash into continuous
         * read mode... */
        RP2040_REG(SSI_CTRLR0) = CTRLR0_QUAD_READ;
        RP2040_REG(SSI_CTRLR1) = 0;
        RP2040_REG(SSI_SPI_CTRLR0) = SPI_CTRLR0_ADDR32 | SPI_CTRLR0_INST8 |
            SPI_CTRLR0_WAIT4 | SPI_CTRLR0_CMD_STD_ADDR_QUAD;
        RP2040_REG(SSI_SSIENR) = 1;
        RP2040_REG(SSI_DR0) = FLASH_CMD_QUAD_READ;
        RP2040_REG(SSI_DR0) = FLASH_MODE_CONTINUOUS;
        while ((RP2040_REG(SSI_SR) & (SSI_SR_TFE | SSI_SR_BUSY)) !=
                SSI_SR_TFE)
            ;
        while ((RP2040_REG(SSI_SR) & SSI_SR_RFNE) != 0UL)
            (void)RP2040_REG(SSI_DR0);
        RP2040_REG(SSI_SSIENR) = 0;
        /* ...after which every XIP access is address and mode bits only. */
        RP2040_REG(SSI_SPI_CTRLR0) = quad_xip;
    }
    RP2040_REG(SSI_SSIENR) = 1;

    __asm__ volatile("msr primask, %0" : : "r"(primask));
    return ret;
}
#endif /* RP2040_XIP_QUAD */

static int flash_setup(void)
{
    if (flash_ready)
        return 0;
    rom_connect_internal_flash = (rom_void_fn)rom_func(ROM_CODE('I', 'F'));
    rom_flash_exit_xip = (rom_void_fn)rom_func(ROM_CODE('E', 'X'));
    rom_flash_range_erase = (rom_erase_fn)rom_func(ROM_CODE('R', 'E'));
    rom_flash_range_program = (rom_program_fn)rom_func(ROM_CODE('R', 'P'));
    rom_flash_flush_cache = (rom_void_fn)rom_func(ROM_CODE('F', 'C'));
    if (rom_connect_internal_flash == NULL || rom_flash_exit_xip == NULL ||
            rom_flash_range_erase == NULL ||
            rom_flash_range_program == NULL ||
            rom_flash_flush_cache == NULL)
        return -1;
    memcpy(boot2_copy, (const void *)RP2040_XIP_BASE, sizeof(boot2_copy));
    flash_ready = 1;
    return 0;
}

/* data == NULL erases [off, off + len), otherwise programs len bytes.
 * Nothing in flash may be touched between exit_xip and the boot2 call. */
static void RP2040_RAMCODE flash_op(uint32_t off, const uint8_t *data,
    uint32_t len)
{
    rom_void_fn enter_xip = (rom_void_fn)((uintptr_t)boot2_copy | 1U);
    uint32_t primask;

    __asm__ volatile("mrs %0, primask" : "=r"(primask));
    __asm__ volatile("cpsid i");
    rom_connect_internal_flash();
    rom_flash_exit_xip();
    if (data == NULL) {
        rom_flash_range_erase(off, len, RP2040_FLASH_BLOCK_SIZE,
            RP2040_FLASH_BLOCK_ERASE);
    }
    else {
        rom_flash_range_program(off, data, len);
    }
    rom_flash_flush_cache();
    enter_xip();
#ifdef RP2040_XIP_QUAD
    (void)xip_quad(RP2040_XIP_QUAD);
#endif
#if defined(RP2040_BOOT_GUARD) && defined(__WOLFBOOT)
    /* A long erase must not trip the boot guard. */
    RP2040_REG(WATCHDOG_LOAD) = WATCHDOG_LOAD_MAX;
#endif
    __asm__ volatile("msr primask, %0" : : "r"(primask));
}

#if defined(RP2040_BOOT_LOCK) && defined(__WOLFBOOT)
/* W25Q16JV status register protection (datasheet rev F, 7.1): SEC=0, TB=1,
 * BP=001 with CMP=0 write-protects 0x000000-0x00FFFF, the 64 KB that holds
 * wolfBoot and its public keys, and SRL then freezes the status registers
 * until the flash is power cycled. Both are written non-volatile: volatile
 * values are dropped by a flash software reset (66h, 99h), which any code
 * that can drive the QSPI interface can send. */
#define FLASH_CMD_WREN          0x06U
#define FLASH_CMD_READ_SR1      0x05U
#define FLASH_CMD_WRITE_SR1     0x01U
#define FLASH_CMD_WRITE_SR2     0x31U
#define FLASH_CMD_READ_SR3      0x15U
#define FLASH_CMD_WRITE_SR3     0x11U
#define FLASH_SR1_BUSY          0x01U
#define FLASH_SR1_PROTECT_MASK  0x7CU
#define FLASH_SR1_PROTECT_LOW64K 0x24U
#define FLASH_SR2_SRL           0x01U
#define FLASH_SR2_CMP           0x40U
/* WPS=1 selects the individual block locks, which 39h clears even with SRL
 * set, in place of the block protect bits. */
#define FLASH_SR3_WPS           0x04U
/* A status register write takes at most 15 ms (tW). */
#define FLASH_BUSY_POLLS        200000UL

static uint8_t lock_sr[3];

static uint8_t RP2040_RAMCODE ssi_cmd(uint8_t cmd, int len, uint8_t data)
{
    uint8_t rx = 0;

    RP2040_REG(SSI_DR0) = cmd;
    if (len > 1)
        RP2040_REG(SSI_DR0) = data;
    while ((RP2040_REG(SSI_SR) & (SSI_SR_TFE | SSI_SR_BUSY)) != SSI_SR_TFE)
        ;
    while ((RP2040_REG(SSI_SR) & SSI_SR_RFNE) != 0UL)
        rx = (uint8_t)RP2040_REG(SSI_DR0);
    return rx;
}

static void RP2040_RAMCODE ssi_write_sr(uint8_t cmd, uint8_t val)
{
    uint32_t i;

    (void)ssi_cmd(FLASH_CMD_WREN, 1, 0);
    (void)ssi_cmd(cmd, 2, val);
    for (i = 0; i < FLASH_BUSY_POLLS; i++) {
        if ((ssi_cmd(FLASH_CMD_READ_SR1, 2, 0) & FLASH_SR1_BUSY) == 0U)
            break;
    }
}

static void RP2040_RAMCODE boot_lock(void)
{
    rom_void_fn enter_xip = (rom_void_fn)((uintptr_t)boot2_copy | 1U);
    uint32_t primask;
    uint8_t sr1;
    uint8_t sr2;
    uint8_t sr3;

    __asm__ volatile("mrs %0, primask" : "=r"(primask));
    __asm__ volatile("cpsid i");
    rom_connect_internal_flash();
    rom_flash_exit_xip();
    RP2040_REG(SSI_SSIENR) = 0;
    RP2040_REG(SSI_SER) = 1;
    RP2040_REG(SSI_BAUDR) = BAUDR_READ_03H;
    RP2040_REG(SSI_CTRLR0) = CTRLR0_STD_8BIT;
    RP2040_REG(SSI_SSIENR) = 1;

    sr1 = ssi_cmd(FLASH_CMD_READ_SR1, 2, 0);
    sr2 = ssi_cmd(FLASH_CMD_READ_SR2, 2, 0);
    sr3 = ssi_cmd(FLASH_CMD_READ_SR3, 2, 0);
    /* SRL is still set after a warm reset; it clears at power-up. */
    if ((sr2 & FLASH_SR2_SRL) == 0U) {
        if ((sr3 & FLASH_SR3_WPS) != 0U)
            ssi_write_sr(FLASH_CMD_WRITE_SR3, (uint8_t)(sr3 & ~FLASH_SR3_WPS));
        if ((sr1 & FLASH_SR1_PROTECT_MASK) != FLASH_SR1_PROTECT_LOW64K) {
            ssi_write_sr(FLASH_CMD_WRITE_SR1, (uint8_t)((sr1 &
                ~FLASH_SR1_PROTECT_MASK) | FLASH_SR1_PROTECT_LOW64K));
        }
        /* Freeze the registers only once they read back as intended. */
        if ((ssi_cmd(FLASH_CMD_READ_SR1, 2, 0) & FLASH_SR1_PROTECT_MASK) ==
                FLASH_SR1_PROTECT_LOW64K &&
                (ssi_cmd(FLASH_CMD_READ_SR3, 2, 0) & FLASH_SR3_WPS) == 0U) {
            ssi_write_sr(FLASH_CMD_WRITE_SR2,
                (uint8_t)((sr2 & ~FLASH_SR2_CMP) | FLASH_SR2_SRL));
        }
    }
    lock_sr[0] = ssi_cmd(FLASH_CMD_READ_SR1, 2, 0);
    lock_sr[1] = ssi_cmd(FLASH_CMD_READ_SR2, 2, 0);
    lock_sr[2] = ssi_cmd(FLASH_CMD_READ_SR3, 2, 0);

    enter_xip();
#ifdef RP2040_XIP_QUAD
    (void)xip_quad(RP2040_XIP_QUAD);
#endif
    __asm__ volatile("msr primask, %0" : : "r"(primask));
}
#endif /* RP2040_BOOT_LOCK && __WOLFBOOT */

int hal_flash_write(uint32_t address, const uint8_t *data, int len)
{
    uint32_t off;
    uint32_t pad;
    uint32_t chunk;
    uint32_t total;

    if (len < 0 || address < RP2040_XIP_BASE || flash_setup() != 0)
        return -1;
    off = address - RP2040_XIP_BASE;
    while (len > 0) {
        /* The source may be in flash, so stage it in RAM first. Bytes of
         * the page outside the request stay 0xFF, which programs nothing. */
        pad = off & (RP2040_FLASH_PAGE_SIZE - 1UL);
        chunk = sizeof(flash_buf) - pad;
        if (chunk > (uint32_t)len)
            chunk = (uint32_t)len;
        total = (pad + chunk + RP2040_FLASH_PAGE_SIZE - 1UL) &
            ~(RP2040_FLASH_PAGE_SIZE - 1UL);
        memset(flash_buf, 0xFF, total);
        memcpy(flash_buf + pad, data, chunk);
        flash_op(off - pad, flash_buf, total);
        off += chunk;
        data += chunk;
        len -= (int)chunk;
    }
    return 0;
}

int hal_flash_erase(uint32_t address, int len)
{
    uint32_t off;
    uint32_t end;

    if (len <= 0 || address < RP2040_XIP_BASE || flash_setup() != 0)
        return -1;
    off = (address - RP2040_XIP_BASE) & ~(RP2040_FLASH_SECTOR_SIZE - 1UL);
    end = (address - RP2040_XIP_BASE + (uint32_t)len +
        RP2040_FLASH_SECTOR_SIZE - 1UL) & ~(RP2040_FLASH_SECTOR_SIZE - 1UL);
    flash_op(off, NULL, end - off);
    return 0;
}

void hal_flash_unlock(void)
{
}

void hal_flash_lock(void)
{
}

#if defined(DEBUG_UART) || !defined(__WOLFBOOT)
void uart_init(void)
{
    uint32_t div;

    RP2040_REG_SET(RESETS_RESET) = RESETS_UART0;
    reset_release(RESETS_UART0);
    RP2040_REG_SET(PADS_BANK0_GPIO(RP2040_UART_TX_PIN)) = PADS_GPIO_IE;
    RP2040_REG_CLR(PADS_BANK0_GPIO(RP2040_UART_TX_PIN)) = PADS_GPIO_OD;
    RP2040_REG_SET(PADS_BANK0_GPIO(RP2040_UART_RX_PIN)) = PADS_GPIO_IE;
    RP2040_REG(IO_BANK0_GPIO_CTRL(RP2040_UART_TX_PIN)) = GPIO_FUNC_UART;
    RP2040_REG(IO_BANK0_GPIO_CTRL(RP2040_UART_RX_PIN)) = GPIO_FUNC_UART;

    /* Divisor in 1/128 steps, rounded to the 6-bit fraction. */
    div = (uint32_t)(((uint64_t)RP2040_SYS_HZ * 8U) / RP2040_UART_BAUD);
    RP2040_REG(UART0_CR) = 0;
    RP2040_REG(UART0_IBRD) = div >> 7;
    RP2040_REG(UART0_FBRD) = ((div & 0x7FUL) + 1UL) >> 1;
    RP2040_REG(UART0_LCR_H) = UART_LCR_H_8N1_FIFO;
    RP2040_REG(UART0_CR) = UART_CR_ENABLE;
}

void uart_write(const char *buf, unsigned int sz)
{
    unsigned int i;
#if defined(RP2040_RAM_LOG) && defined(__WOLFBOOT)
    struct ram_log *log = (struct ram_log *)RAM_LOG_BASE;

    for (i = 0; i < sz && log->len < sizeof(log->text); i++)
        log->text[log->len++] = buf[i];
#endif

    for (i = 0; i < sz; i++) {
        if (buf[i] == '\n') {
            while ((RP2040_REG(UART0_FR) & UART_FR_TXFF) != 0UL)
                ;
            RP2040_REG(UART0_DR) = '\r';
        }
        while ((RP2040_REG(UART0_FR) & UART_FR_TXFF) != 0UL)
            ;
        RP2040_REG(UART0_DR) = (uint8_t)buf[i];
    }
}
#endif /* DEBUG_UART || !__WOLFBOOT */

#if defined(BOOT_BENCHMARK) && defined(__WOLFBOOT)
uint64_t hal_get_timer_us(void)
{
    uint32_t hi;
    uint32_t lo;
    uint32_t hi2;

    hi = RP2040_REG(TIMER_TIMERAWH);
    for (;;) {
        lo = RP2040_REG(TIMER_TIMERAWL);
        hi2 = RP2040_REG(TIMER_TIMERAWH);
        if (hi == hi2)
            break;
        hi = hi2;
    }
    return ((uint64_t)hi << 32) | lo;
}
#endif /* BOOT_BENCHMARK && __WOLFBOOT */

void hal_init(void)
{
#if defined(RP2040_RAM_LOG) && defined(__WOLFBOOT)
    struct ram_log *log = (struct ram_log *)RAM_LOG_BASE;
#endif

    clock_init();
#if defined(RP2040_BOOT_GUARD) && defined(__WOLFBOOT)
    boot_guard_arm();
#endif
#if defined(RP2040_RAM_LOG) && defined(__WOLFBOOT)
    /* Started after the guard check, so the log of a boot that the guard
     * ended is still there for whatever is loaded next. */
    log->magic = RAM_LOG_MAGIC;
    log->len = 0;
#endif
    (void)flash_setup();
#if defined(RP2040_XIP_QUAD) && defined(__WOLFBOOT)
    (void)xip_quad(RP2040_XIP_QUAD);
#endif
#if defined(DEBUG_UART) && defined(__WOLFBOOT)
    uart_init();
    uart_write("wolfBoot Init\n", 14);
#endif
}

void hal_prepare_boot(void)
{
#if defined(RP2040_BOOT_LOCK) && defined(__WOLFBOOT)
    if (flash_setup() == 0) {
        boot_lock();
        wolfBoot_printf("Boot lock: SR1 %x SR2 %x SR3 %x\n", lock_sr[0],
            lock_sr[1], lock_sr[2]);
    }
#endif
#if defined(DEBUG_UART) && defined(__WOLFBOOT)
    /* Let the last bytes leave the shifter before the app resets UART0. */
    while ((RP2040_REG(UART0_FR) & (1UL << 3)) != 0UL)
        ;
#endif
#if defined(RP2040_BOOT_GUARD) && defined(__WOLFBOOT)
    boot_guard_disarm();
#endif
}
