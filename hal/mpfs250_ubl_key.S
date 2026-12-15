/* mpfs250_ubl_key.S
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

/* AES-256 key (32 bytes) the boot mode 2 UBL uses to decrypt the eNVM
 * wolfBoot, under the nonce in that image's manifest.  Writable so the UBL can
 * wipe it before the hand-off; store the UBL as an encrypted sNVM client to
 * keep it secret at rest. */
    .section .data
    .align 3
    .globl mpfs_ubl_aes_key
mpfs_ubl_aes_key:
    .incbin MPFS_UBL_AES_KEY_FILE
mpfs_ubl_aes_key_end:
    .globl mpfs_ubl_aes_key_size
mpfs_ubl_aes_key_size:
    .word mpfs_ubl_aes_key_end - mpfs_ubl_aes_key
