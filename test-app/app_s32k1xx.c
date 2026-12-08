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
#include <wolfssl/wolfcrypt/aes.h>
#include <wolfssl/wolfcrypt/cmac.h>
#include <wolfssl/wolfcrypt/error-crypt.h>
#include <wolfssl/wolfcrypt/hash.h>
#ifdef WOLFSSL_SHE
#include <wolfssl/wolfcrypt/wc_she.h>
#endif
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
#if defined(WOLFSSL_NXP_CSEC_HAVE_AES) && defined(WOLFSSL_NXP_CSEC_HAVE_CMAC)
static int cmd_csec(const char *args);
#ifdef WOLFSSL_SHE
static int cmd_she(const char *args);
#endif
static int cmd_csecflash(const char *args);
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
    {cmd_she,       "she",      "Test SHE key update on CSEc (writes KEY_3)"},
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
        return;
    }
    printf("CSEc RNG ready in %u ms (FCSESTAT 0x%02x)\r\n",
        (unsigned int)(jiffies - start), (unsigned int)status);
#else
    printf("wolfCrypt backend: software only\r\n");
#endif
    wolfcrypt_ready = 1;
}

static int wolfcrypt_check_ready(void)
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
    int ret;

    (void)args;
    if (wolfcrypt_check_ready() != 0)
        return -1;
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

#if defined(WOLFSSL_NXP_CSEC_HAVE_AES) && defined(WOLFSSL_NXP_CSEC_HAVE_CMAC)
/* Slot keys loaded by tools/scripts/mcxe247/e247_csec_load_test_keys.cmm:
 * KEY_1 encrypts, KEY_2 MACs, both hold the NIST SP 800-38A/38B key. The
 * she command owns KEY_3, and KEY_4 is expected to stay empty. */
static const byte csec_aes_id[1] = { WC_CSEC_KEY_N(1) };
static const byte csec_mac_id[1] = { WC_CSEC_KEY_N(2) };
static const byte csec_empty_id[1] = { WC_CSEC_KEY_N(4) };

static const byte nist_key[16] = {
    0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
    0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c
};
static const byte nist_iv[16] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f
};
/* SP 800-38A F.1.1 / F.2.1 plaintext, also the SP 800-38B message */
static const byte nist_pt[64] = {
    0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96,
    0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a,
    0xae, 0x2d, 0x8a, 0x57, 0x1e, 0x03, 0xac, 0x9c,
    0x9e, 0xb7, 0x6f, 0xac, 0x45, 0xaf, 0x8e, 0x51,
    0x30, 0xc8, 0x1c, 0x46, 0xa3, 0x5c, 0xe4, 0x11,
    0xe5, 0xfb, 0xc1, 0x19, 0x1a, 0x0a, 0x52, 0xef,
    0xf6, 0x9f, 0x24, 0x45, 0xdf, 0x4f, 0x9b, 0x17,
    0xad, 0x2b, 0x41, 0x7b, 0xe6, 0x6c, 0x37, 0x10
};
static const byte nist_ecb[64] = {
    0x3a, 0xd7, 0x7b, 0xb4, 0x0d, 0x7a, 0x36, 0x60,
    0xa8, 0x9e, 0xca, 0xf3, 0x24, 0x66, 0xef, 0x97,
    0xf5, 0xd3, 0xd5, 0x85, 0x03, 0xb9, 0x69, 0x9d,
    0xe7, 0x85, 0x89, 0x5a, 0x96, 0xfd, 0xba, 0xaf,
    0x43, 0xb1, 0xcd, 0x7f, 0x59, 0x8e, 0xce, 0x23,
    0x88, 0x1b, 0x00, 0xe3, 0xed, 0x03, 0x06, 0x88,
    0x7b, 0x0c, 0x78, 0x5e, 0x27, 0xe8, 0xad, 0x3f,
    0x82, 0x23, 0x20, 0x71, 0x04, 0x72, 0x5d, 0xd4
};
static const byte nist_cbc[64] = {
    0x76, 0x49, 0xab, 0xac, 0x81, 0x19, 0xb2, 0x46,
    0xce, 0xe9, 0x8e, 0x9b, 0x12, 0xe9, 0x19, 0x7d,
    0x50, 0x86, 0xcb, 0x9b, 0x50, 0x72, 0x19, 0xee,
    0x95, 0xdb, 0x11, 0x3a, 0x91, 0x76, 0x78, 0xb2,
    0x73, 0xbe, 0xd6, 0xb8, 0xe3, 0xc1, 0x74, 0x3b,
    0x71, 0x16, 0xe6, 0x9e, 0x22, 0x22, 0x95, 0x16,
    0x3f, 0xf1, 0xca, 0xa1, 0x68, 0x1f, 0xac, 0x09,
    0x12, 0x0e, 0xca, 0x30, 0x75, 0x86, 0xe1, 0xa7
};
/* SP 800-38B D.1 AES-128 examples 1 to 4 */
static const word32 nist_cmac_len[4] = { 0, 16, 40, 64 };
static const byte nist_cmac[4][16] = {
    { 0xbb, 0x1d, 0x69, 0x29, 0xe9, 0x59, 0x37, 0x28,
      0x7f, 0xa3, 0x7d, 0x12, 0x9b, 0x75, 0x67, 0x46 },
    { 0x07, 0x0a, 0x16, 0xb4, 0x6b, 0x4d, 0x41, 0x44,
      0xf7, 0x9b, 0xdd, 0x9d, 0xd0, 0x4a, 0x28, 0x7c },
    { 0xdf, 0xa6, 0x67, 0x47, 0xde, 0x9a, 0xe6, 0x30,
      0x30, 0xca, 0x32, 0x61, 0x14, 0x97, 0xc8, 0x27 },
    { 0x51, 0xf0, 0xbe, 0xbf, 0x7e, 0x3b, 0x9d, 0x92,
      0xfc, 0x49, 0x74, 0x17, 0x79, 0x36, 0x3c, 0xfe }
};

#define CSEC_BUF_SZ 1024
static Aes csec_aes;
static Aes csec_sw;
static Aes csec_ram;
static Cmac csec_cmac;
static Cmac csec_sw_cmac;
static byte csec_buf[CSEC_BUF_SZ];
static byte csec_out[CSEC_BUF_SZ];
static byte csec_ref[CSEC_BUF_SZ];

static int csec_check(const char* name, int ret, int expect)
{
    printf("  %-36s %s", name, (ret == expect) ? "ok" : "FAILED");
    if (ret != expect)
        printf(" (%d, expected %d)", ret, expect);
    printf("\r\n");
    return (ret == expect) ? 0 : -1;
}

static int csec_aes_init(Aes* aes, const byte* id, int devId)
{
    if (id != NULL)
        return wc_AesInit_Id(aes, (unsigned char*)id, 1, NULL, devId);
    return wc_AesInit(aes, NULL, devId);
}

static int csec_cmac_hw(const byte* id, const byte* in, word32 inSz,
    byte* mac)
{
    int ret;
    word32 macSz = WC_AES_BLOCK_SIZE;

    ret = wc_InitCmac_Id(&csec_cmac, NULL, 0, WC_CMAC_AES, NULL,
        (unsigned char*)id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesCmacGenerate_ex(&csec_cmac, mac, &macSz, in, inSz, NULL, 0,
            NULL, WOLFSSL_NXP_CSEC_DEVID);
    wc_CmacFree(&csec_cmac);
    return ret;
}

static int csec_kat(void)
{
    int fails = 0;
    int ret;
    int i;
    char name[40];
    byte mac[WC_AES_BLOCK_SIZE];
    word32 macSz = WC_AES_BLOCK_SIZE;

    printf("CSEc tests (KEY_1 AES, KEY_2 CMAC, plain keys in RAM_KEY)\r\n");

    ret = csec_aes_init(&csec_aes, csec_aes_id, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesEcbEncrypt(&csec_aes, csec_out, nist_pt, sizeof(nist_pt));
    if (ret == 0 && memcmp(csec_out, nist_ecb, sizeof(nist_ecb)) != 0)
        ret = -1;
    fails += csec_check("AES-128-ECB encrypt (SP 800-38A)", ret, 0);
    if (ret == 0)
        ret = wc_AesEcbDecrypt(&csec_aes, csec_out, nist_ecb, sizeof(nist_ecb));
    if (ret == 0 && memcmp(csec_out, nist_pt, sizeof(nist_pt)) != 0)
        ret = -1;
    fails += csec_check("AES-128-ECB decrypt (SP 800-38A)", ret, 0);

    /* Two calls check the IV chaining through aes->reg */
    ret = wc_AesSetIV(&csec_aes, nist_iv);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&csec_aes, csec_out, nist_pt, 16);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&csec_aes, csec_out + 16, nist_pt + 16, 48);
    if (ret == 0 && memcmp(csec_out, nist_cbc, sizeof(nist_cbc)) != 0)
        ret = -1;
    fails += csec_check("AES-128-CBC encrypt (SP 800-38A)", ret, 0);
    if (ret == 0)
        ret = wc_AesSetIV(&csec_aes, nist_iv);
    if (ret == 0) {
        memcpy(csec_out, nist_cbc, sizeof(nist_cbc));
        ret = wc_AesCbcDecrypt(&csec_aes, csec_out, csec_out, 48);
    }
    if (ret == 0)
        ret = wc_AesCbcDecrypt(&csec_aes, csec_out + 48, csec_out + 48, 16);
    if (ret == 0 && memcmp(csec_out, nist_pt, sizeof(nist_pt)) != 0)
        ret = -1;
    fails += csec_check("AES-128-CBC decrypt in place", ret, 0);

    /* 64 blocks take ten commands; compare with software */
    for (i = 0; i < CSEC_BUF_SZ; i++)
        csec_buf[i] = (byte)i;
    ret = wc_AesSetIV(&csec_aes, nist_iv);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&csec_aes, csec_out, csec_buf, CSEC_BUF_SZ);
    if (ret == 0)
        ret = csec_aes_init(&csec_sw, NULL, INVALID_DEVID);
    if (ret == 0)
        ret = wc_AesSetKey(&csec_sw, nist_key, sizeof(nist_key), nist_iv,
            AES_ENCRYPTION);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&csec_sw, csec_ref, csec_buf, CSEC_BUF_SZ);
    if (ret == 0 && memcmp(csec_out, csec_ref, CSEC_BUF_SZ) != 0)
        ret = -1;
    wc_AesFree(&csec_sw);
    fails += csec_check("AES-128-CBC 1 KB matches software", ret, 0);
    if (ret == 0)
        ret = wc_AesSetIV(&csec_aes, nist_iv);
    if (ret == 0)
        ret = wc_AesCbcDecrypt(&csec_aes, csec_out, csec_out, CSEC_BUF_SZ);
    if (ret == 0 && memcmp(csec_out, csec_buf, CSEC_BUF_SZ) != 0)
        ret = -1;
    fails += csec_check("AES-128-CBC 1 KB round trip", ret, 0);
    wc_AesFree(&csec_aes);

    for (i = 0; i < 4; i++) {
        ret = csec_cmac_hw(csec_mac_id, nist_pt, nist_cmac_len[i], mac);
        if (ret == 0 && memcmp(mac, nist_cmac[i], sizeof(mac)) != 0)
            ret = -1;
        snprintf(name, sizeof(name), "AES-CMAC %u bytes (SP 800-38B)",
            (unsigned int)nist_cmac_len[i]);
        /* CSEc cannot MAC an empty message */
        fails += csec_check(name, ret, (nist_cmac_len[i] == 0) ?
            BAD_LENGTH_E : 0);
    }
    ret = wc_InitCmac_Id(&csec_cmac, NULL, 0, WC_CMAC_AES, NULL,
        (unsigned char*)csec_mac_id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesCmacVerify_ex(&csec_cmac, nist_cmac[3], 16, nist_pt, 64,
            NULL, 0, NULL, WOLFSSL_NXP_CSEC_DEVID);
    wc_CmacFree(&csec_cmac);
    fails += csec_check("AES-CMAC verify", ret, 0);
    ret = wc_InitCmac_Id(&csec_cmac, NULL, 0, WC_CMAC_AES, NULL,
        (unsigned char*)csec_mac_id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesCmacVerify_ex(&csec_cmac, nist_cmac[2], 16, nist_pt, 64,
            NULL, 0, NULL, WOLFSSL_NXP_CSEC_DEVID);
    wc_CmacFree(&csec_cmac);
    fails += csec_check("AES-CMAC verify rejects a wrong MAC", ret,
        MAC_CMP_FAILED_E);

    /* A plain 128-bit key runs in RAM_KEY */
    ret = csec_aes_init(&csec_ram, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesSetKey(&csec_ram, nist_key, sizeof(nist_key), nist_iv,
            AES_ENCRYPTION);
    if (ret == 0)
        ret = wc_AesCbcEncrypt(&csec_ram, csec_out, nist_pt, sizeof(nist_pt));
    if (ret == 0 && memcmp(csec_out, nist_cbc, sizeof(nist_cbc)) != 0)
        ret = -1;
    wc_AesFree(&csec_ram);
    fails += csec_check("AES-128-CBC plain key (RAM_KEY)", ret, 0);
    ret = wc_AesCmacGenerate_ex(&csec_cmac, mac, &macSz, nist_pt, 40,
        nist_key, sizeof(nist_key), NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0 && memcmp(mac, nist_cmac[2], sizeof(mac)) != 0)
        ret = -1;
    fails += csec_check("AES-CMAC plain key (RAM_KEY)", ret, 0);
    /* Slot keys still work after RAM_KEY was loaded */
    ret = csec_cmac_hw(csec_mac_id, nist_pt, 64, mac);
    if (ret == 0 && memcmp(mac, nist_cmac[3], sizeof(mac)) != 0)
        ret = -1;
    fails += csec_check("AES-CMAC slot key after RAM_KEY use", ret, 0);

    /* KEY_USAGE: a slot does either encryption or MAC */
    ret = csec_cmac_hw(csec_aes_id, nist_pt, 16, mac);
    fails += csec_check("CMAC with the AES key is refused", ret,
        BAD_FUNC_ARG);
    ret = csec_aes_init(&csec_aes, csec_mac_id, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesEcbEncrypt(&csec_aes, csec_out, nist_pt, 16);
    wc_AesFree(&csec_aes);
    fails += csec_check("ECB with the CMAC key is refused", ret,
        BAD_FUNC_ARG);
    ret = csec_aes_init(&csec_aes, csec_empty_id, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesEcbEncrypt(&csec_aes, csec_out, nist_pt, 16);
    wc_AesFree(&csec_aes);
    fails += csec_check("Empty slot KEY_4 reports MISSING_KEY", ret,
        MISSING_KEY);

    return fails;
}

#define CSEC_SW   0   /* software, no device */
#define CSEC_SLOT 1   /* CSEc with a key in a slot */
#define CSEC_RAM  2   /* CSEc with a plain key loaded into RAM_KEY */

/* Runs CBC encrypt or CMAC for about 500 ms and prints the rate */
static int csec_time(int mac, word32 sz, int mode)
{
    static const char* modeName[3] = { "SW  ", "slot", "RAM " };
    uint32_t start;
    uint32_t elapsed;
    uint32_t count = 0;
    uint32_t kibps;
    int ret = 0;
    word32 macSz;

    start = jiffies;
    do {
        if (mac) {
            macSz = WC_AES_BLOCK_SIZE;
            if (mode == CSEC_SLOT) {
                /* The Cmac stays set up from cmd_csec, as the slot holds
                 * the key */
                ret = wc_AesCmacGenerate_ex(&csec_cmac, csec_out, &macSz,
                    csec_buf, sz, NULL, 0, NULL, WOLFSSL_NXP_CSEC_DEVID);
            }
            else {
                ret = wc_AesCmacGenerate_ex(&csec_cmac, csec_out, &macSz,
                    csec_buf, sz, nist_key, sizeof(nist_key), NULL,
                    (mode == CSEC_RAM) ? WOLFSSL_NXP_CSEC_DEVID :
                    INVALID_DEVID);
            }
        }
        else {
            ret = wc_AesCbcEncrypt((mode == CSEC_SLOT) ? &csec_aes :
                ((mode == CSEC_RAM) ? &csec_ram : &csec_sw), csec_out,
                csec_buf, sz);
        }
        count++;
        elapsed = jiffies - start;
    } while (ret == 0 && elapsed < 500);

    if (ret != 0) {
        printf("  %-8s %s %4u B  FAILED %d\r\n", mac ? "CMAC" : "CBC-enc",
            modeName[mode], (unsigned int)sz, ret);
        return ret;
    }
    kibps = (uint32_t)(((uint64_t)count * sz * 1000U) / (elapsed * 1024U));
    printf("  %-8s %s %4u B  %6u KiB/s  %6u us/op\r\n",
        mac ? "CMAC" : "CBC-enc", modeName[mode], (unsigned int)sz,
        (unsigned int)kibps, (unsigned int)((elapsed * 1000U) / count));
    return 0;
}

static int cmd_csec(const char *args)
{
    static const word32 sizes[3] = { 16, 64, 1024 };
    int fails;
    int i;
    int ret;

    (void)args;
    if (wolfcrypt_check_ready() != 0)
        return -1;
    fails = csec_kat();
    printf("CSEc tests: %s (%d failed)\r\n",
        (fails == 0) ? "passed" : "FAILED", -fails);
    if (fails != 0)
        return -1;

    printf("AES-128-CBC: CSEc slot key, CSEc plain key in RAM_KEY, "
        "software\r\n");
    ret = csec_aes_init(&csec_aes, csec_aes_id, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesSetIV(&csec_aes, nist_iv);
    if (ret == 0)
        ret = csec_aes_init(&csec_ram, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_AesSetKey(&csec_ram, nist_key, sizeof(nist_key), nist_iv,
            AES_ENCRYPTION);
    if (ret == 0)
        ret = csec_aes_init(&csec_sw, NULL, INVALID_DEVID);
    if (ret == 0)
        ret = wc_AesSetKey(&csec_sw, nist_key, sizeof(nist_key), nist_iv,
            AES_ENCRYPTION);
    for (i = 0; ret == 0 && i < 3; i++) {
        ret = csec_time(0, sizes[i], CSEC_SLOT);
        if (ret == 0)
            ret = csec_time(0, sizes[i], CSEC_RAM);
        if (ret == 0)
            ret = csec_time(0, sizes[i], CSEC_SW);
    }
    printf("AES-CMAC: slot key (Cmac set up once), one-shot with a plain "
        "key on CSEc and in software\r\n");
    for (i = 0; ret == 0 && i < 3; i++) {
        ret = wc_InitCmac_Id(&csec_cmac, NULL, 0, WC_CMAC_AES, NULL,
            (unsigned char*)csec_mac_id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
        if (ret == 0)
            ret = csec_time(1, sizes[i], CSEC_SLOT);
        wc_CmacFree(&csec_cmac);
        if (ret == 0)
            ret = csec_time(1, sizes[i], CSEC_RAM);
        if (ret == 0)
            ret = csec_time(1, sizes[i], CSEC_SW);
    }
    if (ret != 0)
        printf("CSEc timing: FAILED (%d)\r\n", ret);
    wc_AesFree(&csec_aes);
    wc_AesFree(&csec_ram);
    wc_AesFree(&csec_sw);
    return ret;
}
#ifdef WOLFSSL_SHE
/* KEY_3 holds key c = 10 11 .. 1b | c (32-bit big endian) with SHE counter
 * c, so each run finds the current key and updates it to c + 1. */
#define SHE_KEY3_MAX_COUNTER 4096
static const byte csec_key3_id[1] = { WC_CSEC_KEY_N(3) };
static const byte csec_ram_id[1] = { WC_CSEC_KEY_RAM };
static wc_SHE csec_she_ctx;

static void she_key3(word32 c, byte* key)
{
    int i;

    for (i = 0; i < 12; i++)
        key[i] = (byte)(0x10 + i);
    key[12] = (byte)(c >> 24);
    key[13] = (byte)(c >> 16);
    key[14] = (byte)(c >> 8);
    key[15] = (byte)c;
}

/* One ECB block with a plain key in software, or with a CSEc slot */
static int she_ecb(const byte* key, const byte* id, const byte* in, byte* out)
{
    int ret;

    if (id != NULL) {
        ret = csec_aes_init(&csec_aes, id, WOLFSSL_NXP_CSEC_DEVID);
        if (ret == 0)
            ret = wc_AesEcbEncrypt(&csec_aes, out, in, WC_AES_BLOCK_SIZE);
        wc_AesFree(&csec_aes);
    }
    else {
        ret = csec_aes_init(&csec_sw, NULL, INVALID_DEVID);
        if (ret == 0)
            ret = wc_AesSetKey(&csec_sw, key, WC_AES_BLOCK_SIZE, NULL,
                AES_ENCRYPTION);
        if (ret == 0)
            ret = wc_AesEcbEncrypt(&csec_sw, out, in, WC_AES_BLOCK_SIZE);
        wc_AesFree(&csec_sw);
    }
    return ret;
}

static void she_print_hex(const char* name, const byte* buf, word32 sz)
{
    word32 i;

    printf("  %-6s", name);
    for (i = 0; i < sz; i++)
        printf("%02x", buf[i]);
    printf("\r\n");
}

static int cmd_she(const char *args)
{
    int fails = 0;
    int ret;
    word32 c;
    byte sreg = 0;
    byte uid[WC_SHE_UID_SZ];
    byte uid2[WC_SHE_UID_SZ];
    byte zeroUid[WC_SHE_UID_SZ];
    byte mac[WC_AES_BLOCK_SIZE];
    byte m1[WC_SHE_M1_SZ];
    byte m2[WC_SHE_M2_SZ];
    byte m3[WC_SHE_M3_SZ];
    byte m4[WC_SHE_M4_SZ];
    byte m5[WC_SHE_M5_SZ];
    byte e4[WC_SHE_M4_SZ];
    byte e5[WC_SHE_M5_SZ];
    byte authKey[WC_AES_BLOCK_SIZE];
    byte newKey[WC_AES_BLOCK_SIZE];
    byte probe[WC_AES_BLOCK_SIZE];
    byte ref[WC_AES_BLOCK_SIZE];

    (void)args;
    if (wolfcrypt_check_ready() != 0)
        return -1;
    printf("CSEc SHE key management tests\r\n");

    /* UID through CMD_GET_ID and through wc_SHE_GetUID */
    ret = wc_Csec_GetId(NULL, uid, sizeof(uid), &sreg, mac);
    if (ret == 0) {
        she_print_hex("UID", uid, sizeof(uid));
        printf("  SREG  0x%02x\r\n", (unsigned int)sreg);
        she_print_hex("MAC", mac, sizeof(mac));
    }
    fails += csec_check("GET_ID", ret, 0);
    if (ret != 0) {
        /* M4 and M5 need the UID: do not spend a KEY_3 counter */
        printf("CSEc SHE tests: FAILED (no UID)\r\n");
        return -1;
    }
    ret = wc_SHE_Init(&csec_she_ctx, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_SHE_GetUID(&csec_she_ctx, uid2, sizeof(uid2), NULL);
    wc_SHE_Free(&csec_she_ctx);
    if (ret == 0 && memcmp(uid, uid2, sizeof(uid)) != 0)
        ret = -1;
    fails += csec_check("wc_SHE_GetUID matches GET_ID", ret, 0);

    /* RAM_KEY: load plain, export M1 to M5, load them back protected */
    ret = wc_Csec_LoadPlainKey(nist_key, sizeof(nist_key));
    if (ret == 0)
        ret = wc_SHE_Init(&csec_she_ctx, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_SHE_ExportKey(&csec_she_ctx, m1, sizeof(m1), m2, sizeof(m2),
            m3, sizeof(m3), m4, sizeof(m4), m5, sizeof(m5), NULL);
    wc_SHE_Free(&csec_she_ctx);
    /* M1 = UID | ID RAM_KEY | ID SECRET_KEY */
    if (ret == 0 && (memcmp(m1, uid, sizeof(uid)) != 0 ||
        m1[WC_SHE_M1_KID_OFFSET] != 0xF0))
        ret = -1;
    fails += csec_check("wc_SHE_ExportKey RAM_KEY", ret, 0);
    if (ret == 0)
        ret = wc_SHE_LoadKey_Verify(NULL, WOLFSSL_NXP_CSEC_DEVID,
            m1, sizeof(m1), m2, sizeof(m2), m3, sizeof(m3),
            e4, sizeof(e4), e5, sizeof(e5), m4, sizeof(m4), m5, sizeof(m5));
    fails += csec_check("wc_SHE_LoadKey_Verify RAM_KEY", ret, 0);
    if (ret == 0)
        ret = she_ecb(NULL, csec_ram_id, nist_pt, probe);
    if (ret == 0 && memcmp(probe, nist_ecb, sizeof(probe)) != 0)
        ret = -1;
    fails += csec_check("RAM_KEY by ID after the load", ret, 0);
    ret = wc_SHE_Init(&csec_she_ctx, NULL, WOLFSSL_NXP_CSEC_DEVID);
    if (ret == 0)
        ret = wc_SHE_ExportKey(&csec_she_ctx, m1, sizeof(m1), NULL, 0, NULL,
            0, NULL, 0, NULL, 0, NULL);
    wc_SHE_Free(&csec_she_ctx);
    fails += csec_check("Protected RAM_KEY cannot be exported",
        (ret != 0) ? 0 : -1, 0);

    /* KEY_3: find its counter, then update it to the next key */
    ret = she_ecb(NULL, csec_key3_id, nist_pt, probe);
    c = 0;
    if (ret == MISSING_KEY) {
        printf("  KEY_3 is empty: first load, blank value authorizes\r\n");
        memset(authKey, 0xFF, sizeof(authKey));
        ret = 0;
    }
    else if (ret == 0) {
        for (c = 1; c <= SHE_KEY3_MAX_COUNTER; c++) {
            she_key3(c, authKey);
            ret = she_ecb(authKey, NULL, nist_pt, ref);
            if (ret != 0 || memcmp(probe, ref, sizeof(ref)) == 0)
                break;
        }
        if (ret == 0 && c > SHE_KEY3_MAX_COUNTER) {
            printf("  KEY_3 holds an unknown key: update skipped\r\n");
            ret = -1;
        }
        else if (ret == 0 && c == SHE_KEY3_MAX_COUNTER) {
            /* A higher counter would be past the search above */
            printf("  KEY_3 is at the last counter %u: update skipped\r\n",
                (unsigned int)c);
            ret = -1;
        }
        else if (ret == 0) {
            printf("  KEY_3 holds counter %u\r\n", (unsigned int)c);
        }
    }
    fails += csec_check("Find the KEY_3 counter", ret, 0);
    if (ret == 0) {
        she_key3(c + 1, newKey);
        memset(zeroUid, 0, sizeof(zeroUid));
        /* Software makes M1 to M3 (UID 0: KEY_3 is not wildcard protected)
         * and the M4 and M5 the part should return for its own UID */
        ret = wc_SHE_Init(&csec_she_ctx, NULL, INVALID_DEVID);
        if (ret == 0)
            ret = wc_SHE_GenerateM1M2M3(&csec_she_ctx, zeroUid,
                sizeof(zeroUid), csec_key3_id[0], authKey, sizeof(authKey),
                csec_key3_id[0], newKey, sizeof(newKey), c + 1, 0,
                m1, sizeof(m1), m2, sizeof(m2), m3, sizeof(m3));
        if (ret == 0)
            ret = wc_SHE_GenerateM4M5(&csec_she_ctx, uid, sizeof(uid),
                csec_key3_id[0], csec_key3_id[0], newKey, sizeof(newKey),
                c + 1, e4, sizeof(e4), e5, sizeof(e5));
        wc_SHE_Free(&csec_she_ctx);
        if (ret == 0)
            ret = wc_SHE_LoadKey_Verify(NULL, WOLFSSL_NXP_CSEC_DEVID,
                m1, sizeof(m1), m2, sizeof(m2), m3, sizeof(m3),
                m4, sizeof(m4), m5, sizeof(m5), e4, sizeof(e4), e5,
                sizeof(e5));
        printf("  KEY_3 update to counter %u\r\n", (unsigned int)(c + 1));
        fails += csec_check("wc_SHE_LoadKey_Verify KEY_3 (M4/M5)", ret, 0);
    }
    if (ret == 0) {
        ret = she_ecb(NULL, csec_key3_id, nist_pt, probe);
        if (ret == 0)
            ret = she_ecb(newKey, NULL, nist_pt, ref);
        if (ret == 0 && memcmp(probe, ref, sizeof(ref)) != 0)
            ret = -1;
        fails += csec_check("KEY_3 encrypts with the new key", ret, 0);
    }
    if (ret == 0) {
        /* The replay is authorized by the old value KEY_3 no longer holds */
        ret = wc_SHE_LoadKey(NULL, WOLFSSL_NXP_CSEC_DEVID, m1, sizeof(m1),
            m2, sizeof(m2), m3, sizeof(m3), m4, sizeof(m4), m5, sizeof(m5));
        fails += csec_check("Replayed KEY_3 update is refused", ret,
            WC_HW_E);
        /* Authorized by the current value, but the counter does not
         * increase: only the counter can refuse it. It rewrites the same
         * key and counter, so KEY_3 is unchanged even if it were taken. */
        ret = wc_SHE_Init(&csec_she_ctx, NULL, INVALID_DEVID);
        if (ret == 0)
            ret = wc_SHE_GenerateM1M2M3(&csec_she_ctx, zeroUid,
                sizeof(zeroUid), csec_key3_id[0], newKey, sizeof(newKey),
                csec_key3_id[0], newKey, sizeof(newKey), c + 1, 0,
                m1, sizeof(m1), m2, sizeof(m2), m3, sizeof(m3));
        wc_SHE_Free(&csec_she_ctx);
        if (ret == 0)
            ret = wc_SHE_LoadKey(NULL, WOLFSSL_NXP_CSEC_DEVID, m1,
                sizeof(m1), m2, sizeof(m2), m3, sizeof(m3), m4, sizeof(m4),
                m5, sizeof(m5));
        fails += csec_check("Same KEY_3 counter is refused",
            ret, WC_HW_E);
    }

    printf("CSEc SHE tests: %s (%d failed)\r\n",
        (fails == 0) ? "passed" : "FAILED", -fails);
    return (fails == 0) ? 0 : -1;
}
#endif /* WOLFSSL_SHE */

/* Program flash read partition 1, beyond this app on parts with 1 MB or
 * more; mostly erased */
#define FLASH_P1_ADDR   0x80000U
#define FLASH_P1_SZ     0x80000U
/* The app itself, in partition 0 with the code */
#define FLASH_P0_ADDR   (WOLFBOOT_PARTITION_BOOT_ADDRESS + IMAGE_HEADER_SIZE)

/* Program flash size from SIM_SDID (SUBSERIES 4: S32K14x, MCXE24x), or 0 */
static word32 pflash_size(void)
{
    uint32_t sdid = *(volatile uint32_t*)WOLFSSL_NXP_CSEC_SIM_SDID;

    if (((sdid >> 24) & 0xFU) != 4U)
        return 0;
    switch ((sdid >> 20) & 0xFU) {
        case 2:
        case 3:
            return 0x40000U;    /* S32K142, S32K142W */
        case 4:
        case 5:
            return 0x80000U;    /* S32K144, S32K144W, MCXE245 */
        case 6:
            return 0x100000U;   /* S32K146, MCXE246 */
        case 8:
            return 0x180000U;   /* S32K148, MCXE247 */
        default:
            return 0;
    }
}

/* SysTick misses ticks while the port masks interrupts, so time with the
 * DWT cycle counter */
#define DEMCR       (*(volatile uint32_t*)0xE000EDFCU)
#define DWT_CTRL    (*(volatile uint32_t*)0xE0001000U)
#define DWT_CYCCNT  (*(volatile uint32_t*)0xE0001004U)

static void cycles_start(void)
{
    DEMCR |= (1U << 24);    /* TRCENA */
    DWT_CYCCNT = 0;
    DWT_CTRL |= 1U;         /* CYCCNTENA */
}

/* Software CMAC with the KEY_2 value of flash as the engine reads it: each
 * 32-bit word most significant byte first */
static int flash_mac_sw(word32 addr, word32 sz, byte* mac)
{
    static byte buf[256];
    const byte* f = (const byte*)(uintptr_t)addr;
    word32 macSz = WC_AES_BLOCK_SIZE;
    word32 off;
    word32 n;
    word32 j;
    int ret;

    ret = wc_InitCmac(&csec_sw_cmac, nist_key, sizeof(nist_key), WC_CMAC_AES,
        NULL);
    for (off = 0; ret == 0 && off < sz; off += n) {
        n = (sz - off < sizeof(buf)) ? sz - off : sizeof(buf);
        for (j = 0; j < n; j++)
            buf[j] = f[off + (j & ~3U) + 3U - (j & 3U)];
        ret = wc_CmacUpdate(&csec_sw_cmac, buf, n);
    }
    if (ret == 0)
        ret = wc_CmacFinal(&csec_sw_cmac, mac, &macSz);
    else
        (void)wc_CmacFree(&csec_sw_cmac);
    return ret;
}

/* CSEc pointer-method CMAC with KEY_2 against software over flash */
static int flash_mac_check(const char* name, word32 addr, word32 sz,
    word32 macSz)
{
    int ret;
    byte mac[WC_AES_BLOCK_SIZE];
    byte ref[WC_AES_BLOCK_SIZE];

    ret = flash_mac_sw(addr, sz, ref);
    if (ret == 0)
        ret = wc_Csec_CmacFlash(csec_mac_id[0], addr, sz, mac, macSz);
    if (ret == 0 && memcmp(mac, ref, macSz) != 0)
        ret = -1;
    return csec_check(name, ret, 0);
}

#define FLASH_MAC_PTR   0   /* CSEc reads flash itself (pointer method) */
#define FLASH_MAC_COPY  1   /* CSEc with the data copied through CSE_PRAM */
#define FLASH_MAC_SW    2   /* software CMAC */
#define FLASH_SHA256    3   /* software SHA-256, what images use today */

/* Bounds the timing loop if the cycle counter does not run */
#define FLASH_MAC_MAX_COUNT 100000U

/* Runs one way of authenticating sz bytes of flash at addr for about
 * 500 ms */
static int flash_mac_time(word32 addr, word32 sz, int mode)
{
    static const char* modeName[4] = {
        "CMAC CSEc pointer", "CMAC CSEc copy", "CMAC software",
        "SHA-256 software"
    };
    const byte* in = (const byte*)(uintptr_t)addr;
    uint64_t cycles = 0;
    uint64_t us;
    uint32_t start;
    uint32_t count = 0;
    uint32_t kibps;
    int ret = 0;
    word32 macSz;
    byte mac[WC_SHA256_DIGEST_SIZE];

    do {
        start = DWT_CYCCNT;
        macSz = WC_AES_BLOCK_SIZE;
        if (mode == FLASH_MAC_PTR) {
            ret = wc_Csec_CmacFlash(csec_mac_id[0], addr, sz, mac,
                WC_AES_BLOCK_SIZE);
        }
        else if (mode == FLASH_MAC_COPY) {
            /* The Cmac stays set up with KEY_2 from cmd_csecflash */
            ret = wc_AesCmacGenerate_ex(&csec_cmac, mac, &macSz, in, sz,
                NULL, 0, NULL, WOLFSSL_NXP_CSEC_DEVID);
        }
        else if (mode == FLASH_MAC_SW) {
            ret = wc_AesCmacGenerate_ex(&csec_sw_cmac, mac, &macSz, in, sz,
                nist_key, sizeof(nist_key), NULL, INVALID_DEVID);
        }
        else {
            ret = wc_Sha256Hash(in, sz, mac);
        }
        cycles += (uint32_t)(DWT_CYCCNT - start);
        count++;
    } while (ret == 0 && cycles < (uint64_t)run_clock_hz / 2U &&
             count < FLASH_MAC_MAX_COUNT);

    if (ret != 0) {
        printf("  %-18s %6u B  FAILED %d\r\n", modeName[mode],
            (unsigned int)sz, ret);
        return ret;
    }
    if (cycles == 0) {
        printf("  %-18s %6u B  FAILED: cycle counter not running\r\n",
            modeName[mode], (unsigned int)sz);
        return -1;
    }
    us = (cycles * 1000000U) / run_clock_hz;
    if (us == 0)
        us = 1;
    kibps = (uint32_t)(((uint64_t)count * sz * 1000000U) / (us * 1024U));
    printf("  %-18s %6u B  %6u KiB/s  %7u us/op\r\n", modeName[mode],
        (unsigned int)sz, (unsigned int)kibps, (unsigned int)(us / count));
    return 0;
}

static int cmd_csecflash(const char *args)
{
    word32 sizes[3] = { 1024, 0x10000, 0 };
    word32 pflash;
    word32 base;
    int fails = 0;
    int ret;
    int i;
    int m;
    byte mac[WC_AES_BLOCK_SIZE];

    (void)args;
    if (wolfcrypt_check_ready() != 0)
        return -1;
    pflash = pflash_size();
    if (pflash == 0) {
        printf("Unknown part (SIM_SDID), no program flash size\r\n");
        return -1;
    }
    printf("CSEc CMAC over program flash (pointer method, KEY_2), %u KB\r\n",
        (unsigned int)(pflash / 1024U));
    fails += flash_mac_check("64 KB of this app, partition 0", FLASH_P0_ADDR,
        0x10000, sizeof(mac));
    fails += flash_mac_check("48 bytes of this app, 8-byte MAC",
        FLASH_P0_ADDR, 48, 8);
    fails += flash_mac_check("Last 16 bytes of program flash", pflash - 16U,
        16, sizeof(mac));
    if (pflash > FLASH_P1_ADDR) {
        fails += flash_mac_check("All 512 KB of partition 1", FLASH_P1_ADDR,
            FLASH_P1_SZ, sizeof(mac));
        ret = wc_Csec_CmacFlash(csec_mac_id[0], FLASH_P1_ADDR - 16, 32, mac,
            sizeof(mac));
        fails += csec_check("Range across partitions is refused", ret,
            BAD_FUNC_ARG);
    }
    ret = wc_Csec_CmacFlash(csec_mac_id[0], pflash, 16, mac, sizeof(mac));
    fails += csec_check("Range past program flash is refused", ret,
        BAD_FUNC_ARG);
    ret = wc_Csec_CmacFlash(csec_mac_id[0], FLASH_P0_ADDR, 18, mac,
        sizeof(mac));
    fails += csec_check("Size not whole words is refused", ret, BAD_FUNC_ARG);
    ret = wc_Csec_CmacFlash(csec_mac_id[0], FLASH_P0_ADDR + 8, 16, mac,
        sizeof(mac));
    fails += csec_check("Unaligned start is refused", ret, BAD_FUNC_ARG);
    ret = wc_Csec_CmacFlash(csec_aes_id[0], FLASH_P0_ADDR, 16, mac,
        sizeof(mac));
    fails += csec_check("The AES key (KEY_1) is refused", ret,
        BAD_FUNC_ARG);
    ret = wc_Csec_CmacFlash(csec_empty_id[0], FLASH_P0_ADDR, 16, mac,
        sizeof(mac));
    fails += csec_check("Empty slot KEY_4 reports MISSING_KEY", ret,
        MISSING_KEY);
    printf("CSEc flash MAC tests: %s (%d failed)\r\n",
        (fails == 0) ? "passed" : "FAILED", -fails);
    if (fails != 0)
        return -1;

    /* The upper half of flash, or partition 1 on parts with 1 MB or more:
     * one read partition at a nonzero address */
    base = (pflash / 2U < FLASH_P1_ADDR) ? pflash / 2U : FLASH_P1_ADDR;
    sizes[2] = base;
    printf("Authenticating program flash at 0x%x\r\n", (unsigned int)base);
    cycles_start();
    ret = wc_InitCmac_Id(&csec_cmac, NULL, 0, WC_CMAC_AES, NULL,
        (unsigned char*)csec_mac_id, 1, NULL, WOLFSSL_NXP_CSEC_DEVID);
    for (i = 0; ret == 0 && i < 3; i++) {
        for (m = FLASH_MAC_PTR; ret == 0 && m <= FLASH_SHA256; m++)
            ret = flash_mac_time(base, sizes[i], m);
    }
    if (ret != 0)
        printf("CSEc flash timing: FAILED (%d)\r\n", ret);
    wc_CmacFree(&csec_cmac);
    return ret;
}
#endif /* WOLFSSL_NXP_CSEC_HAVE_AES && WOLFSSL_NXP_CSEC_HAVE_CMAC */

static int parse_command(const char* cmd)
{
    int i;
    for (i = 0; commands[i].name != NULL; i++) {
        if (strcmp(cmd, commands[i].name) == 0) {
            return commands[i].fn(NULL);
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
