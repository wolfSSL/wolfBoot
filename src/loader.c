/* loader.c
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
/**
 * @file loader.c
 *
 * @brief Loader implementation for wolfBoot.
 *
 * This file contains the implementation of the loader for wolfBoot. It includes
 * functions to initialize the hardware, probe SPI flash,
 * initialize UART (if applicable), initialize TPM2 (if applicable), and
 * start the wolfBoot process.
 */

#include "loader.h"
#ifdef WOLFBOOT_FSP_NVS_TPM
#include "x86/fsp_nvs.h"
#endif
#include "image.h"
#include "hal.h"
#include "hooks.h"
#include "spi_flash.h"
#ifdef UART_FLASH
#include "uart_flash.h"
#endif
#include "wolfboot/wolfboot.h"

#ifdef WOLFBOOT_TPM
#include "tpm.h"
#endif

#ifdef RAM_CODE
/**
 * @brief Start address of the text section in RAM code.
 */
extern unsigned int _start_text;
/**
 * @brief wolfBoot version number (used in RAM code).
 */
static volatile const uint32_t __attribute__((used)) WOLFBOOT_VERSION_SECTION wolfboot_version = WOLFBOOT_VERSION;
/**
 * @brief RAM Interrupt Vector table.
 */
extern void (** const IV_RAM)(void);
#endif

#ifdef HAVE_FIPS
#include "printf.h"
#include <wolfssl/wolfcrypt/fips_test.h>
/* fipsEntry() - the FIPS power-on self-test entry, a plain function (not an
 * .init_array constructor) under NO_ATTRIBUTE_CONSTRUCTOR that wolfBoot calls at
 * boot - is declared by fips_test.h; no local extern needed.
 * wolfBoot_fipsCb is the in-core integrity / CAST callback. On a hash mismatch
 * (IN_CORE_FIPS_E) the module reports the runtime hash here; copy it into
 * verifyCore[] in wolfcrypt/src/fips_test.c and rebuild (see docs/FIPS.md). */
static void wolfBoot_fipsCb(int ok, int err, const char* hash)
{
    wolfBoot_printf("FIPS callback: ok=%d err=%d\n", ok, err);
    wolfBoot_printf("hash = %s\n", hash != NULL ? hash : "(null)");
}
#endif

#ifdef TARGET_sim
/**
 * @brief Command line arguments for the test-app in sim mode.
 */
extern char **main_argv;
/**
 * @brief Number of command line arguments for the test-app in sim mode.
 */
extern int main_argc;

/**
 * @brief Main function in sim platform.
 *
 * This function is the entry point for the simulator platform. It forwards the
 * command line arguments to the test-app for testing purposes.
 *
 * @param argc Number of command line arguments.
 * @param argv Array of command line arguments.
 * @return The return code of the test-app.
 */
int main(int argc, char *argv[])
#elif defined(WOLFBOOT_LOADER_MAIN)
/**
 * @brief Main function for the wolfBoot loader.
 *
 * This function is the entry point for the wolfBoot loader. It initializes
 * the hardware, probes SPI flash, initializes UART (if applicable), initializes
 * TPM2 (if applicable), and starts the wolfBoot process.
 *
 * @return The return code of the wolfBoot process (should not return).
 */
int loader_main(void)
#else
int main(void)
#endif
{
#ifdef HAVE_FIPS
    int fips_status;
#endif

#ifdef TARGET_sim
    /* to forward arguments to the test-app for testing. See
     * test-app/app_sim.c */
    main_argv = argv;
    main_argc = argc;
#endif

#ifdef WOLFBOOT_HOOK_LOADER_PREINIT
    wolfBoot_hook_preinit();
#endif
    hal_init();
#ifdef HAVE_FIPS
    /* Run the FIPS power-on self-test (in-core integrity + CASTs) and refuse
     * to boot unless the module is operational. See docs/FIPS.md. The seal
     * callback is the only channel for the runtime in-core hash, so a failed
     * registration is worth flagging. */
    if (wolfCrypt_SetCb_fips(wolfBoot_fipsCb) != 0) {
        wolfBoot_printf("FIPS: failed to register self-test callback\n");
    }
    fipsEntry();
    fips_status = wolfCrypt_GetStatus_fips();
    if (fips_status != 0) {
        wolfBoot_printf("FIPS 140-3 module NOT operational (status=%d); halting\n",
            fips_status);
        /* On self-test failure this returns the runtime in-core hash to seal
         * into verifyCore[] in fips_test.c. */
        wolfBoot_printf("FIPS in-core hash = %s\n", wolfCrypt_GetCoreHash_fips());
        wolfBoot_panic();
    }
    wolfBoot_printf("FIPS 140-3 module operational\n");
#endif
#ifdef TEST_FLASH
    hal_flash_test();
#endif
#ifdef WOLFBOOT_ENABLE_WOLFHSM_CLIENT
    if (0 != hal_hsm_init_connect()) {
        wolfBoot_panic();
    }
#elif defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)
    if (0 != hal_hsm_server_init()) {
        wolfBoot_panic();
    }
#endif
    spi_flash_probe();
#ifdef UART_FLASH
    uart_init(UART_FLASH_BITRATE, 8, 'N', 1);
    uart_send_current_version();
#endif
#if defined(WOLFBOOT_TPM) && !defined(WOLFBOOT_TZ_FWTPM)
    if (wolfBoot_tpm2_init() != 0) {
        wolfBoot_panic();
    }
#endif
#ifdef WOLFBOOT_FSP_NVS_TPM
    fsp_nvs_tpm_sync();
#endif
#ifdef WOLFCRYPT_SECURE_MODE
    wcs_Init();
#endif
#ifdef WOLFBOOT_HOOK_LOADER_POSTINIT
    wolfBoot_hook_postinit();
#endif
#ifdef WOLFBOOT_HOOK_PBIT
    wolfBoot_run_pbit_hook();
#endif
    wolfBoot_start();


    /* wolfBoot_start should never return. */
    wolfBoot_panic();

    return 0;
}
