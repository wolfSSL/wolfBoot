/* nxp_mcxe_enet.h
 *
 * Minimal stand-in for the wolfIP MCX E247 driver header, for
 * unit-wolfip-speed (see wolfip.h here). Statistics are off, so the speed
 * server builds without the driver's cycle counters.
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
#ifndef UNIT_NXP_MCXE_ENET_STUB_H
#define UNIT_NXP_MCXE_ENET_STUB_H

#include <stdint.h>
#include "wolfip.h"

#define NXP_MCXE_ENET_STATS 0

int nxp_mcxe_enet_init(struct wolfIP_ll_dev *ll, const uint8_t *mac);
int nxp_mcxe_enet_phy_addr(void);
uint16_t nxp_mcxe_enet_phy_read(uint8_t reg);
uint32_t nxp_mcxe_enet_link_up(void);
void nxp_mcxe_enet_stop(void);

#endif /* UNIT_NXP_MCXE_ENET_STUB_H */
