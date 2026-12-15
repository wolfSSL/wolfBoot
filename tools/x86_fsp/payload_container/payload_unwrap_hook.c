/* payload_unwrap_hook.c
 *
 * Example wolfBoot_hook_payload_unwrap() for x86 FSP targets: boots an ELF
 * (or Linux bzImage) carried inside a simple vendor container. The whole
 * container is signed as-is with the wolfBoot sign tool, so this parser only
 * ever sees verified bytes. Replace the parser with one for your own format;
 * see docs/hooks.md.
 *
 * Container layout (little-endian), as written by wrap_payload.py:
 *
 *   0x00  magic         "WPCT"
 *   0x04  version       uint16, 1
 *   0x06  hdr_size      uint16, offset of the payload, >= 16
 *   0x08  payload_size  uint32
 *   0x0C  payload_type  uint32, 1 = ELF, 2 = Linux (informational)
 *   0x10  vendor metadata, up to hdr_size
 *   hdr_size            payload
 *   hdr_size + payload_size  optional trailer, ignored
 *
 * Build:
 *   make WOLFBOOT_HOOKS_FILE=tools/x86_fsp/payload_container/payload_unwrap_hook.c \
 *        WOLFBOOT_HOOK_PAYLOAD_UNWRAP=1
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
#include <string.h>

#include "hooks.h"
#include "printf.h"

#define PAYLOAD_CONTAINER_MAGIC    "WPCT"
#define PAYLOAD_CONTAINER_VERSION  1
#define PAYLOAD_CONTAINER_HDR_MIN  16

static uint32_t get_le16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

int wolfBoot_hook_payload_unwrap(const uint8_t *img, uint32_t img_sz,
    uint32_t *off, uint32_t *sz)
{
    uint32_t hdr_size;
    uint32_t payload_size;

    if (img == NULL || off == NULL || sz == NULL ||
            img_sz < PAYLOAD_CONTAINER_HDR_MIN) {
        return -1;
    }
    /* To also boot images that are not wrapped, return 0 here with
     * *off = 0 and *sz = img_sz instead of refusing them. */
    if (memcmp(img, PAYLOAD_CONTAINER_MAGIC, 4) != 0) {
        wolfBoot_printf("Payload container: bad magic\r\n");
        return -1;
    }
    if (get_le16(img + 4) != PAYLOAD_CONTAINER_VERSION) {
        wolfBoot_printf("Payload container: unsupported version\r\n");
        return -1;
    }
    hdr_size = get_le16(img + 6);
    payload_size = get_le32(img + 8);
    if (hdr_size < PAYLOAD_CONTAINER_HDR_MIN || hdr_size > img_sz ||
            payload_size > img_sz - hdr_size) {
        wolfBoot_printf("Payload container: bad size\r\n");
        return -1;
    }
    wolfBoot_printf("Payload container: type %u, %u bytes at offset %u\r\n",
        (unsigned)get_le32(img + 12), (unsigned)payload_size,
        (unsigned)hdr_size);
    *off = hdr_size;
    *sz = payload_size;
    return 0;
}
