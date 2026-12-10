/* boot2.c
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

/* Second-stage boot (boot2) for the W25Q16JV, or any SPI NOR flash.
 *
 * The RP2040 boot ROM copies the first 256 bytes of flash to RAM, checks
 * the CRC-32 in the last word (polynomial 0x04C11DB7, initial value
 * 0xFFFFFFFF, not reflected, no final XOR, over the first 252 bytes) and
 * runs it (RP2040 datasheet 2.8.1.3). This one sets up execute-in-place
 * with the plain 03h read (24-bit address, no dummy cycles) at
 * SCK = clk_sys / 4. It is position independent, because the ROM runs it
 * from RAM. Entered from the ROM (LR == 0) it starts the image whose
 * vector table follows at 0x10000100; called with a return address, it
 * returns, which is how rp2040_flash restores XIP after a flash write.
 *
 * After changing the code, the CRC word must be recomputed.
 */
__asm__(
    ".section .boot2, \"ax\"\n"
    ".syntax unified\n"
    ".thumb\n"
    ".thumb_func\n"
    ".global Rp2040_Boot2\n"
    "Rp2040_Boot2:\n"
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
