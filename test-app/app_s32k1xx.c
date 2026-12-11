/* app_s32k1xx.c
 *
 * Test bare-metal application for NXP S32K1xx
 * Features:
 * - LED indicator based on firmware version (Green=v1, Blue=v>1)
 * - Interactive console with commands
 * - XMODEM firmware update support
 * - Partition and keystore information display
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

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include "hal.h"
#include "../hal/s32k1xx.h"
#include "wolfboot/wolfboot.h"
#include "keystore.h"
#include "target.h"
#include "image.h"
#ifdef ENABLE_WOLFIP
#include "wolfip_tftp_test.h"
#endif
#if defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
#include <wolfssl/wolfcrypt/settings.h>
#include <wolfssl/wolfcrypt/types.h>
#include <wolfssl/wolfcrypt/wc_port.h>
#ifdef WOLFSSL_NXP_CSEC
#include <wolfssl/wolfcrypt/port/nxp/csec_port.h>
#include "s32k1xx_csec_test.h"
/* SIM_FCFG1 DEPART reads 0xF until the FlexNVM is partitioned */
#define SIM_FCFG1 (*(volatile uint32_t*)0x4004804CU)
#endif
#endif

#ifdef TARGET_s32k1xx

/* RAMFUNCTION for test-app: code that runs during flash operations must be in RAM */
#ifdef RAM_CODE
    #define APP_RAMFUNCTION __attribute__((used,section(".ramcode"),long_call))
#else
    #define APP_RAMFUNCTION
#endif

/* ============== SysTick Timer ============== */

static volatile uint32_t jiffies = 0;
#ifdef ENABLE_WOLFIP
/* Upper 32 bits of the ms count, so the network timebase does not wrap */
static volatile uint32_t jiffies_hi = 0;
#endif

/* SysTick interrupt handler - called isr_systick to match startup_arm.c */
void isr_systick(void)
{
    jiffies++;
#ifdef ENABLE_WOLFIP
    if (jiffies == 0U) {
        jiffies_hi++;
    }
#endif
}

#if defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
/* Millisecond timebase for wolfcrypt_support.c */
uint32_t s32k1xx_time_ms(void)
{
    return jiffies;
}
#endif

#ifdef ENABLE_WOLFIP
/* Millisecond timebase for wolfip_tftp_test.c. 64 bits, so it is monotonic
 * across the 32-bit wrap of jiffies. */
uint64_t wolfip_test_get_ms(void)
{
    uint32_t hi, lo;

    /* Read again if SysTick carried into the upper word in between */
    do {
        hi = jiffies_hi;
        lo = jiffies;
    } while (hi != jiffies_hi);

    return ((uint64_t)hi << 32) | lo;
}
#endif

static void delay_ms(uint32_t ms)
{
    uint32_t start = jiffies;
    while ((jiffies - start) < ms) {
        __asm__ volatile ("wfi");
    }
}

/* Core clock in RUN mode: CLOCK_SPEED, or the FIRC when the 80 MHz SPLL
 * setup failed */
static uint32_t run_clock_hz = CLOCK_SPEED;

/* 1 ms tick from the core clock running at core_hz */
static void systick_set(uint32_t core_hz)
{
    SYST_RVR = (core_hz / 1000) - 1;
    SYST_CVR = 0;
    SYST_CSR = SYST_CSR_ENABLE | SYST_CSR_TICKINT | SYST_CSR_CLKSOURCE;
}

static void systick_init(void)
{
    systick_set(run_clock_hz);
}

/* ============== LED Functions ============== */

static void led_init(void)
{
    /* Enable clock to the LED ports */
    LED_BLUE_PCC |= PCC_CGC;
    LED_RED_PCC |= PCC_CGC;
    LED_GREEN_PCC |= PCC_CGC;

    /* Configure LED pins as GPIO */
    LED_BLUE_PCR = PORT_PCR_MUX_GPIO;
    LED_RED_PCR = PORT_PCR_MUX_GPIO;
    LED_GREEN_PCR = PORT_PCR_MUX_GPIO;

    /* Set as outputs */
    GPIO_PDDR(LED_BLUE_GPIO) |= (1UL << LED_PIN_BLUE);
    GPIO_PDDR(LED_RED_GPIO) |= (1UL << LED_PIN_RED);
    GPIO_PDDR(LED_GREEN_GPIO) |= (1UL << LED_PIN_GREEN);

    /* All LEDs off initially (active low) */
    GPIO_PSOR(LED_BLUE_GPIO) = (1UL << LED_PIN_BLUE);
    GPIO_PSOR(LED_RED_GPIO) = (1UL << LED_PIN_RED);
    GPIO_PSOR(LED_GREEN_GPIO) = (1UL << LED_PIN_GREEN);
}

static void led_green_on(void)
{
    GPIO_PCOR(LED_GREEN_GPIO) = (1UL << LED_PIN_GREEN);  /* Active low */
}

static void led_green_off(void)
{
    GPIO_PSOR(LED_GREEN_GPIO) = (1UL << LED_PIN_GREEN);
}

static void led_blue_on(void)
{
    GPIO_PCOR(LED_BLUE_GPIO) = (1UL << LED_PIN_BLUE);  /* Active low */
}

static void led_blue_off(void)
{
    GPIO_PSOR(LED_BLUE_GPIO) = (1UL << LED_PIN_BLUE);
}

static void APP_RAMFUNCTION led_red_on(void)
{
    GPIO_PCOR(LED_RED_GPIO) = (1UL << LED_PIN_RED);  /* Active low */
}

static void APP_RAMFUNCTION led_red_off(void)
{
    GPIO_PSOR(LED_RED_GPIO) = (1UL << LED_PIN_RED);
}

static void led_toggle_version(uint32_t version)
{
    if (version == 1) {
        GPIO_PTOR(LED_GREEN_GPIO) = (1UL << LED_PIN_GREEN);
    } else {
        GPIO_PTOR(LED_BLUE_GPIO) = (1UL << LED_PIN_BLUE);
    }
}

/* Set LED based on version: Green for v1, Blue for v>1 */
static void led_set_version(uint32_t version)
{
    /* Turn off both first */
    led_green_off();
    led_blue_off();

    if (version == 1) {
        led_green_on();
    } else if (version > 1) {
        led_blue_on();
    }
}

/* ============== System Control ============== */

void arch_reboot(void)
{
    SCB_AIRCR = AIRCR_VECTKEY | AIRCR_SYSRESETREQ;
    while (1) {
        __asm__ volatile ("wfi");
    }
}

/* ============== UART / Printf Support ============== */

#ifdef DEBUG_UART
/* UART functions are declared in s32k1xx.h and implemented in hal/s32k1xx.c */

/* Flag to block text output during XMODEM transfer */
static volatile int xmodem_active = 0;

/* ============== UART RX Interrupt Buffering ============== */
#define UART_RX_BUF_SIZE    512
static volatile uint8_t uart_rx_buf[UART_RX_BUF_SIZE];
static volatile uint32_t uart_rx_head = 0;  /* Write index (ISR writes here) */
static volatile uint32_t uart_rx_tail = 0;  /* Read index (app reads from here) */

/* Console LPUART RX Interrupt Handler */
void isr_debug_uart(void)
{
    uint32_t stat = LPUART_STAT;

    /* Clear only the error flags (write 1 to clear) - do NOT write other bits */
    uint32_t errors = stat & (LPUART_STAT_OR | LPUART_STAT_NF | LPUART_STAT_FE | LPUART_STAT_PF);
    if (errors) {
        LPUART_STAT = errors;  /* Write 1 to clear only error flags */
    }

    /* Read all available bytes from FIFO */
    while (LPUART_STAT & LPUART_STAT_RDRF) {
        uint8_t c = (uint8_t)(LPUART_DATA & 0xFF);
        uint32_t next_head = (uart_rx_head + 1) % UART_RX_BUF_SIZE;

        /* Store byte if buffer not full */
        if (next_head != uart_rx_tail) {
            uart_rx_buf[uart_rx_head] = c;
            uart_rx_head = next_head;
        }
        /* else: buffer full, discard byte */
    }
}

/* Read from RX buffer (for XMODEM) - returns number of bytes read
 * Must be RAMFUNCTION since it's called during flash operations */
static int APP_RAMFUNCTION uart_rx_isr(uint8_t *buf, int max_len)
{
    int count = 0;

    while (count < max_len && uart_rx_tail != uart_rx_head) {
        buf[count++] = uart_rx_buf[uart_rx_tail];
        uart_rx_tail = (uart_rx_tail + 1) % UART_RX_BUF_SIZE;
    }

    return count;
}

/* Check if RX data available */
static int uart_rx_available(void)
{
    return (uart_rx_head != uart_rx_tail) ? 1 : 0;
}

/* Read single character from RX buffer (for console) - returns 1 if char read, 0 if none */
static int uart_getc(char *c)
{
    if (uart_rx_tail != uart_rx_head) {
        *c = uart_rx_buf[uart_rx_tail];
        uart_rx_tail = (uart_rx_tail + 1) % UART_RX_BUF_SIZE;
        return 1;
    }
    return 0;
}

/* Enable LPUART RX interrupt */
static void uart_rx_irq_enable(void)
{
    /* Set interrupt priority lower than SysTick (higher number = lower priority)
     * SysTick defaults to priority 0, so set LPUART to 2 to ensure
     * jiffies keeps incrementing even during heavy UART traffic. */
    NVIC_SetPriority(LPUART_IRQn, 2);

    /* Enable LPUART interrupt in NVIC */
    NVIC_EnableIRQ(LPUART_IRQn);

    /* Enable Receiver Interrupt in LPUART */
    LPUART_CTRL |= LPUART_CTRL_RIE;
}

/* Print hex buffer (similar to stm32h5 style) */
#define LINE_LEN 16
static void print_hex(const uint8_t* buffer, uint32_t length, int dumpChars)
{
    uint32_t i, sz;

    if (!buffer) {
        printf("\tNULL\r\n");
        return;
    }

    while (length > 0) {
        sz = length;
        if (sz > LINE_LEN)
            sz = LINE_LEN;

        printf("\t");
        for (i = 0; i < LINE_LEN; i++) {
            if (i < length)
                printf("%02x ", buffer[i]);
            else
                printf("   ");
        }
        if (dumpChars) {
            printf("| ");
            for (i = 0; i < sz; i++) {
                if (buffer[i] > 31 && buffer[i] < 127)
                    printf("%c", buffer[i]);
                else
                    printf(".");
            }
        }
        printf("\r\n");

        buffer += sz;
        length -= sz;
    }
}
#endif /* DEBUG_UART */

/* ============== Partition State Names ============== */

static const char* part_state_name(uint8_t state, int state_retval)
{
    /* wolfBoot_get_partition_state() returns 0 when it read a state */
    if (state_retval != 0) {
        return "(no trailer)";
    }
    switch (state) {
        case IMG_STATE_NEW:      return "NEW";
        case IMG_STATE_UPDATING: return "UPDATING";
        case IMG_STATE_TESTING:  return "TESTING";
        case IMG_STATE_SUCCESS:  return "SUCCESS";
        default:                 return "UNKNOWN";
    }
}

/* ============== Key Type Names ============== */

static const char* key_type_name(uint32_t type)
{
    switch (type) {
        case AUTH_KEY_ECC256:  return "ECDSA P-256 (secp256r1)";
        case AUTH_KEY_ECC384:  return "ECDSA P-384 (secp384r1)";
        case AUTH_KEY_ECC521:  return "ECDSA P-521 (secp521r1)";
        case AUTH_KEY_RSA2048: return "RSA-2048";
        case AUTH_KEY_RSA3072: return "RSA-3072";
        case AUTH_KEY_RSA4096: return "RSA-4096";
        case AUTH_KEY_ED25519: return "Ed25519";
        case AUTH_KEY_ED448:   return "Ed448";
        case AUTH_KEY_LMS:     return "LMS";
        case AUTH_KEY_XMSS:    return "XMSS";
        case AUTH_KEY_ML_DSA:  return "ML-DSA";
        default:               return "Unknown";
    }
}

static const char* hash_type_name(void)
{
#ifdef WOLFBOOT_HASH_SHA256
    return "SHA-256";
#elif defined(WOLFBOOT_HASH_SHA384)
    return "SHA-384";
#elif defined(WOLFBOOT_HASH_SHA512)
    return "SHA-512";
#elif defined(WOLFBOOT_HASH_SHA3_384)
    return "SHA3-384";
#endif
    return "Unknown";
}

/* ============== Information Display ============== */

#ifdef DEBUG_UART
static void print_partition_info(void)
{
    uint32_t boot_ver, update_ver;
    uint8_t boot_state = 0, update_state = 0;
    int boot_state_ret, update_state_ret;

    boot_ver = wolfBoot_current_firmware_version();
    update_ver = wolfBoot_update_firmware_version();

    boot_state_ret = wolfBoot_get_partition_state(PART_BOOT, &boot_state);
    update_state_ret = wolfBoot_get_partition_state(PART_UPDATE, &update_state);

    printf("\r\n=== Partition Information ===\r\n");

    printf("Boot Partition:\r\n");
    printf("  Address: 0x%08lX\r\n", (unsigned long)WOLFBOOT_PARTITION_BOOT_ADDRESS);
    printf("  Version: %lu\r\n", (unsigned long)boot_ver);
    printf("  State:   %s\r\n", part_state_name(boot_state, boot_state_ret));

    printf("Update Partition:\r\n");
    printf("  Address: 0x%08lX\r\n", (unsigned long)WOLFBOOT_PARTITION_UPDATE_ADDRESS);
    printf("  Version: %lu\r\n", (unsigned long)update_ver);
    printf("  State:   %s\r\n", part_state_name(update_state, update_state_ret));

    printf("Swap Partition:\r\n");
    printf("  Address: 0x%08lX\r\n", (unsigned long)WOLFBOOT_PARTITION_SWAP_ADDRESS);
    printf("  Size:    %lu bytes\r\n", (unsigned long)WOLFBOOT_SECTOR_SIZE);
}

static void print_keystore_info(void)
{
#ifndef WOLFBOOT_NO_SIGN
    uint32_t n_keys;
    int i;

    printf("\r\n=== Keystore Information ===\r\n");

    n_keys = keystore_num_pubkeys();
    printf("Number of public keys: %lu\r\n", (unsigned long)n_keys);
    printf("Hash: %s\r\n", hash_type_name());

    for (i = 0; i < (int)n_keys; i++) {
        uint32_t size = keystore_get_size(i);
        uint32_t type = keystore_get_key_type(i);
        uint8_t* keybuf = keystore_get_buffer(i);

        printf("\r\nKey #%d:\r\n", i);
        printf("  Algorithm: %s\r\n", key_type_name(type));
        printf("  Size:      %lu bytes\r\n", (unsigned long)size);
        printf("  Data:\r\n");
        print_hex(keybuf, size, 0);
    }
#else
    printf("\r\n=== Keystore Information ===\r\n");
    printf("Signing disabled (SIGN=NONE)\r\n");
#endif /* !WOLFBOOT_NO_SIGN */
}

/* ============== XMODEM Transfer ============== */

#include "xmodem_rx.c"

static int cmd_update_xmodem(void)
{
    xmodem_state_t state;
    int ret;
    uint32_t erase_addr;
    int erase_ret;

    printf("Erasing update partition...\r\n");
#ifdef DEBUG_FLASH
    printf("  Address: 0x%08lX\r\n", (unsigned long)WOLFBOOT_PARTITION_UPDATE_ADDRESS);
    printf("  Size:    0x%08lX (%lu bytes)\r\n",
           (unsigned long)WOLFBOOT_PARTITION_SIZE,
           (unsigned long)WOLFBOOT_PARTITION_SIZE);
#endif

    hal_flash_unlock();

#ifdef DEBUG_FLASH
    /* Erase sector by sector with debug output */
    erase_addr = WOLFBOOT_PARTITION_UPDATE_ADDRESS;
    while (erase_addr < WOLFBOOT_PARTITION_UPDATE_ADDRESS + WOLFBOOT_PARTITION_SIZE) {
        printf("  Erasing sector at 0x%08lX...", (unsigned long)erase_addr);
        fflush(stdout);

        erase_ret = hal_flash_erase(erase_addr, WOLFBOOT_SECTOR_SIZE);
        if (erase_ret != 0) {
            printf(" FAILED (%d)\r\n", erase_ret);
            hal_flash_lock();
            return -1;
        }
        printf(" OK\r\n");
        erase_addr += WOLFBOOT_SECTOR_SIZE;
    }
#else
    (void)erase_addr;
    erase_ret = hal_flash_erase(WOLFBOOT_PARTITION_UPDATE_ADDRESS,
                                WOLFBOOT_PARTITION_SIZE);
    if (erase_ret != 0) {
        printf("Erase FAILED (%d)\r\n", erase_ret);
        hal_flash_lock();
        return -1;
    }
#endif

    printf("Done.\r\n");
    printf("Waiting for XMODEM transfer...\r\n");
    printf("(Send file now using XMODEM-CRC protocol)\r\n");

    /* Flush all printf output before starting XMODEM */
    fflush(stdout);
    /* Wait for UART TX to complete */
    while (!(LPUART_STAT & LPUART_STAT_TC)) {}

    /* Drain any pending RX data before starting XMODEM */
    {
        char c;
        while (uart_getc(&c) > 0) {}  /* Use ISR buffer, not hardware */
    }

    /* Small delay to ensure clean start */
    delay_ms(100);

    /* Block all printf output during XMODEM */
    xmodem_active = 1;

    /* Run the receive loop from RAM */
    ret = xmodem_receive_ram(&state);

    /* Re-enable printf output */
    xmodem_active = 0;

    hal_flash_lock();

    /* Wait for sender to finish and drain any pending RX data.
     * This prevents printf output from mixing with XMODEM retransmits. */
    {
        char c;
        delay_ms(3000);  /* Wait for sender to give up */
        /* The RX interrupt holds what arrived: drain its buffer */
        while (uart_getc(&c) > 0) {}
    }

    printf("\r\nTransfer %s\r\n", (ret == 0) ? "complete!" : "failed.");
    printf("XMODEM stats: recv=%lu, crc_fail=%lu, num_fail=%lu, soh_fail=%lu, timeouts=%lu\r\n",
           (unsigned long)state.pkts_received, (unsigned long)state.pkts_crc_fail,
           (unsigned long)state.pkts_num_fail, (unsigned long)state.pkts_soh_fail,
           (unsigned long)state.timeouts);

    if (ret == 0) {
        uint32_t update_ver = wolfBoot_update_firmware_version();
        if (update_ver != 0) {
            printf("New firmware version: %lu\r\n", (unsigned long)update_ver);
            printf("Triggering update...\r\n");
            wolfBoot_update_trigger();
            printf("Reboot to apply update.\r\n");
        } else {
            printf("Warning: No valid image detected\r\n");
        }
    }

    led_red_off();
    return ret;
}

/* ============== Console Commands ============== */

static int cmd_help(const char *args);
static int cmd_info(const char *args);
static int cmd_success(const char *args);
static int cmd_reboot(const char *args);
static int cmd_update(const char *args);
static int cmd_timestamp(const char *args);
static int cmd_trigger(const char *args);
static int cmd_status(const char *args);
#ifdef ENABLE_WOLFIP
static int cmd_network(const char *args);
#endif
#ifdef WOLFCRYPT_TEST
static int cmd_wolfcrypt(const char *args);
#endif
#ifdef WOLFCRYPT_BENCHMARK
static int cmd_benchmark(const char *args);
#endif

typedef struct {
    int (*fn)(const char *args);
    const char* name;
    const char* help;
} console_cmd_t;

static const console_cmd_t commands[] = {
    {cmd_help,      "help",     "Show this help message"},
    {cmd_info,      "info",     "Display partition and key info"},
    {cmd_status,    "status",   "Show partition versions and states"},
    {cmd_success,   "success",  "Mark firmware as successful"},
    {cmd_trigger,   "trigger",  "Trigger update (if update image in flash)"},
    {cmd_update,    "update",   "Update firmware via XMODEM"},
    {cmd_timestamp, "timestamp", "Show current system time"},
#ifdef ENABLE_WOLFIP
    {cmd_network,   "network",  "Run the wolfIP network test"},
#endif
#ifdef WOLFCRYPT_TEST
    {cmd_wolfcrypt, "wolfcrypt", "Run the wolfCrypt test"},
#endif
#ifdef WOLFCRYPT_BENCHMARK
    {cmd_benchmark, "benchmark", "Run the wolfCrypt benchmark"},
#endif
#if defined(WOLFSSL_NXP_CSEC_HAVE_AES) && defined(WOLFSSL_NXP_CSEC_HAVE_CMAC)
    {cmd_csec,      "csec",     "Test and time AES/CMAC on CSEc"},
#ifdef WOLFSSL_SHE
    {cmd_she,       "she",      "Test SHE on CSEc ('she update' writes KEY_3)"},
#endif
    {cmd_csecflash, "csecflash", "Test and time CSEc CMAC over flash"},
#endif
    {cmd_reboot,    "reboot",   "Reboot the system"},
    {NULL, NULL, NULL}
};

static int cmd_help(const char *args)
{
    int i;
    (void)args;
    printf("\r\nAvailable commands:\r\n");
    for (i = 0; commands[i].name != NULL; i++) {
        printf("  %s - %s\r\n", commands[i].name, commands[i].help);
    }
    return 0;
}

static int cmd_info(const char *args)
{
    (void)args;
    print_partition_info();
    print_keystore_info();
    return 0;
}

static int cmd_success(const char *args)
{
    (void)args;
    wolfBoot_success();
    printf("Firmware marked as successful.\r\n");
    return 0;
}

static int cmd_timestamp(const char *args)
{
    (void)args;
    printf("Current systick: %lu ms\r\n", (unsigned long)jiffies);
    return 0;
}

static int cmd_status(const char *args)
{
    uint32_t boot_ver, update_ver;
    uint8_t boot_state, update_state;
    int ret;
    (void)args;

    boot_ver = wolfBoot_current_firmware_version();
    update_ver = wolfBoot_update_firmware_version();

    printf("\r\n=== Partition Status ===\r\n");
    printf("Boot Partition:   v%lu @ 0x%lX\r\n",
           (unsigned long)boot_ver, (unsigned long)WOLFBOOT_PARTITION_BOOT_ADDRESS);

    ret = wolfBoot_get_partition_state(PART_BOOT, &boot_state);
    if (ret == 0) {
        printf("  State: %s (0x%02X)\r\n",
               (boot_state == IMG_STATE_SUCCESS) ? "SUCCESS" :
               (boot_state == IMG_STATE_TESTING) ? "TESTING" :
               (boot_state == IMG_STATE_UPDATING) ? "UPDATING" : "NEW",
               boot_state);
    } else {
        printf("  State: (no trailer)\r\n");
    }

    printf("Update Partition: v%lu @ 0x%lX\r\n",
           (unsigned long)update_ver, (unsigned long)WOLFBOOT_PARTITION_UPDATE_ADDRESS);

    ret = wolfBoot_get_partition_state(PART_UPDATE, &update_state);
    if (ret == 0) {
        printf("  State: %s (0x%02X)\r\n",
               (update_state == IMG_STATE_SUCCESS) ? "SUCCESS" :
               (update_state == IMG_STATE_TESTING) ? "TESTING" :
               (update_state == IMG_STATE_UPDATING) ? "UPDATING" : "NEW",
               update_state);
    } else {
        printf("  State: (no trailer)\r\n");
    }

    if (update_ver > 0 && update_ver > boot_ver) {
        printf("\r\nUpdate available! Use 'trigger' command to start update.\r\n");
    }

    return 0;
}

static int cmd_trigger(const char *args)
{
    uint32_t update_ver;
    (void)args;

    update_ver = wolfBoot_update_firmware_version();
    if (update_ver == 0) {
        printf("No update image found in update partition.\r\n");
        return -1;
    }

    printf("Update image version: %lu\r\n", (unsigned long)update_ver);
    printf("Triggering update...\r\n");
    wolfBoot_update_trigger();
    printf("Update triggered. Use 'reboot' to start update.\r\n");
    return 0;
}

static int cmd_reboot(const char *args)
{
    (void)args;
    printf("Rebooting...\r\n");
    fflush(stdout);
    delay_ms(100);  /* Allow UART to flush */
    arch_reboot();
    return 0;
}

static int cmd_update(const char *args)
{
    (void)args;
    return cmd_update_xmodem();
}

#ifdef ENABLE_WOLFIP
/* S32K1XX_HSRUN_SPEED_TEST runs the throughput server in HSRUN at 112 MHz
 * and returns to RUN at 80 MHz after it, before anything can write flash.
 * The ENET driver is started inside, so it times itself at 112 MHz. */
#if defined(S32K1XX_HSRUN_SPEED_TEST) && defined(WOLFIP_SPEED_TEST) && \
    !defined(WOLFBOOT_TEST_TFTP)
#ifndef S32K1XX_CLOCK_80MHZ
#error "S32K1XX_HSRUN_SPEED_TEST needs S32K1XX_CLOCK_80MHZ"
#endif
#define NETWORK_TEST_HSRUN
#endif

#ifdef NETWORK_TEST_HSRUN
/* Back to RUN at 80 MHz, or the FIRC if the SPLL fails. -2 leaves the clock
 * and power mode unknown, possibly HSRUN where flash cannot be written, so
 * the console must not come back: reset instead. */
static void network_clock_run(void)
{
    int ret = s32k1xx_clock_run();

    if (ret == -2) {
        /* the LPUART runs from the FIRC, which may be the clock that failed */
        if ((SCG_FIRCCSR & SCG_FIRCCSR_FIRCVLD) != 0U) {
            printf("Clock recovery failed, resetting\r\n");
            while (!(LPUART_STAT & LPUART_STAT_TC)) {}
        }
        arch_reboot();
    }
    if (ret == 0) {
        run_clock_hz = CLOCK_SPEED;
    }
    else {
        run_clock_hz = S32K1XX_FIRC_CLOCK_SPEED;
        printf("80 MHz clock failed (%d), running at 48 MHz\r\n", ret);
    }
    systick_set(run_clock_hz);
}
#endif

static int cmd_network(const char *args)
{
#ifdef NETWORK_TEST_HSRUN
    int ret;
#endif

    (void)args;
#ifdef NETWORK_TEST_HSRUN
    ret = s32k1xx_clock_hsrun();
    if (ret == 0) {
        systick_set(S32K1XX_HSRUN_CLOCK_SPEED);
    }
    else {
        printf("HSRUN failed (%d), running the test in RUN mode\r\n", ret);
        network_clock_run();
    }
#endif
    wolfip_tftp_test_report();
#ifdef NETWORK_TEST_HSRUN
    if (ret == 0)
        network_clock_run();
#endif
    return 0;
}

/* Non-zero when Ctrl-C arrived on the console. Other input is discarded. */
int wolfip_test_abort(void)
{
    char c;
    int ctrl_c = 0;

    while (uart_getc(&c) > 0) {
        if (c == 0x03)
            ctrl_c = 1;
    }
    return ctrl_c;
}
#endif

#if defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
#ifdef WOLFCRYPT_TEST
int wolfcrypt_test(void *args);
#endif
#ifdef WOLFCRYPT_BENCHMARK
int benchmark_test(void *args);
#endif

/* 1 once wolfCrypt and, with CSEc, the device are ready */
static int wolfcrypt_ready = 0;

/* Holds a wolfCrypt reference for the life of the app, so the init and
 * cleanup pairs inside the test and the benchmark keep the CSEc device
 * registered. */
static void wolfcrypt_backend_init(void)
{
    int ret;
#ifdef WOLFSSL_NXP_CSEC
    byte status = 0;
    uint32_t start;
#endif

    ret = wolfCrypt_Init();
    if (ret != 0) {
        printf("wolfCrypt_Init failed: %d\r\n", ret);
        return;
    }
#ifdef WOLFSSL_NXP_CSEC
    ret = wc_Csec_RegisterDevice(WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_Csec_GetStatus(&status);
    if (ret != 0) {
        /* WC_USE_DEVID names the device: without it wolfCrypt would run in
         * software and the results would be mislabeled */
        printf("wolfCrypt backend: CSEc registration failed: %d\r\n", ret);
        return;
    }
    printf("wolfCrypt backend: CSEc offload (FCSESTAT 0x%02x)\r\n",
        (unsigned int)status);
    /* The first seed runs CMD_INIT_RNG, which can take hundreds of ms, so
     * do it here instead of inside the first test */
    start = jiffies;
    ret = wc_Csec_GenerateSeed(NULL, 0);
    if (ret == 0)
        ret = wc_Csec_GetStatus(&status);
    if (ret != 0) {
        printf("CSEc RNG init failed: %d\r\n", ret);
        if (((SIM_FCFG1 >> 12) & 0xFU) == 0xFU)
            printf("FlexNVM is not partitioned for CSEc: run "
                "csec_pyocd.py pgmpart\r\n");
        return;
    }
    printf("CSEc RNG ready in %u ms (FCSESTAT 0x%02x)\r\n",
        (unsigned int)(jiffies - start), (unsigned int)status);
#else
    printf("wolfCrypt backend: software only\r\n");
#endif
    wolfcrypt_ready = 1;
}

#ifdef WOLFSSL_NXP_CSEC
uint32_t s32k1xx_core_hz(void)
{
    return run_clock_hz;
}
#endif

int wolfcrypt_check_ready(void)
{
    if (!wolfcrypt_ready) {
        printf("wolfCrypt backend not available\r\n");
        return -1;
    }
    /* CSEc commands are rejected in HSRUN; the app stays in RUN otherwise */
    printf("Core clock: %lu Hz\r\n", (unsigned long)run_clock_hz);
    return 0;
}
#endif

#ifdef WOLFCRYPT_TEST
static int cmd_wolfcrypt(const char *args)
{
    /* test.c sets up its static memory pool once; a second run would
     * partition it again over the live heap */
    static int ran = 0;
    int ret;

    (void)args;
    if (ran) {
        printf("The wolfCrypt test runs once per boot; reboot to run it "
            "again\r\n");
        return -1;
    }
    if (wolfcrypt_check_ready() != 0)
        return -1;
    ran = 1;
    ret = wolfcrypt_test(NULL);
    printf("wolfCrypt test: %s (%d)\r\n", (ret == 0) ? "passed" : "FAILED",
        ret);
    return ret;
}
#endif

#ifdef WOLFCRYPT_BENCHMARK
static int cmd_benchmark(const char *args)
{
    int ret;

    (void)args;
    if (wolfcrypt_check_ready() != 0)
        return -1;
    ret = benchmark_test(NULL);
    printf("wolfCrypt benchmark: %s (%d)\r\n",
        (ret == 0) ? "done" : "FAILED", ret);
    return ret;
}
#endif

static int parse_command(char* cmd)
{
    int i;
    char* args = strchr(cmd, ' ');

    /* Anything after the first space is passed as the command's args */
    if (args != NULL) {
        *args++ = '\0';
        while (*args == ' ')
            args++;
    }
    for (i = 0; commands[i].name != NULL; i++) {
        if (strcmp(cmd, commands[i].name) == 0) {
            return commands[i].fn(args);
        }
    }
    printf("Unknown command: %s\r\n", cmd);
    printf("Type 'help' for available commands.\r\n");
    return -1;
}

#define CMD_BUF_SIZE 64

static void console_loop(void)
{
    char cmd[CMD_BUF_SIZE];
    int idx;
    char c;

    while (1) {
        printf("\r\ncmd> ");
        fflush(stdout);
        idx = 0;

        while (idx < CMD_BUF_SIZE - 1) {
            int ret = uart_getc(&c);
            if (ret > 0) {
                if (c == '\r' || c == '\n') {
                    printf("\r\n");
                    break;
                } else if (c == 0x08 || c == 0x7F) {  /* Backspace */
                    if (idx > 0) {
                        printf("\b \b");
                        fflush(stdout);
                        idx--;
                    }
                } else if (c >= 32 && c < 127) {
                    printf("%c", c);
                    fflush(stdout);
                    cmd[idx++] = c;
                }
            }
            /* No delay - tight polling loop for responsive input */
        }

        cmd[idx] = '\0';
        if (idx > 0) {
            parse_command(cmd);
        }
    }
}
#endif /* DEBUG_UART */

/* ============== Clock Functions ============== */

/* Ensure FIRC (48 MHz) is enabled for UART */
static void clock_ensure_firc(void)
{
    /* Check if FIRC is valid */
    if (!(SCG_FIRCCSR & SCG_FIRCCSR_FIRCVLD)) {
        /* Enable FIRC if not already enabled */
        SCG_FIRCDIV = (1UL << 8) | (1UL << 0);  /* FIRCDIV1=/1, FIRCDIV2=/1 */
        SCG_FIRCCFG = 0;  /* Range 0: 48 MHz */
        SCG_FIRCCSR = SCG_FIRCCSR_FIRCEN;

        /* Wait for FIRC valid */
        while (!(SCG_FIRCCSR & SCG_FIRCCSR_FIRCVLD)) {}
    }

    /* Ensure system is running from FIRC */
    if ((SCG_CSR & SCG_CSR_SCS_MASK) != SCG_CSR_SCS_FIRC) {
        SCG_RCCR = SCG_xCCR_SCS_FIRC |
                   (0UL << SCG_xCCR_DIVCORE_SHIFT) |
                   (0UL << SCG_xCCR_DIVBUS_SHIFT) |
                   (1UL << SCG_xCCR_DIVSLOW_SHIFT);

        /* Wait for clock switch */
        while ((SCG_CSR & SCG_CSR_SCS_MASK) != SCG_CSR_SCS_FIRC) {}
    }
}

/* ============== Main Entry Point ============== */

void main(void)
{
    uint32_t version;
#ifdef S32K1XX_CLOCK_80MHZ
    int clock_ret;
#endif
#ifdef S32K1XX_CODE_CACHE
    int cache_ret;
#endif

    /* Disable watchdog - bootloader may have enabled it */
    WDOG_CNT = WDOG_CNT_UNLOCK;
    while (!(WDOG_CS & WDOG_CS_ULK)) {}
    WDOG_TOVAL = 0xFFFF;
    WDOG_CS = WDOG_CS_UPDATE | WDOG_CS_CMD32EN | WDOG_CS_CLK_LPO;  /* Disabled, but updatable */
    while (!(WDOG_CS & WDOG_CS_RCS)) {}

    /* Ensure FIRC clock is running at 48 MHz for UART */
    clock_ensure_firc();
#ifdef S32K1XX_CLOCK_80MHZ
    /* wolfBoot hands over on SIRC or FIRC: run the core at 80 MHz, or stay
     * on the FIRC if that fails. The UART stays on FIRC; SysTick follows
     * run_clock_hz. */
    clock_ret = s32k1xx_clock_80mhz();
    if (clock_ret != 0)
        run_clock_hz = S32K1XX_FIRC_CLOCK_SPEED;
#endif
#ifdef S32K1XX_CODE_CACHE
    cache_ret = s32k1xx_code_cache_enable();
#endif

#ifdef DEBUG_UART
    /* Reinitialize UART - bootloader may have changed settings in hal_prepare_boot */
    uart_init();
    /* Enable interrupt-based RX buffering for reliable XMODEM transfers */
    uart_rx_irq_enable();
    /* Disable stdout buffering to prevent delayed output during XMODEM */
    setvbuf(stdout, NULL, _IONBF, 0);
#endif

    /* Initialize test-app hardware */
    systick_init();
    led_init();

    /* Enable interrupts */
    __asm__ volatile ("cpsie i");

    /* Get current firmware version */
    version = wolfBoot_current_firmware_version();

    /* Set LED based on version: Green for v1, Blue for v>1 */
    led_set_version(version);

#ifdef DEBUG_UART
    printf("\r\n");
    printf("========================================\r\n");
#ifdef MCXE247
    printf("MCXE247 wolfBoot Test Application\r\n");
#else
    printf("S32K1xx wolfBoot Test Application\r\n");
#endif
    printf("Copyright 2025-2026 wolfSSL Inc.\r\n");
    printf("========================================\r\n");
    printf("Firmware Version: %lu\r\n", (unsigned long)version);
#ifdef S32K1XX_CLOCK_80MHZ
    /* -2: the clock is unknown, so SysTick and every timeout are too. Carry
     * on, as wolfBoot does: the app starts in RUN, never HSRUN, and a reset
     * would only repeat it. */
    if (clock_ret == -2)
        printf("80 MHz clock failed, FIRC fallback failed: clock unknown\r\n");
    else if (clock_ret != 0)
        printf("80 MHz clock failed (%d), running at 48 MHz\r\n", clock_ret);
#endif
#ifdef S32K1XX_CODE_CACHE
    if (cache_ret != 0)
        printf("Code cache invalidate failed, cache off\r\n");
#endif

    /* Auto-mark success for testing if version > 1 */
    if (version > 1) {
        uint8_t state = 0;
        wolfBoot_get_partition_state(PART_BOOT, &state);
        if (state == IMG_STATE_TESTING) {
            printf("Testing state detected, marking success...\r\n");
            wolfBoot_success();
        }
    }

    /* Show initial info */
    print_partition_info();

#if defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
    wolfcrypt_backend_init();
#endif

    printf("\r\nType 'help' for available commands.\r\n");

    /* Enter interactive console */
    console_loop();
#else
    /* No UART - just blink LED */
    while (1) {
        led_toggle_version(version);
        delay_ms(500);
    }
#endif
}

/* ============== Syscalls for printf support ============== */

int _getpid(void)
{
    return 1;
}

int _kill(int pid, int sig)
{
    (void)pid;
    (void)sig;
    return -1;
}

void _exit(int status)
{
    _kill(status, -1);
    while (1) {}
}

int _read(int file, char *ptr, int len)
{
    (void)file;
    (void)ptr;
    (void)len;
    return -1;
}

int _write(int file, char *ptr, int len)
{
    (void)file;
#ifdef DEBUG_UART
    /* Block text output during XMODEM to prevent protocol interference */
    if (!xmodem_active) {
        uart_write(ptr, len);
    }
#else
    (void)ptr;
#endif
    return len;
}

int _close(int file)
{
    (void)file;
    return -1;
}

int _isatty(int file)
{
    (void)file;
    return 1;
}

int _lseek(int file, int ptr, int dir)
{
    (void)file;
    (void)ptr;
    (void)dir;
    return 0;
}

int _fstat(int file, struct stat *st)
{
    (void)file;
    st->st_mode = S_IFCHR;
    return 0;
}

/* Back-end for malloc, used for printf */
extern unsigned int _end;  /* From linker script: end of BSS */
extern unsigned int _end_stack;  /* From linker script: end of RAM */

void *_sbrk(int incr)
{
    static unsigned char *heap = NULL;
    unsigned char *prev_heap;

    if (heap == NULL) {
        heap = (unsigned char *)&_end;
    }

    prev_heap = heap;

    /* Align increment to 4 bytes */
    if (((incr >> 2) << 2) != incr)
        incr = ((incr >> 2) + 1) << 2;

    /* Check we don't overflow into the stack */
    if ((heap + incr) > (unsigned char *)&_end_stack) {
        return (void *)-1;
    }

    heap += incr;
    return prev_heap;
}

#endif /* TARGET_s32k1xx */
