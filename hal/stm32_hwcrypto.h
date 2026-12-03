/* stm32_hwcrypto.h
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

/* Force-included (-include) into the HAL objects by options.mk with
 * STM32_HASH=1 on STM32H5/U5/C5. wolfCrypt's STM32 port includes the CMSIS
 * device header, whose register macros clash with the ones in hal/stm32h5.h,
 * hal/stm32u5.h and hal/stm32c5.h. The HAL sources do not use the port, so hide
 * it from them. */

#ifndef STM32_HWCRYPTO_H
#define STM32_HWCRYPTO_H

#ifdef WOLFSSL_STM32_BARE
    #undef WOLFSSL_STM32_BARE
    #undef WOLFSSL_STM32H5
    #undef WOLFSSL_STM32U5
    #undef WOLFSSL_STM32C5
    #undef WOLFSSL_STM32_PKA
#endif

#endif /* STM32_HWCRYPTO_H */
