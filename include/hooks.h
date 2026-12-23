/* hooks.h
 *
 * wolfBoot hooks API definitions.
 *
 * Hooks allow users to inject custom logic at well-defined points in the
 * wolfBoot boot process. Each hook is independently enabled via its own
 * build macro.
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

#ifndef WOLFBOOT_HOOKS_H
#define WOLFBOOT_HOOKS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

struct wolfBoot_image;

/* Reset cause flags, captured by the HAL at the earliest point of boot.
 * Bits 16-31 are free for a board-specific source (hal_reset_reason_board). */
#define WOLFBOOT_RESET_POWER_FAIL   (1u << 0) /* power was lost (cold boot) */
#define WOLFBOOT_RESET_WATCHDOG     (1u << 1) /* watchdog expired */
#define WOLFBOOT_RESET_GLOBAL       (1u << 2) /* global (platform) reset */
#define WOLFBOOT_RESET_HOST         (1u << 3) /* host (warm) reset */
#define WOLFBOOT_RESET_THERMAL      (1u << 4) /* thermal trip */
#define WOLFBOOT_RESET_RTC_LOST     (1u << 5) /* RTC well lost power */

#define WOLFBOOT_RESET_RAW_WORDS 7

struct wolfBoot_reset_reason {
    uint32_t flags;
    /* Status registers as read before they were cleared; layout is per HAL.
     * x86 Tiger Lake: GEN_PMCON_A, GEN_PMCON_B, GBLRST_CAUSE0, GBLRST_CAUSE1,
     * TCO1_STS | TCO2_STS << 16, HPR_CAUSE0, board word. */
    uint32_t raw[WOLFBOOT_RESET_RAW_WORDS];
};

/* boot_flags */
#define WOLFBOOT_BOOT_FAST_MEMINIT  (1u << 0) /* memory init reused cached
                                               * training data */

/* Context handed to the P-BIT/POST hooks. On x86 FSP it is carried from
 * stage 1 to stage 2, so bit_status set by a stage 1 hook is seen by the
 * later hooks. */
struct wolfBoot_hook_ctx {
    struct wolfBoot_reset_reason reset;
    uint32_t boot_flags;
    uint32_t bit_status;    /* owned by the hooks */
    void *hob_list;         /* FSP HOB list, NULL before memory init */
};

/* Return values of the P-BIT/POST hooks */
#define WOLFBOOT_HOOK_CONTINUE  0
#define WOLFBOOT_HOOK_HALT      1   /* stop here, do not boot */
#define WOLFBOOT_HOOK_RESET     2   /* cold reset */

#ifdef WOLFBOOT_HOOK_STAGE1_PREMEM
/* x86 FSP stage 1, in cache-as-RAM, before FSP-M. */
int wolfBoot_hook_stage1_premem(struct wolfBoot_hook_ctx *ctx);
#endif

#ifdef WOLFBOOT_HOOK_STAGE1_POSTMEM
/* x86 FSP stage 1, right after FSP-M trained DRAM and before stage 1 writes
 * to it. Still on the cache-as-RAM stack. */
int wolfBoot_hook_stage1_postmem(struct wolfBoot_hook_ctx *ctx);
#endif

#ifdef WOLFBOOT_HOOK_PBIT
/* After hal_init() and TPM init, before the boot image is loaded and
 * verified. */
int wolfBoot_hook_pbit(struct wolfBoot_hook_ctx *ctx);
/* Builds the context, runs wolfBoot_hook_pbit() and acts on its result */
void wolfBoot_run_pbit_hook(void);
#endif

/* Board-specific reset source (CPLD, external watchdog), called in stage 1
 * after the SoC status was read, and its clear, called once FSP-M succeeded.
 * Weak, do nothing by default. */
void hal_reset_reason_board(struct wolfBoot_reset_reason *reason);
void hal_reset_reason_board_clear(const struct wolfBoot_reset_reason *reason);

typedef int (*wolfBoot_mem_range_cb)(uint64_t start, uint64_t length,
                                     void *arg);
/* Call cb for each range of system memory a P-BIT/POST hook may overwrite at
 * the point it is running. Stops at, and returns, the first non-zero cb
 * return. */
int wolfBoot_mem_test_ranges(const struct wolfBoot_hook_ctx *ctx,
                             wolfBoot_mem_range_cb cb, void *arg);

#ifdef WOLFBOOT_HOOK_LOADER_PREINIT
void wolfBoot_hook_preinit(void);
#endif

#ifdef WOLFBOOT_HOOK_LOADER_POSTINIT
void wolfBoot_hook_postinit(void);
#endif

#ifdef WOLFBOOT_HOOK_PREBOOT
void wolfBoot_hook_preboot(struct wolfBoot_image *boot_img);
#endif

#ifdef WOLFBOOT_HOOK_BOOT
void wolfBoot_hook_boot(struct wolfBoot_image *boot_img);
#endif

#ifdef WOLFBOOT_HOOK_PANIC
void wolfBoot_hook_panic(void);
#endif

#ifdef WOLFBOOT_HOOK_PAYLOAD_UNWRAP
/* Locate the bootable image inside a verified payload container. Return 0
 * and set *off and *sz to a non-empty range within img_sz, or non-zero to
 * reject this slot: wolfBoot may then try the other slot and call the hook
 * again. */
int wolfBoot_hook_payload_unwrap(const uint8_t *img, uint32_t img_sz,
    uint32_t *off, uint32_t *sz);
#endif

#if defined(MMU) || defined(WOLFBOOT_FDT)
/* The device tree wolfBoot is about to hand to the OS, or NULL. Valid from
 * wolfBoot_hook_preboot() on, once the DTB is located, relocated and (where
 * a digest is bound) authenticated. Not const because fdt_open() takes a
 * mutable blob: a hook that does edit the tree edits what the OS boots, and
 * must stay within WOLFBOOT_DTS_MAX_SIZE. */
void* wolfBoot_get_dts_address(void);
#endif

#ifdef __cplusplus
}
#endif

#endif /* WOLFBOOT_HOOKS_H */
