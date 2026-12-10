/* rp2040_flash_unlock.c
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

/* Clears the W25Q16 write protection set by RP2040_BOOT_LOCK=1, so that a
 * new wolfBoot can be written. A RAM image for the boot ROM USB loader: the
 * ROM runs a UF2 loaded to RAM from its first address. It only works after
 * a power cycle with BOOTSEL held, because the status register lock (SRL)
 * holds until the flash loses power. When done it returns to the USB
 * loader, ready for the next UF2.
 *
 *   arm-none-eabi-gcc -mcpu=cortex-m0plus -mthumb -Os -ffreestanding \
 *       -nostdlib -T rp2040_flash_unlock.ld rp2040_flash_unlock.c \
 *       -o flash_unlock.elf
 *   arm-none-eabi-objcopy -O binary flash_unlock.elf flash_unlock.bin
 *   rp2040_uf2.py uf2 flash_unlock.bin flash_unlock.uf2 --base 0x20000000
 */
#include <stdint.h>

#define REG(a)              (*(volatile uint32_t *)(a))
#define SSI_CTRLR0          0x18000000UL
#define SSI_SSIENR          0x18000008UL
#define SSI_SER             0x18000010UL
#define SSI_BAUDR           0x18000014UL
#define SSI_SR              0x18000028UL
#define SSI_DR0             0x18000060UL
#define SSI_SR_BUSY         (1UL << 0)
#define SSI_SR_TFE          (1UL << 2)
#define SSI_SR_RFNE         (1UL << 3)
#define ROM_FUNC_TABLE_PTR  0x14UL
#define ROM_LOOKUP_PTR      0x18UL
#define ROM_CODE(a, b)      ((uint32_t)(a) | ((uint32_t)(b) << 8))

#define FLASH_CMD_WREN      0x06U
#define FLASH_CMD_READ_SR1  0x05U
#define FLASH_CMD_READ_SR2  0x35U
#define FLASH_CMD_WRITE_SR1 0x01U
#define FLASH_CMD_WRITE_SR2 0x31U
#define FLASH_CMD_READ_SR3  0x15U
#define FLASH_CMD_WRITE_SR3 0x11U
#define FLASH_CMD_RESET_EN  0x66U
#define FLASH_CMD_RESET     0x99U
#define FLASH_SR1_BUSY      0x01U
#define FLASH_SR2_QE        0x02U
#define FLASH_SR3_WPS       0x04U
#define FLASH_BUSY_POLLS    200000UL
#define SSI_POLLS           100000UL

typedef void *(*rom_lookup_fn)(uint16_t *table, uint32_t code);
typedef void (*rom_void_fn)(void);
typedef void (*rom_usb_boot_fn)(uint32_t gpio_mask, uint32_t disable_mask);

int main(void);

__attribute__((naked, section(".entry"))) void _start(void)
{
    __asm__ volatile(
        "ldr r0, =0x20042000\n"
        "mov sp, r0\n"
        "bl main\n"
        "b .\n"
        ".ltorg\n");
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

/* Bounded so the image always reaches the USB loader. */
static uint8_t ssi_cmd(uint8_t cmd, int len, uint8_t data)
{
    uint8_t rx = 0;
    uint32_t i;

    REG(SSI_DR0) = cmd;
    if (len > 1)
        REG(SSI_DR0) = data;
    for (i = 0; (REG(SSI_SR) & (SSI_SR_TFE | SSI_SR_BUSY)) != SSI_SR_TFE;
            i++) {
        if (i >= SSI_POLLS)
            return 0;
    }
    while ((REG(SSI_SR) & SSI_SR_RFNE) != 0UL)
        rx = (uint8_t)REG(SSI_DR0);
    return rx;
}

static void ssi_write_sr(uint8_t cmd, uint8_t val)
{
    uint32_t i;

    (void)ssi_cmd(FLASH_CMD_WREN, 1, 0);
    (void)ssi_cmd(cmd, 2, val);
    for (i = 0; i < FLASH_BUSY_POLLS; i++) {
        if ((ssi_cmd(FLASH_CMD_READ_SR1, 2, 0) & FLASH_SR1_BUSY) == 0U)
            break;
    }
}

int main(void)
{
    volatile uint32_t i;
    uint8_t sr2;
    uint8_t sr3;

    ((rom_void_fn)rom_func(ROM_CODE('I', 'F')))();
    ((rom_void_fn)rom_func(ROM_CODE('E', 'X')))();
    REG(SSI_SSIENR) = 0;
    REG(SSI_SER) = 1;
    REG(SSI_BAUDR) = 8;
    REG(SSI_CTRLR0) = 7UL << 16;
    REG(SSI_SSIENR) = 1;

    (void)ssi_cmd(FLASH_CMD_RESET_EN, 1, 0);
    (void)ssi_cmd(FLASH_CMD_RESET, 1, 0);
    for (i = 0; i < 50000U; i++)
        ;
    /* Keep only Quad Enable and the drive strength: clears the block
     * protection, CMP, SRL and WPS. */
    sr2 = ssi_cmd(FLASH_CMD_READ_SR2, 2, 0);
    sr3 = ssi_cmd(FLASH_CMD_READ_SR3, 2, 0);
    ssi_write_sr(FLASH_CMD_WRITE_SR1, 0);
    ssi_write_sr(FLASH_CMD_WRITE_SR2, (uint8_t)(sr2 & FLASH_SR2_QE));
    ssi_write_sr(FLASH_CMD_WRITE_SR3, (uint8_t)(sr3 & ~FLASH_SR3_WPS));

    ((rom_usb_boot_fn)rom_func(ROM_CODE('U', 'B')))(0, 0);
    for (;;)
        ;
}
