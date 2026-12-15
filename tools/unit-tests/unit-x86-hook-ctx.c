/* unit-x86-hook-ctx.c
 *
 * Unit tests for the x86 FSP P-BIT/POST hook helpers (src/x86/hook_ctx.c):
 * the context hand-off and the memory ranges offered to a destructive
 * memory test, against a synthetic HOB list.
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

#include <check.h>
#include <setjmp.h>
#include <stdint.h>
#include <string.h>

#include "stage2_params.h"

#ifndef BUILD_LOADER_STAGE1
/* The stage 2 build gets _start_wolfboot, _end_wb and the FSP-S symbols from
 * the linker (--defsym in the Makefile), as the stage 2 linker script would */
#define TEST_TOLUM 0x70000000U
static struct stage2_parameter g_params = { .tolum = TEST_TOLUM };

struct stage2_parameter *stage2_get_parameters(void)
{
    return &g_params;
}
#endif

/* reset() and panic() never return on the target: jump back to the test */
static jmp_buf g_jmp;
static int g_reset_count, g_reset_warm, g_panic_count;

void reset(uint8_t warm)
{
    g_reset_count++;
    g_reset_warm = warm;
    longjmp(g_jmp, 1);
}

void panic(void)
{
    g_panic_count++;
    longjmp(g_jmp, 2);
}

#ifdef WOLFBOOT_HOOK_PBIT
static int g_pbit_rc, g_reject_count, g_panic_hook_count;

int wolfBoot_hook_pbit(struct wolfBoot_hook_ctx *ctx)
{
    ctx->bit_status = 0x5A;
    return g_pbit_rc;
}

void fsp_nvs_reject(void)
{
    g_reject_count++;
}

void wolfBoot_hook_panic(void)
{
    g_panic_hook_count++;
}
#endif

#include "../../src/x86/hob.c"
#include "../../src/x86/hook_ctx.c"

/* HOB list in static storage: the non-PIE build keeps it below 4 GB, so it
 * falls inside the low system memory resource of test_clip_and_hob_list. */
static uint8_t g_hobs[0x1000] __attribute__((aligned(8)));
static uint8_t *g_hob_end;

static uint8_t *add_resource(uint8_t *p, uint32_t type, uint64_t start,
                             uint64_t len)
{
    struct efi_hob_resource_descriptor *h =
        (struct efi_hob_resource_descriptor *)p;

    h->header.hob_type = EFI_HOB_TYPE_RESOURCE_DESCRIPTOR;
    h->header.hob_length = sizeof(*h);
    h->resource_type = type;
    h->physical_start = start;
    h->resource_length = len;
    return p + sizeof(*h);
}

static uint8_t *add_alloc(uint8_t *p, uint64_t start, uint64_t len)
{
    struct efi_hob_memory_allocation *h =
        (struct efi_hob_memory_allocation *)p;

    h->header.hob_type = EFI_HOB_TYPE_MEMORY_ALLOCATION;
    h->header.hob_length = sizeof(*h);
    h->alloc_descriptor.memory_base_address = start;
    h->alloc_descriptor.memory_length = len;
    return p + sizeof(*h);
}

static void end_hobs(uint8_t *p)
{
    struct efi_hob_generic_header *h = (struct efi_hob_generic_header *)p;

    h->hob_type = EFI_HOB_TYPE_END_OF_HOB_LIST;
    h->hob_length = sizeof(*h);
    g_hob_end = p + sizeof(*h);
}

#define MAX_RANGES 16
static uint64_t g_start[MAX_RANGES], g_len[MAX_RANGES];
static int g_count, g_fail_at;

static int record(uint64_t start, uint64_t length, void *arg)
{
    (void)arg;
    ck_assert_int_lt(g_count, MAX_RANGES);
    g_start[g_count] = start;
    g_len[g_count] = length;
    g_count++;
    if (g_fail_at != 0 && g_count == g_fail_at)
        return 7;
    return 0;
}

static int run(void)
{
    struct wolfBoot_hook_ctx ctx;

    memset(&ctx, 0, sizeof(ctx));
    ctx.hob_list = g_hobs;
    g_count = 0;
    return wolfBoot_mem_test_ranges(&ctx, record, NULL);
}

static void reset_hobs(void)
{
    memset(g_hobs, 0, sizeof(g_hobs));
    g_fail_at = 0;
}

START_TEST(test_clip_and_hob_list)
{
    uint8_t *p;
    uint64_t hobs = (uintptr_t)g_hobs;

    reset_hobs();
    p = add_resource(g_hobs, EFI_RESOURCE_MEMORY_MAPPED_IO, 0x10000000,
                     0x1000000);
    p = add_resource(p, EFI_RESOURCE_SYSTEM_MEMORY, 0, 0x200000000ULL);
    end_hobs(p);
    ck_assert_uint_gt(hobs, MEMORY_1MB);
    ck_assert_uint_lt((uintptr_t)g_hob_end, MEMORY_4GB);

    ck_assert_int_eq(run(), 0);
    /* MMIO is skipped, below 1 MB and from 4 GB up are dropped, and the
     * HOB list itself is cut out */
    ck_assert_int_eq(g_count, 2);
    ck_assert_uint_eq(g_start[0], MEMORY_1MB);
    ck_assert_uint_eq(g_len[0], hobs - MEMORY_1MB);
    ck_assert_uint_eq(g_start[1], (uintptr_t)g_hob_end);
    ck_assert_uint_eq(g_start[1] + g_len[1], MEMORY_4GB);
}
END_TEST

START_TEST(test_allocation_hobs_are_excluded)
{
    uint8_t *p;

    reset_hobs();
    p = add_resource(g_hobs, EFI_RESOURCE_SYSTEM_MEMORY, 0x10000000,
                     0x10000000);
    /* overlapping, out of order, crossing either end of the resource */
    p = add_alloc(p, 0x12800000, 0x1000000);
    p = add_alloc(p, 0x12000000, 0x1000000);
    p = add_alloc(p, 0x1F000000, 0x2000000);
    p = add_alloc(p, 0x0F000000, 0x1001000);
    /* entirely outside the resource */
    p = add_alloc(p, 0x30000000, 0x1000);
    end_hobs(p);

    ck_assert_int_eq(run(), 0);
    ck_assert_int_eq(g_count, 2);
    ck_assert_uint_eq(g_start[0], 0x10001000);
    ck_assert_uint_eq(g_len[0], 0x12000000 - 0x10001000);
    ck_assert_uint_eq(g_start[1], 0x13800000);
    ck_assert_uint_eq(g_len[1], 0x1F000000 - 0x13800000);
}
END_TEST

START_TEST(test_adjacent_and_covering_allocations)
{
    uint8_t *p;

    reset_hobs();
    p = add_resource(g_hobs, EFI_RESOURCE_SYSTEM_MEMORY, 0x20000000,
                     0x100000);
    p = add_resource(p, EFI_RESOURCE_SYSTEM_MEMORY, 0x40000000, 0x100000);
    /* the first resource is split by two back-to-back allocations */
    p = add_alloc(p, 0x20010000, 0x10000);
    p = add_alloc(p, 0x20020000, 0x10000);
    /* the second is covered completely */
    p = add_alloc(p, 0x3FFFF000, 0x200000);
    end_hobs(p);

    ck_assert_int_eq(run(), 0);
    ck_assert_int_eq(g_count, 2);
    ck_assert_uint_eq(g_start[0], 0x20000000);
    ck_assert_uint_eq(g_len[0], 0x10000);
    ck_assert_uint_eq(g_start[1], 0x20030000);
    ck_assert_uint_eq(g_len[1], 0xD0000);
}
END_TEST

START_TEST(test_callback_error_stops_the_walk)
{
    uint8_t *p;

    reset_hobs();
    p = add_resource(g_hobs, EFI_RESOURCE_SYSTEM_MEMORY, 0x20000000,
                     0x100000);
    p = add_alloc(p, 0x20040000, 0x10000);
    p = add_resource(p, EFI_RESOURCE_SYSTEM_MEMORY, 0x40000000, 0x100000);
    end_hobs(p);

    g_fail_at = 2;
    ck_assert_int_eq(run(), 7);
    ck_assert_int_eq(g_count, 2);
    ck_assert_uint_eq(g_start[1], 0x20050000);
}
END_TEST

START_TEST(test_invalid_arguments)
{
    struct wolfBoot_hook_ctx ctx;

    reset_hobs();
    end_hobs(g_hobs);
    memset(&ctx, 0, sizeof(ctx));
    ck_assert_int_eq(wolfBoot_mem_test_ranges(NULL, record, NULL), -1);
    ck_assert_int_eq(wolfBoot_mem_test_ranges(&ctx, record, NULL), -1);
    ctx.hob_list = g_hobs;
    ck_assert_int_eq(wolfBoot_mem_test_ranges(&ctx, NULL, NULL), -1);
}
END_TEST

START_TEST(test_ctx_load)
{
    struct stage2_parameter p;
    struct wolfBoot_hook_ctx ctx;
    struct wolfBoot_reset_reason r;

    memset(&p, 0, sizeof(p));
    memset(&r, 0, sizeof(r));
    r.flags = WOLFBOOT_RESET_WATCHDOG | WOLFBOOT_RESET_RTC_LOST;
    r.raw[0] = 0xD8041038;
    r.raw[WOLFBOOT_RESET_RAW_WORDS - 1] = 0x12345678;
    memcpy((uint8_t *)&p + offsetof(struct stage2_parameter, reset), &r,
           sizeof(r));
    p.boot_flags = WOLFBOOT_BOOT_FAST_MEMINIT;
    p.bit_status = 0xA5;
    p.hobList = (uint32_t)(uintptr_t)g_hobs;

    x86_hook_ctx_load(&ctx, &p);
    ck_assert_int_eq(memcmp(&ctx.reset, &r, sizeof(r)), 0);
    ck_assert_uint_eq(ctx.boot_flags, WOLFBOOT_BOOT_FAST_MEMINIT);
    ck_assert_uint_eq(ctx.bit_status, 0xA5);
    ck_assert_ptr_eq(ctx.hob_list, g_hobs);
}
END_TEST

START_TEST(test_hook_result_continue_returns)
{
    x86_hook_result(WOLFBOOT_HOOK_CONTINUE, "test");
}
END_TEST

#ifndef BUILD_LOADER_STAGE1
START_TEST(test_stage2_exclusions)
{
    uint8_t *p;

    reset_hobs();
    p = add_resource(g_hobs, EFI_RESOURCE_SYSTEM_MEMORY, 0x20000000,
                     0x60000000);
    end_hobs(p);
    ck_assert_uint_lt((uintptr_t)g_hob_end, 0x20000000);

    ck_assert_int_eq(run(), 0);
    /* wolfBoot with its header, FSP-S and TOLUM up are cut out */
    ck_assert_int_eq(g_count, 3);
    ck_assert_uint_eq(g_start[0], 0x20000000);
    ck_assert_uint_eq(g_len[0], 0x30000000 - IMAGE_HEADER_SIZE - 0x20000000);
    ck_assert_uint_eq(g_start[1], 0x30200000);
    ck_assert_uint_eq(g_len[1], 0x40000000 - 0x30200000);
    ck_assert_uint_eq(g_start[2], 0x40080000);
    ck_assert_uint_eq(g_start[2] + g_len[2], TEST_TOLUM);
}
END_TEST

/* Runs the P-BIT hook with the given result and boot flags; returns 0 when
 * it came back, 1 after a reset and 2 after a halt */
static int run_pbit(int rc, uint32_t boot_flags)
{
    int jumped;

    g_pbit_rc = rc;
    g_params.boot_flags = boot_flags;
    g_params.bit_status = 0;
    g_reset_count = g_panic_count = g_reject_count = g_panic_hook_count = 0;
    g_reset_warm = -1;
    jumped = setjmp(g_jmp);
    if (jumped == 0)
        wolfBoot_run_pbit_hook();
    ck_assert_uint_eq(g_params.bit_status, 0x5A);
    return jumped;
}

START_TEST(test_pbit_continue)
{
    ck_assert_int_eq(run_pbit(WOLFBOOT_HOOK_CONTINUE,
                              WOLFBOOT_BOOT_FAST_MEMINIT), 0);
    ck_assert_int_eq(g_reject_count, 0);
    ck_assert_int_eq(g_panic_hook_count, 0);
}
END_TEST

START_TEST(test_pbit_reset_after_cached_training)
{
    /* the cached training is discarded and the reset is cold */
    ck_assert_int_eq(run_pbit(WOLFBOOT_HOOK_RESET,
                              WOLFBOOT_BOOT_FAST_MEMINIT), 1);
    ck_assert_int_eq(g_reject_count, 1);
    ck_assert_int_eq(g_reset_count, 1);
    ck_assert_int_eq(g_reset_warm, 0);
    ck_assert_int_eq(g_panic_hook_count, 0);
}
END_TEST

START_TEST(test_pbit_reset_after_full_training)
{
    ck_assert_int_eq(run_pbit(WOLFBOOT_HOOK_RESET, 0), 1);
    ck_assert_int_eq(g_reject_count, 0);
    ck_assert_int_eq(g_reset_warm, 0);
}
END_TEST

START_TEST(test_pbit_halt_runs_panic_hook)
{
    ck_assert_int_eq(run_pbit(WOLFBOOT_HOOK_HALT,
                              WOLFBOOT_BOOT_FAST_MEMINIT), 2);
    ck_assert_int_eq(g_panic_hook_count, 1);
    ck_assert_int_eq(g_panic_count, 1);
    ck_assert_int_eq(g_reject_count, 1);
    ck_assert_int_eq(g_reset_count, 0);
    /* any other non-zero result halts too */
    ck_assert_int_eq(run_pbit(7, 0), 2);
    ck_assert_int_eq(g_panic_hook_count, 1);
    ck_assert_int_eq(g_reject_count, 0);
}
END_TEST
#endif

static Suite *hook_ctx_suite(void)
{
    Suite *s = suite_create("x86-hook-ctx");
    TCase *tc = tcase_create("x86-hook-ctx");

#ifndef BUILD_LOADER_STAGE1
    tcase_add_test(tc, test_stage2_exclusions);
    tcase_add_test(tc, test_pbit_continue);
    tcase_add_test(tc, test_pbit_reset_after_cached_training);
    tcase_add_test(tc, test_pbit_reset_after_full_training);
    tcase_add_test(tc, test_pbit_halt_runs_panic_hook);
#else
    tcase_add_test(tc, test_clip_and_hob_list);
    tcase_add_test(tc, test_allocation_hobs_are_excluded);
    tcase_add_test(tc, test_adjacent_and_covering_allocations);
    tcase_add_test(tc, test_callback_error_stops_the_walk);
    tcase_add_test(tc, test_invalid_arguments);
    tcase_add_test(tc, test_ctx_load);
    tcase_add_test(tc, test_hook_result_continue_returns);
#endif
    suite_add_tcase(s, tc);
    return s;
}

int main(void)
{
    int fails;
    Suite *s = hook_ctx_suite();
    SRunner *sr = srunner_create(s);

    srunner_run_all(sr, CK_NORMAL);
    fails = srunner_ntests_failed(sr);
    srunner_free(sr);
    return fails;
}
