/* s32k1xx_csec_test.h
 *
 * CSEc (SHE) console commands for the NXP S32K1xx / MCXE24x test
 * application, and the app functions they use.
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

#ifndef S32K1XX_CSEC_TEST_H
#define S32K1XX_CSEC_TEST_H

#include <stdint.h>

/* From app_s32k1xx.c */
uint32_t s32k1xx_time_ms(void);
uint32_t s32k1xx_core_hz(void);
int wolfcrypt_check_ready(void);

int cmd_csec(const char *args);
int cmd_she(const char *args);
int cmd_csecflash(const char *args);

#endif /* S32K1XX_CSEC_TEST_H */
