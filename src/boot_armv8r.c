/* boot_armv8r.c
 *
 * do_boot and reboot for ARMv8-R AArch32 (Cortex-R52).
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

#include "image.h"
#include "loader.h"
#include "wolfboot/wolfboot.h"

extern void armv8r_handoff(uint32_t entry);

void do_boot(const uint32_t *app_offset)
{
    armv8r_handoff((uint32_t)app_offset);
}

/* The architecture has no system reset request, so the HAL provides it */
void WEAKFUNCTION arch_reboot(void)
{
    wolfBoot_panic();
}
