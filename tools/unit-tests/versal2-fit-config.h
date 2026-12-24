/* versal2-fit-config.h
 *
 * Host addresses shared by the FIT loader and its tests.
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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
 */

#ifndef VERSAL2_FIT_CONFIG_H
#define VERSAL2_FIT_CONFIG_H

#include <stdint.h>

#define WOLFBOOT_ORIGIN 0x40000000
#define VERSAL2_BL33_BASE WOLFBOOT_ORIGIN
/* Scale the reserved windows to the test buffers. */
#define VERSAL2_BL31_SIZE 8
#define WOLFBOOT_DTS_MAX_SIZE 256
#define WOLFBOOT_FIT_RAMDISK
#define WOLFBOOT_FIT_MAX_RAMDISK 16
extern uintptr_t kernel_override;
extern uint32_t dtb_stage[WOLFBOOT_DTS_MAX_SIZE / 4];
extern uint8_t ramdisk_stage[WOLFBOOT_FIT_MAX_RAMDISK];
#define WOLFBOOT_LOAD_KERNEL_ADDRESS kernel_override
#define WOLFBOOT_LOAD_DTS_ADDRESS ((uintptr_t)dtb_stage)
#define WOLFBOOT_LOAD_RAMDISK_ADDRESS ((uintptr_t)ramdisk_stage)

#endif
