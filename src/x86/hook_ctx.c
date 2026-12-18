/* hook_ctx.c
 *
 * x86 FSP reset reason and P-BIT/POST hook context.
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

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <printf.h>
#include <hooks.h>
#include <stage2_params.h>
#include <x86/common.h>
#include <x86/hob.h>
#ifdef WOLFBOOT_FSP_NVS_CACHE
#include <x86/fsp_nvs.h>
#endif

#define ENDLINE "\r\n"

#define MEMORY_1MB  0x100000ULL
#define MEMORY_4GB  0x100000000ULL

#define MEM_TEST_MAX_EXCL 4

__attribute__((weak)) void hal_reset_reason_board(
    struct wolfBoot_reset_reason *reason)
{
    (void)reason;
}

__attribute__((weak)) void hal_reset_reason_board_clear(
    const struct wolfBoot_reset_reason *reason)
{
    (void)reason;
}

/* SoC reset status; the Tiger Lake version lives in tgl_fsp.c */
__attribute__((weak)) void x86_reset_reason_capture(
    struct wolfBoot_reset_reason *reason)
{
    memset(reason, 0, sizeof(*reason));
    hal_reset_reason_board(reason);
}

__attribute__((weak)) void x86_reset_reason_clear(
    const struct wolfBoot_reset_reason *reason)
{
    hal_reset_reason_board_clear(reason);
}

void x86_reset_reason_print(const struct wolfBoot_reset_reason *reason)
{
    wolfBoot_printf("Reset reason: 0x%x%s%s%s%s%s%s" ENDLINE,
        reason->flags,
        (reason->flags & WOLFBOOT_RESET_POWER_FAIL) ? " power-fail" : "",
        (reason->flags & WOLFBOOT_RESET_WATCHDOG)   ? " watchdog" : "",
        (reason->flags & WOLFBOOT_RESET_GLOBAL)     ? " global" : "",
        (reason->flags & WOLFBOOT_RESET_HOST)       ? " host" : "",
        (reason->flags & WOLFBOOT_RESET_THERMAL)    ? " thermal" : "",
        (reason->flags & WOLFBOOT_RESET_RTC_LOST)   ? " rtc-lost" : "");
    wolfBoot_printf("  raw: %x %x %x %x %x %x %x" ENDLINE,
        reason->raw[0], reason->raw[1], reason->raw[2],
        reason->raw[3], reason->raw[4], reason->raw[5], reason->raw[6]);
}

void x86_hook_ctx_load(struct wolfBoot_hook_ctx *ctx,
                       const struct stage2_parameter *p)
{
    memset(ctx, 0, sizeof(*ctx));
    memcpy(&ctx->reset,
           (const uint8_t *)p + offsetof(struct stage2_parameter, reset),
           sizeof(ctx->reset));
    ctx->boot_flags = p->boot_flags;
    ctx->bit_status = p->bit_status;
    ctx->hob_list = (void *)(uintptr_t)p->hobList;
}

/* Act on a hook's return value; only returns for WOLFBOOT_HOOK_CONTINUE */
void x86_hook_result(int rc, const char *where)
{
    if (rc == WOLFBOOT_HOOK_CONTINUE)
        return;
    if (rc == WOLFBOOT_HOOK_RESET) {
        wolfBoot_printf("%s hook: reset" ENDLINE, where);
        reset(0);
    }
    wolfBoot_printf("%s hook: halt (%d)" ENDLINE, where, rc);
#ifdef WOLFBOOT_HOOK_PANIC
    wolfBoot_hook_panic();
#endif
    panic();
}

#if defined(WOLFBOOT_HOOK_PBIT) && !defined(BUILD_LOADER_STAGE1)
void wolfBoot_run_pbit_hook(void)
{
    struct stage2_parameter *p = stage2_get_parameters();
    struct wolfBoot_hook_ctx ctx;
    int rc;

    x86_hook_ctx_load(&ctx, p);
    rc = wolfBoot_hook_pbit(&ctx);
    p->bit_status = ctx.bit_status;
#ifdef WOLFBOOT_FSP_NVS_CACHE
    if (rc != WOLFBOOT_HOOK_CONTINUE &&
        (ctx.boot_flags & WOLFBOOT_BOOT_FAST_MEMINIT))
        fsp_nvs_reject();
#endif
    x86_hook_result(rc, "P-BIT");
}
#endif

struct mem_test_walk {
    uint64_t excl[MEM_TEST_MAX_EXCL][2];
    int n_excl;
    struct efi_hob *hob_list;
    wolfBoot_mem_range_cb cb;
    void *arg;
};

static void mem_test_exclude(struct mem_test_walk *w, uint64_t start,
                             uint64_t end)
{
    if (end <= start || w->n_excl >= MEM_TEST_MAX_EXCL)
        return;
    w->excl[w->n_excl][0] = start;
    w->excl[w->n_excl][1] = end;
    w->n_excl++;
}

/* Lowest-starting exclusion overlapping [start, end): the fixed list plus
 * every memory allocation HOB. Returns 0 if none overlaps. */
static int mem_test_next_excl(struct mem_test_walk *w, uint64_t start,
                              uint64_t end, uint64_t *ex_start,
                              uint64_t *ex_end)
{
    struct efi_hob *hob;
    uint64_t s, e;
    int i, found = 0;

    for (i = 0; i < w->n_excl; i++) {
        s = w->excl[i][0];
        e = w->excl[i][1];
        if (e > start && s < end && (!found || s < *ex_start)) {
            *ex_start = s;
            *ex_end = e;
            found = 1;
        }
    }
    for (hob = w->hob_list; hob_get_type(hob) != EFI_HOB_TYPE_END_OF_HOB_LIST;
         hob = hob_get_next(hob)) {
        if (hob_get_type(hob) != EFI_HOB_TYPE_MEMORY_ALLOCATION)
            continue;
        s = hob->u.memory_allocation.alloc_descriptor.memory_base_address;
        e = s + hob->u.memory_allocation.alloc_descriptor.memory_length;
        if (e > start && s < end && (!found || s < *ex_start)) {
            *ex_start = s;
            *ex_end = e;
            found = 1;
        }
    }
    return found;
}

static int mem_test_resource(uint64_t start, uint64_t length, uint32_t type,
                             void *arg)
{
    struct mem_test_walk *w = (struct mem_test_walk *)arg;
    uint64_t end = start + length;
    uint64_t ex_start, ex_end;
    int rc;

    if (type != EFI_RESOURCE_SYSTEM_MEMORY)
        return 0;
    /* Below 1MB holds the legacy areas; above 4GB is not mapped here */
    if (start < MEMORY_1MB)
        start = MEMORY_1MB;
    if (end > MEMORY_4GB)
        end = MEMORY_4GB;
    while (start < end) {
        if (!mem_test_next_excl(w, start, end, &ex_start, &ex_end))
            return w->cb(start, end - start, w->arg);
        if (ex_start > start) {
            rc = w->cb(start, ex_start - start, w->arg);
            if (rc != 0)
                return rc;
        }
        start = ex_end;
    }
    return 0;
}

#ifndef BUILD_LOADER_STAGE1
extern uint8_t _start_wolfboot[];
extern uint8_t _end_wb[];
extern uint8_t _fsp_s_base_start[];
extern uint8_t _start_fsp_s[];
extern uint8_t _end_fsp_s[];
#endif

int wolfBoot_mem_test_ranges(const struct wolfBoot_hook_ctx *ctx,
                             wolfBoot_mem_range_cb cb, void *arg)
{
    struct mem_test_walk w;
    struct efi_hob *hob;

    if (ctx == NULL || ctx->hob_list == NULL || cb == NULL)
        return -1;
    memset(&w, 0, sizeof(w));
    w.hob_list = (struct efi_hob *)ctx->hob_list;
    w.cb = cb;
    w.arg = arg;

    hob = (struct efi_hob *)ctx->hob_list;
    while (hob_get_type(hob) != EFI_HOB_TYPE_END_OF_HOB_LIST)
        hob = hob_get_next(hob);
    mem_test_exclude(&w, (uintptr_t)ctx->hob_list,
                     (uintptr_t)hob + hob_get_length(hob));
#ifndef BUILD_LOADER_STAGE1
    /* Stage 2 image and its header, FSP-S, and the stack, parameters and
     * page tables stage 1 placed at TOLUM and above */
    mem_test_exclude(&w, (uintptr_t)_start_wolfboot - IMAGE_HEADER_SIZE,
                     (uintptr_t)_end_wb);
    mem_test_exclude(&w, (uintptr_t)_fsp_s_base_start,
                     (uintptr_t)_fsp_s_base_start +
                     (uintptr_t)(_end_fsp_s - _start_fsp_s));
    mem_test_exclude(&w, stage2_get_parameters()->tolum, MEMORY_4GB);
#endif
    return hob_iterate_memory_map((struct efi_hob *)ctx->hob_list,
                                  mem_test_resource, &w);
}
