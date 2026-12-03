/* hal.h
 *
 * The HAL API definitions.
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

#ifndef H_HAL_
#define H_HAL_

#ifdef __cplusplus
extern "C" {
#endif

#include "target.h"
#include <stddef.h>
#include <stdint.h>

/* Architecture specific calls */
#if defined(MMU) || defined(WOLFBOOT_FDT)
extern void do_boot(const uint32_t *app_offset, const uint32_t* dts_offset);
/* Weak copy hook for FIT subimages (kernel/dtb): default memcpy; boards where
 * CPU writes to the load address don't land override it with a DMA copy.
 * Returns 0 on success or a negative value if the copy failed, so callers can
 * fail closed instead of running on stale data. */
extern int wolfBoot_fit_memcpy(void *dst, const void *src, uint32_t len);
extern int wolfBoot_fit_check_dest(void *dst, uint32_t len);
extern uintptr_t wolfBoot_fit_dest_limit(const void *load);
#else
extern void do_boot(const uint32_t *app_offset);
#endif
#ifdef WOLFBOOT_BOOT_REMOTE_CORE
/* Starts the verified image on another core; does not return */
void hal_boot_remote_core(const uint32_t *app_offset);
#endif
extern void arch_reboot(void);

/* Simulator-only calls */
#ifdef TARGET_sim
void hal_set_internal_flash_file(const char* file);
void hal_set_external_flash_file(const char* file);
void hal_deinit();
#endif

#if !defined(ARCH_64BIT) && \
    (defined(ARCH_x86_64) || defined(ARCH_AARCH64) || defined(ARCH_SIM))
    #define ARCH_64BIT
#endif

void hal_init(void);

#ifdef WOLFBOOT_PARTITION_FILENAME
/* Repoint the filesystem HAL's backing store at runtime, so one binary can
 * address several boot slots in turn. Implemented by hal/filesystem.c. */
void hal_filesystem_set_target(const char *path);
#endif

/* Timer functions (platform-specific, used for benchmarking) */
#if defined(WOLFBOOT_UPDATE_DISK) || defined(BOOT_BENCHMARK) || \
    defined(WOLFCRYPT_TEST) || defined(WOLFCRYPT_BENCHMARK)
uint64_t hal_get_timer_us(void);
#endif

/* Boot benchmarking macros
 * Usage: Declare BENCHMARK_DECLARE() at function scope,
 *        then use BENCHMARK_START() and BENCHMARK_END(msg) to measure time.
 */
#ifdef BOOT_BENCHMARK
    #define BENCHMARK_DECLARE() uint64_t _boot_bench_start
    #define BENCHMARK_START() (_boot_bench_start = hal_get_timer_us())
    /* wolfBoot_printf compiles to nothing on a build without printf, which
     * leaves _elapsed_ms unreferenced; keep it used so the macro is valid
     * there too. */
    #define BENCHMARK_END(msg) do { \
        uint64_t _elapsed_ms = (hal_get_timer_us() - _boot_bench_start) / 1000; \
        wolfBoot_printf(msg " (%lu ms)\r\n", (unsigned long)_elapsed_ms); \
        (void)_elapsed_ms; \
    } while(0)
#else
    #define BENCHMARK_DECLARE() do {} while(0)
    #define BENCHMARK_START() do {} while(0)
    #define BENCHMARK_END(msg) wolfBoot_printf(msg "\r\n")
#endif

#ifdef ARCH_64BIT
    typedef uintptr_t haladdr_t; /* 64-bit platforms */
    int hal_flash_write(uintptr_t address, const uint8_t *data, int len);
    int hal_flash_erase(uintptr_t address, int len);
#else
    typedef uint32_t haladdr_t; /* original 32-bit */
    int hal_flash_write(uint32_t address, const uint8_t *data, int len);
    int hal_flash_erase(uint32_t address, int len);
#endif
void hal_flash_unlock(void);
void hal_flash_lock(void);
/*
 * Drop any CPU-side cache of flash contents.
 *
 * On parts where flash reads are cached (e.g. the STM32 ICACHE), the CPU can
 * still see pre-erase bytes after hal_flash_write()/hal_flash_erase() have
 * completed. Any code that writes flash and then reads it back through the
 * memory map must call this in between.
 *
 * src/libwolfboot.c provides a weak no-op, so targets without such a cache
 * need not implement it; a HAL that has one overrides it and must also call
 * it from its own hal_flash_lock(), which is where every write/erase batch
 * ends.
 */
void hal_cache_invalidate(void);

/* Smallest programmable flash unit, in bytes. 1 means byte-writable flash. */
#ifndef WOLFBOOT_FLASH_WRITE_UNIT
#define WOLFBOOT_FLASH_WRITE_UNIT 1
#endif

/*
 * Optional overrides for erased-flash checking.
 * Return 1 if every byte in [address, address + len) is erased, 0 if not, or
 * a negative value on error. The weak default implementation does a plain read
 * and compares with FLASH_BYTE_ERASED. HALs where reading erased flash is
 * forbidden should override.
 */
int hal_flash_is_erased(haladdr_t address, int len);
int ext_flash_is_erased(uintptr_t address, int len);

/*
 * Lock the flash region [address, address + len) against writes.
 * Return 0 on success, or a negative value on failure.
 */
int hal_flash_protect(haladdr_t address, int len);

#ifdef WOLFBOOT_KEY_REVOCATION
/*
 * Revoked keystore slots, bit n = slot n, kept in storage the device cannot
 * clear (OTP, eFuse, TPM NV with a write-once policy). Set may only add bits.
 */
uint32_t hal_get_revoked_keys(void);
int hal_revoke_keys(uint32_t revoked);
#endif

#ifdef WOLFBOOT_SECURITY_VERSION
/*
 * Security version floor, kept in storage the device cannot decrement.
 * Get returns non-zero if the floor cannot be read (images are then
 * rejected); set may only raise it.
 */
int hal_get_security_version(uint32_t *svn);
int hal_raise_security_version(uint32_t svn);

/* Highest floor the backend can store; an image above it is rejected rather
 * than booted with no floor. */
#ifndef WOLFBOOT_SECURITY_VERSION_MAX
    #if defined(WOLFBOOT_TPM_POLICY_NV)
        #define WOLFBOOT_SECURITY_VERSION_MAX 64U
    #elif defined(ZYNQMP_EFUSE_SVN_NROWS)
        #define WOLFBOOT_SECURITY_VERSION_MAX \
            ((uint32_t)ZYNQMP_EFUSE_SVN_NROWS * 32U)
    #else
        #define WOLFBOOT_SECURITY_VERSION_MAX 0xFFFFFFFFU
    #endif
#endif
#endif
void hal_prepare_boot(void);

/* Re-attribute [start,end) non-cacheable, for memory shared with a
 * non-coherent bus master. Returns 0, or negative if the port cannot; see
 * docs/HAL.md. The weak default fails rather than doing nothing, so a caller
 * never silently runs DMA through write-back memory. */
int hal_dma_set_noncached(uintptr_t start, uintptr_t end);

#ifdef DUALBANK_SWAP
    void hal_flash_dualbank_swap(void);
#endif

#ifdef WOLFBOOT_DUALBOOT
    void* hal_get_primary_address(void);
    void* hal_get_update_address(void);
#endif

/* The FDT boot path needs these on a target that parses a device tree
 * without a full MMU configuration (RISC-V M-mode). */
#if defined(MMU) || defined(WOLFBOOT_FDT)
    void *hal_get_dts_address(void);
    void *hal_get_dts_update_address(void);
    /* Optional hook: supply a boot DTB when the loaded image carries none.
     * update_disk.c calls it only when dts_addr is still NULL (i.e. the FIT had
     * no fdt sub-image); the weak default returns NULL. */
    void *hal_get_boot_dts(void);
    /* Optional hook: run A/B boot-slot bookkeeping (e.g. RAUC try-counter
     * decrement + writeback). update_disk.c calls it UNCONDITIONALLY before any
     * DTB handling - not gated on whether the FIT embedded an fdt - so failover
     * cannot be silently disabled by adding an fdt sub-image. Runs while the
     * boot disk is still open. Weak default is a no-op returning 0. */
    int hal_boot_slot_select(void);

#endif /* MMU || WOLFBOOT_FDT */

#ifdef DISK_FAILOVER_ZEROIZE
/* Disk boot: why the operational slots are being given up on, handed to
 * hal_disk_failover() just before the golden slot is booted. */
enum disk_failover_cause {
    DISK_FAILOVER_NO_IMAGE = 1,  /* no readable, parseable image */
    DISK_FAILOVER_VERIFY,        /* integrity or signature failure */
    DISK_FAILOVER_UNCONFIRMED,   /* boot confirmation never arrived */
    DISK_FAILOVER_ROLLBACK,      /* only older images left */
    DISK_FAILOVER_NO_KEY         /* the image key could not be obtained */
};
int hal_disk_failover(int cause);
#endif /* DISK_FAILOVER_ZEROIZE */

#if defined(MMU) || defined(WOLFBOOT_FDT)
    /* Apply this target's device tree fixups in place, bounded by `capacity`
     * (the DTS staging window). Returns 0, or negative when the tree handed
     * to the OS is not the one wolfBoot meant to hand it. */
    int hal_dts_fixup(void* dts_addr, uint32_t capacity);
#endif

#ifdef WOLFBOOT_FIT_CONFIG_SELECT
    /*
     * Return the name of the FIT /configurations node to boot (e.g.
     * "conf-fcm"), or NULL to use the FIT's own `default` configuration.
     * Lets a target select a per-board configuration at runtime (board
     * detection), the way U-Boot's `bootm <addr>#conf-<board>` does. The
     * weak default returns NULL.
     */
    const char* hal_fit_config_name(void);
#endif

/* Optional watchdog kick. With -DWATCHDOG, wolfBoot calls this from its long
 * hash and flash copy/erase loops; a port overrides the weak no-op default
 * (see libwolfboot.c, hal/renesas-rx.c). Compiles out when WATCHDOG is unset. */
#ifdef WATCHDOG
void wolfBoot_watchdog_feed(void);
#else
#define wolfBoot_watchdog_feed() do {} while (0)
#endif

/* FPGA load mode constants + hal_fpga_load() prototype (kept in a standalone
 * header so the per-target HAL .c files can include just this, not all of
 * hal.h). Gated internally by WOLFBOOT_FPGA_BITSTREAM. */
#include "hal_fpga.h"

#if !defined(SPI_FLASH) && !defined(QSPI_FLASH) && !defined(OCTOSPI_FLASH)
    /* user supplied external flash interfaces */
    int  ext_flash_write(uintptr_t address, const uint8_t *data, int len);
    int  ext_flash_read(uintptr_t address, uint8_t *data, int len);
    int  ext_flash_erase(uintptr_t address, int len);
    void ext_flash_lock(void);
    void ext_flash_unlock(void);
#else
    #include "spi_flash.h"
    #define ext_flash_lock() do{}while(0)
    #define ext_flash_unlock() do{}while(0)
    #define ext_flash_read spi_flash_read
    #define ext_flash_write spi_flash_write
    static inline int ext_flash_erase(uintptr_t address, int len)
    {
        int ret = 0;
        uint32_t end = address + len - 1;
        uint32_t p;
        for (p = address; p <= end; p += SPI_FLASH_SECTOR_SIZE) {
            ret = spi_flash_sector_erase(p);
            if (ret != 0) {
                break;
            }
        }
        return ret;
    }
#endif /* !SPI_FLASH */

#ifdef TZEN

/* TrustZone hal API */

void hal_tz_claim_nonsecure_area(uint32_t address, int len);
void hal_tz_release_nonsecure_area(void);
void hal_tz_sau_init(void);
void hal_tz_sau_ns_region(void);
#if defined(WOLFBOOT_SECURE_APP)
/* Weak default SAU setup for a secure-application handoff: a port gets a
 * fully Secure hand-off with no work of its own, and overrides this only
 * to expose Non-secure regions before the jump. */
void hal_sau_init(void);
#endif
void hal_gtzc_init(void);

/* Needed by TZ to claim/release nonsecure flash areas */
void hal_flash_wait_complete(uint8_t bank);
void hal_flash_clear_errors(uint8_t bank);

#endif

#ifdef WOLFCRYPT_SECURE_MODE

void hal_trng_init(void);
void hal_trng_fini(void);
int hal_trng_get_entropy(unsigned char *out, unsigned len);

#endif

/* Attestation helpers (optional, weak stubs available). */
int hal_uds_derive_key(uint8_t *out, size_t out_len);
int hal_attestation_get_lifecycle(uint32_t *lifecycle);
int hal_attestation_get_implementation_id(uint8_t *buf, size_t *len);
int hal_attestation_get_ueid(uint8_t *buf, size_t *len);
int hal_attestation_get_iak_private_key(uint8_t *buf, size_t *len);

#ifdef WOLFBOOT_DICE_HW
/* Hardware DICE hooks — implement these to delegate CDI derivation and
 * attestation signing to a platform security boundary. */

/* Mix one boot-component measurement into the platform CDI chain.
 * measurement_desc identifies the component; use the WOLFBOOT_DICE_COMPONENT_*
 * macros from wolfboot/dice.h (e.g. WOLFBOOT_DICE_COMPONENT_WOLFBOOT,
 * WOLFBOOT_DICE_COMPONENT_BOOTIMAGE).
 * The platform updates its internal CDI state; no CDI material is returned. */
int hal_dice_update_cdi(const uint8_t *measurement, size_t meas_len,
                        const char *measurement_desc, size_t measurement_desc_len);

/* Derive and store the attestation keypair from the current CDI state.
 * The private key must not be exposed outside the platform security boundary.
 * Returns 0 on success. */
int hal_dice_create_attest_key(void);

/* Sign a pre-computed SHA-256 hash with the platform attestation key.
 * Output: 64-byte raw R||S (big-endian), same format as wolfCrypt ES256.
 * Must be called after hal_dice_create_attest_key(). */
int hal_dice_sign_hash(const uint8_t *hash, size_t hash_len,
                       uint8_t *sig, size_t *sig_len);

/* Retrieve the IAK public key cached by hal_dice_create_attest_key().
 * Output: 65-byte X9.63 uncompressed point (0x04 || X || Y).
 * The internal copy is zeroized after this call (read-once). */
int hal_dice_get_attest_pubkey(uint8_t *buf, size_t *len);
#endif /* WOLFBOOT_DICE_HW */

#ifdef FLASH_OTP_KEYSTORE

int hal_flash_otp_write(uint32_t flashAddress, const void* data, uint16_t length);
int hal_flash_otp_set_readonly(uint32_t flashAddress, uint16_t length);
int hal_flash_otp_read(uint32_t flashAddress, void* data, uint32_t length);

#endif

#ifdef TEST_FLASH
int hal_flash_test(void);
#endif


#if defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT)

#include "wolfhsm/wh_error.h"         /* wolfHSM error codes */
#include "wolfhsm/wh_client.h"        /* For client API access */
#include "wolfhsm/wh_client_crypto.h" /* For client crypto helper API */

extern whClientContext hsmClientCtx; /* global wolfHSM client context */

int hal_hsm_init_connect(void);
int hal_hsm_disconnect(void);

#elif defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER) /*WOLFBOOT_ENABLE_WOLFHSM_CLIENT*/

#include "wolfhsm/wh_error.h"
#include "wolfhsm/wh_server.h"
#include "wolfhsm/wh_server_crypto.h"
#include "wolfhsm/wh_server_keystore.h"
#if defined(WOLFBOOT_CERT_CHAIN_VERIFY)
#include "wolfhsm/wh_server_cert.h"
#endif

extern whServerContext hsmServerCtx; /* global wolfHSM server context */

int hal_hsm_server_init(void);
int hal_hsm_server_cleanup(void);

#endif /* WOLFBOOT_ENABLE_WOLFHSM_SERVER */

#if defined(WOLFBOOT_ENABLE_WOLFHSM_CLIENT) || \
    defined(WOLFBOOT_ENABLE_WOLFHSM_SERVER)

/* devId and KeyIds for wolfHSM operations */

extern const int hsmDevIdHash;   /* devId for image digest */
extern const int hsmDevIdPubKey; /* devId for signature verification */
extern const int hsmKeyIdPubKey; /* KeyId for public key operations */
#ifdef EXT_ENCRYPTED
extern const int hsmDevIdCrypt; /* devId for image (enc)decryption */
extern const int hsmKeyIdCrypt; /* KeyId for image (enc/dec)ryption */
#endif
#ifdef WOLFBOOT_CERT_CHAIN_VERIFY
/* List of NvmIds for trusted root CA certificates. Verification succeeds if
 * the cert chain anchors to any root in the list. The list length must not
 * exceed WOLFHSM_CFG_CERT_MAX_VERIFY_ROOTS. */
extern const whNvmId  hsmNvmIdCertRootCAList[];
extern const uint16_t hsmNvmIdCertRootCACount;
#endif

#endif /* WOLFBOOT_ENABLE_WOLFHSM_CLIENT || WOLFBOOT_ENABLE_WOLFHSM_SERVER */

#ifdef __cplusplus
}
#endif

#endif /* H_HAL_FLASH_ */
