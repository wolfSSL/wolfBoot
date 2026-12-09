/* unit-stm32l0-uart-clock.c
 *
 * Copyright (C) 2026 wolfSSL Inc.
 *
 * This file is part of wolfBoot.
 *
 * wolfBoot is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include <check.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>

#define TARGET_stm32l0
#include "../../hal/uart/uart_drv_stm32l0.c"

static void setup(void)
{
    void *peripherals = mmap((void *)0x40000000, 0x30000,
        PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    void *gpio = mmap((void *)0x50000000, 0x1000,
        PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    ck_assert_ptr_eq(peripherals, (void *)0x40000000);
    ck_assert_ptr_eq(gpio, (void *)0x50000000);
}

static void teardown(void)
{
    ck_assert_int_eq(munmap((void *)0x40000000, 0x30000), 0);
    ck_assert_int_eq(munmap((void *)0x50000000, 0x1000), 0);
}

#ifdef UART_ALT_CONFIGURATION
#define TEST_UART_SEL_SHIFT 0U
#define TEST_OTHER_UART_SEL_SHIFT 2U
#else
#define TEST_UART_SEL_SHIFT 2U
#define TEST_OTHER_UART_SEL_SHIFT 0U
#endif

START_TEST(test_pclk_selection)
{
    uint32_t selection = (3U << TEST_UART_SEL_SHIFT) |
                         (2U << TEST_OTHER_UART_SEL_SHIFT) | (1U << 20);
    RCC_CCIPR = selection;
    ck_assert_int_eq(uart_init(115200, 8, 'N', 1), 0);
    ck_assert_uint_eq(UART_BRR, 278);
    ck_assert_uint_eq(RCC_CCIPR, selection & ~(3U << TEST_UART_SEL_SHIFT));
    ck_assert_uint_ne(UART_CR1 & UART_CR1_UART_ENABLE, 0);
}
END_TEST

START_TEST(test_invalid_divisors)
{
    RCC_CCIPR = 3U << TEST_UART_SEL_SHIFT;
    ck_assert_int_eq(uart_init(0, 8, 'N', 1), -1);
    ck_assert_int_eq(uart_init(1, 8, 'N', 1), -1);
    ck_assert_int_eq(uart_init(2200000, 8, 'N', 1), -1);
    ck_assert_int_eq(uart_init(UINT32_MAX, 8, 'N', 1), -1);
    ck_assert_int_eq(uart_init(488, 8, 'N', 1), -1);
    ck_assert_uint_eq(UART_CR1 & UART_CR1_UART_ENABLE, 0);
    ck_assert_uint_eq(RCC_CCIPR, 3U << TEST_UART_SEL_SHIFT);
    ck_assert_int_eq(uart_init(2000000, 8, 'N', 1), 0);
    ck_assert_uint_eq(UART_BRR, 16);
    ck_assert_int_eq(uart_init(489, 8, 'N', 1), 0);
    ck_assert_uint_eq(UART_BRR, 65440);
}
END_TEST

START_TEST(test_transmit_completion)
{
    UART_ISR = UART_ISR_TX_EMPTY;
#ifdef UART_ALT_CONFIGURATION
    ck_assert_int_eq(uart_tx(0x5a), 0);
    UART_ISR |= UART_ISR_TX_COMPLETE;
#endif
    ck_assert_int_eq(uart_tx(0xa5), 1);
    ck_assert_uint_eq(UART_TDR, 0xa5);
}
END_TEST

int main(void)
{
    Suite *suite = suite_create("stm32l0_uart_clock");
    TCase *tc = tcase_create("uart_init");
    SRunner *runner;
    int failures;

    tcase_add_checked_fixture(tc, setup, teardown);
    tcase_add_test(tc, test_pclk_selection);
    tcase_add_test(tc, test_invalid_divisors);
    tcase_add_test(tc, test_transmit_completion);
    suite_add_tcase(suite, tc);
    runner = srunner_create(suite);
    srunner_run_all(runner, CK_NORMAL);
    failures = srunner_ntests_failed(runner);
    srunner_free(runner);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
