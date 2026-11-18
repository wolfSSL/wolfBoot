/* unit-fit-dest-limit.c
 *
 * Strong wolfBoot_fit_dest_limit() for unit-fit-dest-limit. It overrides the
 * weak default in src/fdt.c, which unit-fit-gzip.c compiles into its own
 * translation unit.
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

uintptr_t test_fit_dest_limit;

uintptr_t wolfBoot_fit_dest_limit(const void *load)
{
    (void)load;
    return test_fit_dest_limit;
}
