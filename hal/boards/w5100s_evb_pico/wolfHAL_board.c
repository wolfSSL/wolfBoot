/* wolfHAL_board.c
 *
 * wolfBoot board support for the WIZnet W5100S-EVB-Pico and the Raspberry
 * Pi Pico (RP2040) on the wolfHAL drivers.
 *
 * The RP2040 has no secure boot and no OTP: the boot ROM runs whatever
 * second stage passes its checksum and always offers the USB loader.
 * wolfBoot here authenticates and rolls back firmware updates; it is not a
 * hardware root of trust.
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
#include <stddef.h>
#include "hal.h"
#include "printf.h"
#include "wolfboot/wolfboot.h"
#include "wolfHAL_board.h"
#if defined(RP2040_BOOT_LOCK) && defined(__WOLFBOOT)
#include "loader.h"
#endif

#define BOARD_PERIPHS (WHAL_RP2040_RESET_IO_BANK0 | \
                       WHAL_RP2040_RESET_PADS_BANK0 | \
                       WHAL_RP2040_RESET_UART0 | \
                       WHAL_RP2040_RESET_TIMER)

/* About 1 ms of crystal startup at 12 MHz, in units of 256 cycles. */
#define XOSC_STARTUP_DELAY  47

#define TIMER_BASE          0x40054000UL
#define TIMER_TIMERAWH      (*(volatile uint32_t *)(TIMER_BASE + 0x24UL))
#define TIMER_TIMERAWL      (*(volatile uint32_t *)(TIMER_BASE + 0x28UL))

/* Long enough to drain the 32-byte PL011 TX FIFO at 115200. */
#define UART_TIMEOUT_US     10000

/* Boot ROM: 16-bit pointers to the function table and its lookup routine. */
#define ROM_FUNC_TABLE_PTR  0x14UL
#define ROM_LOOKUP_PTR      0x18UL
#define ROM_CODE(a, b)      ((uint32_t)(a) | ((uint32_t)(b) << 8))

typedef void *(*rom_lookup_fn)(uint16_t *table, uint32_t code);
typedef void (*rom_void_fn)(void);
typedef void (*rom_usb_boot_fn)(uint32_t gpio_mask, uint32_t disable_mask);

#define BOARD_RAMCODE \
    __attribute__((used, noinline, section(".ramcode"), long_call))

uint32_t board_timer_us(void)
{
    return TIMER_TIMERAWL;
}

static whal_Timeout g_wbUartTimeout = {
    .timeoutTicks = UART_TIMEOUT_US,
    .GetTick = board_timer_us,
};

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

void board_reset_to_usb_boot(void)
{
    rom_usb_boot_fn fn = (rom_usb_boot_fn)rom_func(ROM_CODE('U', 'B'));

    if (fn != NULL)
        fn(0, 0);
    while (1)
        ;
}

#if defined(RP2040_RAM_LOG) && defined(__WOLFBOOT)
/* Console text kept in the SRAM4 scratch bank, which neither wolfBoot's
 * nor the test application's linker script uses, so that the application
 * can read it back after the hand-off. */
#define RAM_LOG_BASE    0x20040000UL
#define RAM_LOG_SIZE    0x1000UL
#define RAM_LOG_MAGIC   0x474C4257UL
struct ram_log {
    uint32_t magic;
    uint32_t len;
    char text[RAM_LOG_SIZE - 2U * sizeof(uint32_t)];
};

static whal_Error ram_log_send(whal_Uart *uartDev, const void *data,
    size_t dataSz)
{
    struct ram_log *log = (struct ram_log *)RAM_LOG_BASE;
    const char *buf = (const char *)data;
    size_t i;

    for (i = 0; i < dataSz && log->len < sizeof(log->text); i++)
        log->text[log->len++] = buf[i];
    return whal_Pl011_Uart_Send(uartDev, data, dataSz);
}

static const whal_UartDriver g_ramLogUartDriver = {
    .Init = whal_Pl011_Uart_Init,
    .Deinit = whal_Pl011_Uart_Deinit,
    .Send = ram_log_send,
    .Recv = whal_Pl011_Uart_Recv,
};
#define BOARD_UART_DRIVER (&g_ramLogUartDriver)
#elif defined(RP2040_RAM_LOG)
#define BOARD_UART_DRIVER (&whal_Pl011_Uart_Driver)
#else
#define BOARD_UART_DRIVER NULL /* direct API mapping */
#endif

whal_Uart g_wbUart = {
    .base = WHAL_RP2040_UART0_BASE,
    .driver = BOARD_UART_DRIVER,
    .cfg = &(whal_Pl011_Uart_Cfg) {
        .ibrd = WHAL_PL011_UART_IBRD(BOARD_SYS_HZ, RP2040_UART_BAUD),
        .fbrd = WHAL_PL011_UART_FBRD(BOARD_SYS_HZ, RP2040_UART_BAUD),
        .lcrH = WHAL_PL011_UART_LCRH_8N1_FIFO,
        .timeout = &g_wbUartTimeout,
    },
};

#if defined(RP2040_BOOT_GUARD) && defined(__WOLFBOOT)
/* Development aid for a board without a debug probe. The watchdog is armed
 * and a flag set in scratch 1; both are dropped just before the image is
 * started. If wolfBoot instead hangs or panics (no bootable image), the
 * watchdog resets the chip, the flag is still set, and wolfBoot hands over
 * to the boot ROM USB loader so a new image can be flashed. */
#define BOOT_GUARD_SCRATCH  1
#define BOOT_GUARD_MAGIC    0x77424744UL

static void boot_guard_arm(void)
{
    uint32_t flag = 0;

    (void)whal_Rp2040_Watchdog_Ext_GetScratch(BOARD_WATCHDOG_DEV,
        BOOT_GUARD_SCRATCH, &flag);
    if (flag == BOOT_GUARD_MAGIC) {
        (void)whal_Rp2040_Watchdog_Ext_SetScratch(BOARD_WATCHDOG_DEV,
            BOOT_GUARD_SCRATCH, 0);
        board_reset_to_usb_boot();
    }
    (void)whal_Rp2040_Watchdog_Ext_SetScratch(BOARD_WATCHDOG_DEV,
        BOOT_GUARD_SCRATCH, BOOT_GUARD_MAGIC);
    (void)whal_Rp2040_Clock_SetWatchdogResetScope(WHAL_RP2040_PSM_WDSEL_ALL);
    (void)whal_Watchdog_Init(BOARD_WATCHDOG_DEV);
}

static void boot_guard_disarm(void)
{
    (void)whal_Watchdog_Deinit(BOARD_WATCHDOG_DEV);
    (void)whal_Rp2040_Watchdog_Ext_SetScratch(BOARD_WATCHDOG_DEV,
        BOOT_GUARD_SCRATCH, 0);
}

void wolfBoot_watchdog_feed(void)
{
    (void)whal_Watchdog_Refresh(BOARD_WATCHDOG_DEV);
}
#endif /* RP2040_BOOT_GUARD && __WOLFBOOT */

#if defined(RP2040_BOOT_LOCK) && defined(__WOLFBOOT)
/* W25Q16JV status register protection (datasheet rev F, 7.1): SEC=0, TB=1,
 * BP=001 with CMP=0 write-protects 0x000000-0x00FFFF, the 64 KB that holds
 * wolfBoot and its public keys, and SRL then freezes the status registers
 * until the flash is power cycled. Both are written non-volatile: volatile
 * values are dropped by a flash software reset (66h, 99h), which any code
 * that can drive the QSPI interface can send. */
#define SSI_BASE                0x18000000UL
#define SSI_REG(off)            (*(volatile uint32_t *)(SSI_BASE + (off)))
#define SSI_CTRLR0              0x00UL
#define SSI_SSIENR              0x08UL
#define SSI_SER                 0x10UL
#define SSI_BAUDR               0x14UL
#define SSI_SR                  0x28UL
#define SSI_DR0                 0x60UL
#define SSI_SR_BUSY             (1UL << 0)
#define SSI_SR_TFE              (1UL << 2)
#define SSI_SR_RFNE             (1UL << 3)
#define CTRLR0_STD_8BIT         (7UL << 16)
#define BAUDR_READ_03H          4UL

#define FLASH_CMD_WREN          0x06U
#define FLASH_CMD_READ_SR1      0x05U
#define FLASH_CMD_READ_SR2      0x35U
#define FLASH_CMD_READ_SR3      0x15U
#define FLASH_CMD_WRITE_SR1     0x01U
#define FLASH_CMD_WRITE_SR2     0x31U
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
/* One SSI command is a few bytes; this is milliseconds at any clk_sys. */
#define SSI_POLLS               100000UL

#define BOOT2_SIZE              256U

static rom_void_fn lock_connect;
static rom_void_fn lock_exit_xip;
static uint32_t lock_boot2[BOOT2_SIZE / sizeof(uint32_t)];
static uint8_t lock_sr[3];
static int lock_fault;

static uint8_t BOARD_RAMCODE ssi_cmd(uint8_t cmd, int len, uint8_t data)
{
    uint8_t rx = 0;
    uint32_t i;

    SSI_REG(SSI_DR0) = cmd;
    if (len > 1)
        SSI_REG(SSI_DR0) = data;
    for (i = 0; (SSI_REG(SSI_SR) & (SSI_SR_TFE | SSI_SR_BUSY)) != SSI_SR_TFE;
            i++) {
        if (i >= SSI_POLLS) {
            lock_fault = 1;
            return 0;
        }
    }
    while ((SSI_REG(SSI_SR) & SSI_SR_RFNE) != 0UL)
        rx = (uint8_t)SSI_REG(SSI_DR0);
    return rx;
}

static void BOARD_RAMCODE ssi_write_sr(uint8_t cmd, uint8_t val)
{
    uint32_t i;

    (void)ssi_cmd(FLASH_CMD_WREN, 1, 0);
    (void)ssi_cmd(cmd, 2, val);
    for (i = 0; i < FLASH_BUSY_POLLS; i++) {
        if ((ssi_cmd(FLASH_CMD_READ_SR1, 2, 0) & FLASH_SR1_BUSY) == 0U)
            return;
    }
    lock_fault = 1;
}

/* Runs with XIP off: only RAM code, RAM data and the boot ROM. */
static void BOARD_RAMCODE boot_lock_ram(void)
{
    rom_void_fn enter_xip = (rom_void_fn)((uintptr_t)lock_boot2 | 1U);
    uint32_t primask;
    uint8_t sr1;
    uint8_t sr2;
    uint8_t sr3;

    __asm__ volatile("mrs %0, primask" : "=r"(primask));
    __asm__ volatile("cpsid i");
    lock_connect();
    lock_exit_xip();
    SSI_REG(SSI_SSIENR) = 0;
    SSI_REG(SSI_SER) = 1;
    SSI_REG(SSI_BAUDR) = BAUDR_READ_03H;
    SSI_REG(SSI_CTRLR0) = CTRLR0_STD_8BIT;
    SSI_REG(SSI_SSIENR) = 1;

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
    __asm__ volatile("msr primask, %0" : : "r"(primask));
}

/* 0 once the low 64 KB is write protected and the status registers are
 * frozen (SRL); -1 otherwise. */
static int boot_lock(void)
{
    const volatile uint32_t *boot2 = (const volatile uint32_t *)0x10000000UL;
    unsigned int i;

    lock_connect = (rom_void_fn)rom_func(ROM_CODE('I', 'F'));
    lock_exit_xip = (rom_void_fn)rom_func(ROM_CODE('E', 'X'));
    if (lock_connect == NULL || lock_exit_xip == NULL)
        return -1;
    for (i = 0; i < BOOT2_SIZE / sizeof(uint32_t); i++)
        lock_boot2[i] = boot2[i];
    boot_lock_ram();
#ifdef RP2040_XIP_QUAD
    /* boot2 left the flash in 03h serial read. */
    (void)whal_Rp2040_Flash_Ext_SetQuadXip(BOARD_FLASH_DEV, RP2040_XIP_QUAD);
#endif
    wolfBoot_printf("Boot lock: SR1 %x SR2 %x SR3 %x\n", lock_sr[0],
        lock_sr[1], lock_sr[2]);
    if (lock_fault ||
            (lock_sr[0] & FLASH_SR1_PROTECT_MASK) != FLASH_SR1_PROTECT_LOW64K ||
            (lock_sr[1] & (FLASH_SR2_SRL | FLASH_SR2_CMP)) != FLASH_SR2_SRL ||
            (lock_sr[2] & FLASH_SR3_WPS) != 0U) {
        return -1;
    }
    return 0;
}
#endif /* RP2040_BOOT_LOCK && __WOLFBOOT */

#if defined(BOOT_BENCHMARK) && defined(__WOLFBOOT)
uint64_t hal_get_timer_us(void)
{
    uint32_t hi;
    uint32_t lo;
    uint32_t hi2;

    hi = TIMER_TIMERAWH;
    for (;;) {
        lo = TIMER_TIMERAWL;
        hi2 = TIMER_TIMERAWH;
        if (hi == hi2)
            break;
        hi = hi2;
    }
    return ((uint64_t)hi << 32) | lo;
}
#endif /* BOOT_BENCHMARK && __WOLFBOOT */

static void clock_init(void)
{
#if RP2040_SYS_MHZ != 12
    /* VCO = 12 MHz * RP2040_SYS_MHZ, then /6 /2. */
    static const whal_Rp2040_Clock_PllCfg pll = {
        .refdiv = 1,
        .fbdiv = RP2040_SYS_MHZ,
        .postdiv1 = 6,
        .postdiv2 = 2,
    };
#endif

    if (whal_Rp2040_Clock_EnableXosc(XOSC_STARTUP_DELAY) != WHAL_SUCCESS)
        return;
    (void)whal_Rp2040_Clock_SetRefClock(WHAL_RP2040_CLOCK_REF_SRC_XOSC);
    /* Off the PLL while it is reprogrammed; wolfBoot may have left clk_sys
     * on it before the application runs this again. */
    (void)whal_Rp2040_Clock_SetSysClock(WHAL_RP2040_CLOCK_SYS_SRC_REF);
#if RP2040_SYS_MHZ != 12
    if (whal_Rp2040_Clock_EnablePllSys(&pll) == WHAL_SUCCESS)
        (void)whal_Rp2040_Clock_SetSysClock(WHAL_RP2040_CLOCK_SYS_SRC_PLL_SYS);
#endif
    (void)whal_Rp2040_Clock_EnablePeriClock(WHAL_RP2040_CLOCK_PERI_SRC_SYS);
    /* TIMER and the watchdog count the 1 MHz tick. */
    (void)whal_Rp2040_Watchdog_Ext_EnableTick(BOARD_WATCHDOG_DEV,
        BOARD_XOSC_HZ);
    (void)whal_Rp2040_Clock_EnablePeriph(BOARD_PERIPHS);
}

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
    (void)whal_Flash_Init(BOARD_FLASH_DEV);
#ifdef RP2040_XIP_QUAD
    /* In the application this only tells the driver to restore quad read
     * after each erase or program; wolfBoot already made the switch. */
    (void)whal_Rp2040_Flash_Ext_SetQuadXip(BOARD_FLASH_DEV, RP2040_XIP_QUAD);
#endif
    (void)whal_Gpio_Init(BOARD_GPIO_DEV);
    (void)whal_Uart_Init(BOARD_UART_DEV);
#if defined(DEBUG_UART) && defined(__WOLFBOOT)
    wolfBoot_printf("wolfBoot Init\n");
#endif
}

void hal_prepare_boot(void)
{
#if defined(RP2040_BOOT_LOCK) && defined(__WOLFBOOT)
    /* RP2040_BOOT_LOCK asks for a locked bootloader: never start the
     * application on an unlocked one. */
    if (boot_lock() != 0) {
        wolfBoot_printf("Boot lock failed\n");
        wolfBoot_panic();
    }
#endif
    /* Drains the TX FIFO before the application resets UART0. */
    (void)whal_Uart_Deinit(BOARD_UART_DEV);
    (void)whal_Flash_Deinit(BOARD_FLASH_DEV);
#if defined(RP2040_BOOT_GUARD) && defined(__WOLFBOOT)
    boot_guard_disarm();
#endif
}
