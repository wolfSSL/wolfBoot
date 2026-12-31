WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/asn.o \
  $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/coding.o

# Shared wolfHSM client/server object lists. Defined here at the top so any
# downstream block (legacy WOLFHSM_CLIENT/SERVER, or WOLFCRYPT_TZ_WOLFHSM TZ
# engine) can reference them by variable name without ordering hazards.
WOLFHSM_CLIENT_OBJS := \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_client.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_client_nvm.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_client_cryptocb.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_client_crypto.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_client_dma.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_crypto.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_dma.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_utils.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_comm.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_comm.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_nvm.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_customcb.o

WOLFHSM_SERVER_OBJS := \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_utils.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_comm.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_nvm.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_nvm_flash.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_keyid.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_flash_unit.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_crypto.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_dma.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_server_dma.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_server.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_server_nvm.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_server_crypto.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_server_counter.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_server_keystore.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_server_customcb.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_customcb.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_keystore.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_crypto.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_counter.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_nvm.o \
  $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_comm.o

USE_CLANG?=0
USE_ARMCLANG?=0
ifneq ($(filter 1,$(USE_CLANG) $(USE_ARMCLANG)),)
  USE_GCC?=0
else
  USE_GCC?=1
endif
WOLFBOOT_TEST_FILLER?=0
WOLFBOOT_TIME_TEST?=0

# Generate a minimal ACPI table set (RSDP/XSDT/FADT/MADT/MCFG + DSDT) for the
# x86 FSP Linux payload, so the OS gets the interrupt model and PCI routing.
ifeq ($(ACPI),1)
  ifneq ($(TARGET),nai_68int6)
    $(error ACPI=1 tables (CPU list, DSDT routing) are specific to nai_68int6)
  endif
  CFLAGS+=-D"WOLFBOOT_ACPI"
endif
ifeq ($(TARGET),nai_68int6)
  ifneq ($(ACPI),1)
    $(error nai_68int6 needs ACPI=1: its PCI interrupt routing is only in the DSDT)
  endif
  # Board: 68INT6 (Tiger Lake UP3) or 68INT6H (Tiger Lake-H with a PCH-H)
  NAI_68INT6_BOARD?=68INT6
  ifneq ($(words $(NAI_68INT6_BOARD)),1)
    $(error NAI_68INT6_BOARD must be 68INT6 or 68INT6H)
  endif
  ifeq ($(filter 68INT6 68INT6H,$(NAI_68INT6_BOARD)),)
    $(error NAI_68INT6_BOARD must be 68INT6 or 68INT6H)
  endif
  ifneq ($(filter 68INT6H,$(NAI_68INT6_BOARD)),)
    CFLAGS+=-DWOLFBOOT_NAI_68INT6H -DWOLFBOOT_TGL_PCH_H
  else
    CFLAGS+=-DWOLFBOOT_NAI_68INT6
  endif
  # PCIe switch straps and start-up delays (see docs/Targets.md)
  NAI_68INT6_PCIE_LANES?=8x1
  NAI_68INT6_PCIE_LANE_CONFIGS:=8x1 1x4_4x1 4x1_1x4 1x4_1x4 1x8
  ifeq ($(filter $(NAI_68INT6_PCIE_LANES),$(NAI_68INT6_PCIE_LANE_CONFIGS)),)
    $(error NAI_68INT6_PCIE_LANES must be one of: $(NAI_68INT6_PCIE_LANE_CONFIGS))
  endif
  CFLAGS+=-DNAI_68INT6_PCIE_LANES_$(NAI_68INT6_PCIE_LANES)
  # PCI BAR pools in the 0x80000000-0xBFFFFFFF window the DSDT advertises:
  # 512 MB each, so a large BAR behind the PCIe switch leaves room for the
  # devices enumerated after it
  CFLAGS+=-DPCI_MMIO32_BASE=0x80000000ULL -DPCI_MMIO32_LENGTH=0x20000000U
  CFLAGS+=-DPCI_MMIO32_PREFETCH_BASE=0xA0000000ULL
  CFLAGS+=-DPCI_MMIO32_PREFETCH_LENGTH=0x20000000U
  $(foreach option,FSP_HYPERTHREADING FSP_IN_BAND_ECC NAI_68INT6_PCIE_NT NAI_68INT6_BACKPLANE_CLK \
    NAI_68INT6_PCIE_LINK_DELAY_S NAI_68INT6_BOOT_DELAY_S \
    NAI_68INT6_FPGA_READY_DELAY_S NAI_68INT6_DEBUG_CONSENT, \
    $(if $($(option)),$(eval CFLAGS+=-D$(option)=$($(option)))))
endif

# These options need wolfTPM and turn it on, so an explicit WOLFTPM=0 alongside
# one of them is a conflict rather than something to override silently.
ifeq ($(WOLFTPM),0)
  ifneq ($(filter 1,$(ANTI_ROLLBACK) $(MEASURED_BOOT) $(WOLFBOOT_TPM_VERIFY) \
                    $(WOLFBOOT_TPM_KEYSTORE) $(WOLFBOOT_TPM_SEAL)),)
    $(error WOLFTPM=0 conflicts with ANTI_ROLLBACK, MEASURED_BOOT, WOLFBOOT_TPM_VERIFY, WOLFBOOT_TPM_KEYSTORE or WOLFBOOT_TPM_SEAL; set those to 0 too)
  endif
endif

# TPM NV version floor and boot audit counters (see docs/Targets.md).
# HALT_ON_FAILURE also halts when the TPM state cannot be read or locked.
ifeq ($(ANTI_ROLLBACK),1)
  ifeq ($(filter $(TARGET),x86_fsp_qemu kontron_vx3060_s2 nai_68int6),)
    $(error ANTI_ROLLBACK=1 is only wired into the x86 FSP disk boot)
  endif
  CFLAGS+=-D"WOLFBOOT_ANTI_ROLLBACK"
  # The backend is TPM NV (src/boot_state_tpm.c), so wolfTPM is required.
  WOLFTPM:=1
  ifeq ($(ANTI_ROLLBACK_HALT_ON_FAILURE),1)
    CFLAGS+=-D"WOLFBOOT_ANTI_ROLLBACK_HALT_ON_FAILURE"
  endif
endif

ifeq ($(USE_CLANG),1)
  ifeq ($(USE_GCC),1)
    $(error USE_CLANG=1 is incompatible with USE_GCC=1; set USE_GCC=0)
  endif
  ifeq ($(ARMORED),1)
    $(error USE_CLANG=1 requires ARMORED=0)
  endif
endif

ifeq ($(USE_ARMCLANG),1)
  ifeq ($(USE_GCC),1)
    $(error USE_ARMCLANG=1 is incompatible with USE_GCC=1; set USE_GCC=0)
  endif
  ifeq ($(USE_CLANG),1)
    $(error USE_ARMCLANG=1 is incompatible with USE_CLANG=1)
  endif
  ifeq ($(ARMORED),1)
    $(error USE_ARMCLANG=1 requires ARMORED=0)
  endif
endif

# Support for Built-in ROT into OTP flash memory
ifeq ($(FLASH_OTP_KEYSTORE),1)
    CFLAGS+=-D"FLASH_OTP_KEYSTORE"
endif

# PolarFire SoC: trust anchor in secure NVM (sNVM).  SNVM_KEYSTORE serves keys at runtime.
ifeq ($(SNVM_KEYSTORE),1)
    CFLAGS+=-D"SNVM_KEYSTORE"
endif
# Shared refusal text for every knob below that writes sNVM.
SNVM_WRITE_GATE_MSG=writes sNVM: irreversible, and a brownout mid-write can lock the page \
        read-only. Re-run with WOLFBOOT_SNVM_WRITE_APPROVED=1 to confirm
# sNVM page numbers, overridable per board; the headers range-check them.
ifneq ($(SNVM_KEYSTORE_MODULE),)
    CFLAGS+=-DSNVM_KEYSTORE_MODULE=$(SNVM_KEYSTORE_MODULE)
endif
ifneq ($(SNVM_KEYSTORE_MAX_MODULES),)
    CFLAGS+=-DSNVM_KEYSTORE_MAX_MODULES=$(SNVM_KEYSTORE_MAX_MODULES)
endif
ifneq ($(SNVM_GOLDEN_ENCKEY_MODULE),)
    CFLAGS+=-DSNVM_GOLDEN_ENCKEY_MODULE=$(SNVM_GOLDEN_ENCKEY_MODULE)
endif
ifneq ($(SNVM_ENCKEY_MODULE),)
    CFLAGS+=-DSNVM_ENCKEY_MODULE=$(SNVM_ENCKEY_MODULE)
endif
ifeq ($(SNVM_KEYSTORE_PROVISION),1)
    ifeq ($(SNVM_KEYSTORE),1)
        $(error SNVM_KEYSTORE_PROVISION writes the compiled-in keystore to sNVM \
                and cannot be combined with SNVM_KEYSTORE=1, which serves keys \
                from sNVM instead of compiling them in.)
    endif
    ifneq ($(WOLFBOOT_SNVM_WRITE_APPROVED),1)
        $(error SNVM_KEYSTORE_PROVISION $(SNVM_WRITE_GATE_MSG))
    endif
    CFLAGS+=-D"SNVM_KEYSTORE_PROVISION"
endif

# Production hardening: REQUIRE_ROM needs every keystore page ROM-flagged (bitstream only), and
# MPFS_SCB_SMODE_DENY PMP-fences the System Controller mailbox off S-mode and drops its OS nodes.
ifeq ($(SNVM_KEYSTORE_REQUIRE_ROM),1)
    ifneq ($(SNVM_KEYSTORE),1)
        $(error SNVM_KEYSTORE_REQUIRE_ROM=1 needs SNVM_KEYSTORE=1)
    endif
    CFLAGS+=-D"SNVM_KEYSTORE_REQUIRE_ROM"
endif
ifeq ($(MPFS_SCB_SMODE_DENY),1)
    # The fence is installed at the M->S hand-off, so an S-mode build under HSS cannot claim it.
    ifeq ($(WOLFBOOT_TARGET_BUILD),1)
        ifneq ($(RISCV_MMODE),1)
            $(error MPFS_SCB_SMODE_DENY=1 needs the M-mode target (RISCV_MMODE=1))
        endif
    endif
    CFLAGS+=-D"MPFS_SCB_SMODE_DENY" -DWOLFBOOT_PMP_DENY_BASE=0x37020000UL \
            -DWOLFBOOT_PMP_DENY_SIZE=0x1000UL
endif

# SBI vendor extension (EID 0x09000029, the HSS one) serving the OS: firmware version, device
# serial, PUF keys by purpose, System Controller services behind the mailbox fence.  M-mode only.
ifeq ($(MPFS_SBI_VENDOR),1)
    ifeq ($(WOLFBOOT_TARGET_BUILD),1)
        ifneq ($(RISCV_MMODE),1)
            $(error MPFS_SBI_VENDOR=1 needs the M-mode target (RISCV_MMODE=1))
        endif
    endif
    CFLAGS+=-D"MPFS_SBI_VENDOR"
    ifneq ($(HASH),SHA384)
        AUX_HASH_ALGOS+=sha384
    endif
endif

# System Controller SPI flash erase/write/read for the OS over the vendor extension.  Needs the
# mailbox fence, and compiles the SC CoreQSPI driver into a build that boots from elsewhere.
ifeq ($(MPFS_SBI_SC_FLASH),1)
    ifneq ($(MPFS_SBI_VENDOR)$(MPFS_SCB_SMODE_DENY),11)
        $(error MPFS_SBI_SC_FLASH=1 requires MPFS_SBI_VENDOR=1 and MPFS_SCB_SMODE_DENY=1)
    endif
    ifeq ($(EXT_FLASH),1)
        $(error MPFS_SBI_SC_FLASH=1 is for a build that does not boot from the SC flash (EXT_FLASH=0))
    endif
    CFLAGS+=-D"MPFS_SBI_SC_FLASH" -D"MPFS_SC_SPI"
endif

# Field recovery: before the golden slot boots, zero the sNVM image-key page and the head of both
# operational slots (hal_disk_failover).  The golden image must be a plaintext signed image, unless
# DISK_GOLDEN_ENCRYPT_KEY gives it a key of its own.
ifeq ($(DISK_FAILOVER_ZEROIZE),1)
    ifneq ($(DISK_GOLDEN_SLOT)$(SNVM_KEK),11)
        $(error DISK_FAILOVER_ZEROIZE=1 requires DISK_GOLDEN_SLOT=1 and SNVM_KEK=1)
    endif
    ifeq ($(SNVM_ENCKEY_PROVISION),1)
        $(error DISK_FAILOVER_ZEROIZE=1 and SNVM_ENCKEY_PROVISION=1 undo each \
                other at every boot; build one or the other)
    endif
    ifneq ($(WOLFBOOT_SNVM_WRITE_APPROVED),1)
        $(error DISK_FAILOVER_ZEROIZE $(SNVM_WRITE_GATE_MSG))
    endif
    CFLAGS+=-D"DISK_FAILOVER_ZEROIZE"
endif

# Keep the golden image encrypted across a zeroize by storing its image key in a second sNVM
# module (SNVM_GOLDEN_ENCKEY_MODULE), which the failover never erases.  The platform must
# implement wolfBoot_select_golden_encrypt_key(); there is deliberately no default, so a build
# that cannot select a key fails to link rather than decrypting the golden image with the wrong one.
# One-time writer for the golden image's key.  Deliberately independent of
# DISK_GOLDEN_ENCRYPT_KEY so a provisioning-only build can populate the second module:
# a provisioning run cannot be built together with DISK_FAILOVER_ZEROIZE, and the module
# written here is one the zeroize never touches.  Provision first, then build the runtime
# image.
ifeq ($(SNVM_GOLDEN_ENCKEY_PROVISION),1)
    ifneq ($(SNVM_KEK),1)
        $(error SNVM_GOLDEN_ENCKEY_PROVISION=1 requires SNVM_KEK=1)
    endif
    ifneq ($(WOLFBOOT_SNVM_WRITE_APPROVED),1)
        $(error SNVM_GOLDEN_ENCKEY_PROVISION $(SNVM_WRITE_GATE_MSG))
    endif
    CFLAGS+=-D"SNVM_GOLDEN_ENCKEY_PROVISION"
    ifeq ($(SNVM_ENCKEY_INSECURE_TEST_KEY),1)
        CFLAGS+=-D"SNVM_ENCKEY_INSECURE_TEST_KEY"
    endif
    ifeq ($(SNVM_ENCKEY_PROVISION_EXTERN),1)
        CFLAGS+=-D"SNVM_ENCKEY_PROVISION_EXTERN"
    endif
endif

ifeq ($(DISK_GOLDEN_ENCRYPT_KEY),1)
    ifneq ($(DISK_GOLDEN_SLOT)$(SNVM_KEK),11)
        $(error DISK_GOLDEN_ENCRYPT_KEY=1 requires DISK_GOLDEN_SLOT=1 and SNVM_KEK=1)
    endif
    CFLAGS+=-D"DISK_GOLDEN_ENCRYPT_KEY"
endif
# QSPI SCK divider: a QSPI_CLK_DIV_* name from hal/mpfs250.h, default QSPI_CLK_DIV_8.
ifneq ($(MPFS_QSPI_CLK_DIV),)
    CFLAGS+=-DMPFS_QSPI_CLK_DIV=$(MPFS_QSPI_CLK_DIV)
endif

# Per-board LPDDR4 and SD values; unset, the HAL's Video Kit defaults apply.
ifneq ($(MPFS_DDR_BCLK_PHASE),)
    CFLAGS+=-DMPFS_DDR_BCLK_PHASE=$(MPFS_DDR_BCLK_PHASE)
endif
ifneq ($(MPFS_PHY_RPC156_VAL),)
    CFLAGS+=-DMPFS_PHY_RPC156_VAL=$(MPFS_PHY_RPC156_VAL)
endif
ifneq ($(MPFS_SD_EMMC_DEMUX_ADDR),)
    CFLAGS+=-DMPFS_SD_EMMC_DEMUX_ADDR=$(MPFS_SD_EMMC_DEMUX_ADDR)
endif
# CPU pattern test over the mapped DDR windows after training; its only output is the console.
ifeq ($(MPFS_DDR_MEMTEST),1)
    ifneq ($(DEBUG_UART),1)
        $(error MPFS_DDR_MEMTEST=1 needs DEBUG_UART=1: the test reports through the UART)
    endif
    CFLAGS+=-D"MPFS_DDR_MEMTEST"
endif

# Read-only survey of a range of sNVM pages at boot: each page's admin word (ROM flag), state and
# checksum, never the contents, since one of the default range's pages holds the wrapped image key.
MPFS_SNVM_DUMP_FIRST?=200
MPFS_SNVM_DUMP_COUNT?=2
ifeq ($(MPFS_SNVM_DUMP),1)
    ifeq ($(WOLFBOOT_TARGET_BUILD),1)
        ifneq ($(RISCV_MMODE),1)
            $(error MPFS_SNVM_DUMP=1 needs the M-mode target (RISCV_MMODE=1): \
                    only M-mode reaches the System Controller mailbox)
        endif
    endif
    CFLAGS+=-D"MPFS_SNVM_DUMP" \
            -DMPFS_SNVM_DUMP_FIRST=$(MPFS_SNVM_DUMP_FIRST) \
            -DMPFS_SNVM_DUMP_COUNT=$(MPFS_SNVM_DUMP_COUNT)
endif

# Read-only survey of the System Controller services this die serves: serial number, nonce/TRNG and
# PUF emulation. Prints each service's status and two stability comparisons, never a value, since the
# PUF response and the serial number are device-unique. On by default for the M-mode mpfs250 target
# (MPFS_SC_PROBE=0 disables it); under HSS the mailbox belongs to HSS, so an S-mode build refuses it.
ifeq ($(TARGET)$(RISCV_MMODE),mpfs2501)
    MPFS_SC_PROBE?=1
endif
ifeq ($(MPFS_SC_PROBE),1)
    ifeq ($(WOLFBOOT_TARGET_BUILD),1)
        ifneq ($(RISCV_MMODE),1)
            $(error MPFS_SC_PROBE=1 needs the M-mode target (RISCV_MMODE=1): \
                    only M-mode reaches the System Controller mailbox)
        endif
    endif
    CFLAGS+=-D"MPFS_SC_PROBE"
endif

# Leave the MSS watchdog nodes in the dtb and stop the parked E51 refreshing them, so the OS owns
# the watchdogs after the hand-off and must service them itself. An S-mode build under HSS then
# never refreshes them, so the OS driver can still program them at probe.
ifeq ($(MPFS_WDT_NODES_KEEP),1)
    CFLAGS+=-D"MPFS_WDT_NODES_KEEP"
endif

# Memory owned by a hart outside the OS (an HSS AMP payload, e.g. bare metal on
# U54_4): reserved in the kernel dtb so Linux never allocates it.
ifneq ($(MPFS_AMP_MEM_BASE),)
    ifeq ($(MPFS_AMP_MEM_SIZE),)
        $(error MPFS_AMP_MEM_BASE needs MPFS_AMP_MEM_SIZE)
    endif
    CFLAGS+=-DMPFS_AMP_MEM_BASE=$(MPFS_AMP_MEM_BASE)
    CFLAGS+=-DMPFS_AMP_MEM_SIZE=$(MPFS_AMP_MEM_SIZE)
endif
ifneq ($(MPFS_AMP_MEM_SIZE),)
    ifeq ($(MPFS_AMP_MEM_BASE),)
        $(error MPFS_AMP_MEM_SIZE needs MPFS_AMP_MEM_BASE)
    endif
endif

# M-mode: start a bare-metal image from the FIT on one U54 (an AMP hart) beside
# Linux.  The image is loaded at MPFS_AMP_MEM_BASE and entered in M-mode.
ifneq ($(MPFS_AMP_HART),)
    ifneq ($(RISCV_MMODE),1)
        $(error MPFS_AMP_HART needs the M-mode target (RISCV_MMODE=1))
    endif
    ifeq ($(MPFS_AMP_MEM_BASE),)
        $(error MPFS_AMP_HART needs MPFS_AMP_MEM_BASE and MPFS_AMP_MEM_SIZE)
    endif
    ifeq ($(MPFS_WDT_NODES_KEEP),1)
        $(error MPFS_AMP_HART needs the E51 to keep refreshing the watchdogs; drop MPFS_WDT_NODES_KEEP)
    endif
    ifneq ($(DISK_SDCARD),1)
        ifneq ($(DISK_EMMC),1)
            $(error MPFS_AMP_HART loads its image from the FIT on SD or eMMC (DISK_SDCARD=1 or DISK_EMMC=1))
        endif
    endif
    ifeq ($(filter 2 3 4,$(MPFS_AMP_HART)),)
        $(error MPFS_AMP_HART must be 2, 3 or 4: hart 0 is the E51 and Linux boots on hart 1)
    endif
    MPFS_AMP_IMAGE?=fwtpm-1
    CFLAGS+=-DMPFS_AMP_HART=$(MPFS_AMP_HART)
    CFLAGS+=-DMPFS_AMP_IMAGE='"$(MPFS_AMP_IMAGE)"'
endif

# PUF-derived KEK + RFC 3394 AES key-wrap for sNVM-stored keys.
ifeq ($(SNVM_KEK),1)
    # The KEK only wraps the image-encryption key, so it rides on the AES-256 ENCRYPT build's AES.
    ifneq ($(ENCRYPT)$(ENCRYPT_WITH_AES256)$(CUSTOM_ENCRYPT_KEY),111)
        $(error SNVM_KEK=1 requires ENCRYPT=1 ENCRYPT_WITH_AES256=1 \
                CUSTOM_ENCRYPT_KEY=1)
    endif
    CFLAGS+=-D"SNVM_KEK"
    CFLAGS+=-DHAVE_AES_KEYWRAP -DWOLFSSL_AES_DIRECT -DHAVE_AES_ECB \
            -DHAVE_AES_DECRYPT
    # The KEK derivation is SHA-384 whatever the image hash is.
    ifneq ($(HASH),SHA384)
        AUX_HASH_ALGOS+=sha384
    endif
endif
# One-time writer for the PUF-wrapped image-encryption key into sNVM.
ifeq ($(SNVM_ENCKEY_PROVISION),1)
    ifneq ($(SNVM_KEK)$(ENCRYPT)$(CUSTOM_ENCRYPT_KEY),111)
        $(error SNVM_ENCKEY_PROVISION requires SNVM_KEK=1 ENCRYPT=1 \
                CUSTOM_ENCRYPT_KEY=1, which build the provider it calls.)
    endif
    ifneq ($(WOLFBOOT_SNVM_WRITE_APPROVED),1)
        $(error SNVM_ENCKEY_PROVISION $(SNVM_WRITE_GATE_MSG))
    endif
    CFLAGS+=-D"SNVM_ENCKEY_PROVISION"
    # Second acknowledgement: the built-in key is a public test vector, so no confidentiality.
    ifeq ($(SNVM_ENCKEY_INSECURE_TEST_KEY),1)
        CFLAGS+=-D"SNVM_ENCKEY_INSECURE_TEST_KEY"
    endif
    # Production path: the integrator's object defines snvm_enckey_prov_key/_nonce.
    ifeq ($(SNVM_ENCKEY_PROVISION_EXTERN),1)
        CFLAGS+=-D"SNVM_ENCKEY_PROVISION_EXTERN"
    endif
endif

ifeq ($(WOLFBOOT_TEST_FILLER),1)
    CFLAGS+=-D"WOLFBOOT_TEST_FILLER"
endif

ifeq ($(WOLFBOOT_TIME_TEST),1)
    CFLAGS+=-D"WOLFBOOT_TIME_TEST"
endif

# Persist update/boot/rollback failure diagnostics to a dedicated flash region
ifeq ($(WOLFBOOT_PERSIST_FAILURE_STATUS),1)
    CFLAGS+=-D"WOLFBOOT_PERSIST_FAILURE_STATUS"
    ifneq ($(WOLFBOOT_DIAGNOSTICS_ADDRESS),)
        CFLAGS+=-D"WOLFBOOT_DIAGNOSTICS_ADDRESS=$(WOLFBOOT_DIAGNOSTICS_ADDRESS)"
    endif
    ifneq ($(WOLFBOOT_DIAGNOSTICS_SECTORS),)
        CFLAGS+=-D"WOLFBOOT_DIAGNOSTICS_SECTORS=$(WOLFBOOT_DIAGNOSTICS_SECTORS)"
    endif
    ifneq ($(WOLFBOOT_DIAGNOSTICS_RECORD_SIZE),)
        CFLAGS+=-D"WOLFBOOT_DIAGNOSTICS_RECORD_SIZE=$(WOLFBOOT_DIAGNOSTICS_RECORD_SIZE)"
    endif
    ifeq ($(WOLFBOOT_DIAGNOSTICS_EXT),1)
        CFLAGS+=-D"WOLFBOOT_DIAGNOSTICS_EXT"
    endif
endif

# Support for TPM signature verification
ifeq ($(WOLFBOOT_TPM_VERIFY),1)
  WOLFTPM:=1
  CFLAGS+=-D"WOLFBOOT_TPM_VERIFY"
endif

## Measured boot requires TPM to be present
ifeq ($(MEASURED_BOOT),1)
  WOLFTPM:=1
  CFLAGS+=-D"WOLFBOOT_MEASURED_BOOT"
  CFLAGS+=-D"WOLFBOOT_MEASURED_PCR_A=$(MEASURED_PCR_A)"
  ifneq ($(MEASURED_PCR_OS),)
    CFLAGS+=-D"WOLFBOOT_MEASURED_PCR_OS=$(MEASURED_PCR_OS)"
  endif
  ifeq ($(MEASURED_BOOT_APP_PARTITION),1)
    CFLAGS+=-D"WOLFBOOT_MEASURED_BOOT_APP_PARTITION"
  endif
endif

## Measured boot via the platform firmware TPM behind EFI_TCG2_PROTOCOL, for
## UEFI-application targets (e.g. aarch64_efi on NVIDIA Jetson). wolfBoot
## measures the verified next-stage image into a PCR with HashLogExtendEvent;
## the firmware / fTPM owns the TPM, so this pulls in NO wolfTPM transport.
ifeq ($(MEASURED_BOOT_TCG2),1)
  MEASURED_PCR_A ?= 9
  CFLAGS+=-D"WOLFBOOT_MEASURED_BOOT_EFI_TCG2"
  CFLAGS+=-D"WOLFBOOT_MEASURED_PCR_A=$(MEASURED_PCR_A)"
  OBJS+=src/fdt_pack.o
endif

## TPM keystore
ifeq ($(WOLFBOOT_TPM_KEYSTORE),1)
  WOLFTPM:=1
  CFLAGS+=-D"WOLFBOOT_TPM_KEYSTORE"
  ifneq ($(WOLFBOOT_TPM_KEYSTORE_AUTH),)
    CFLAGS+=-DWOLFBOOT_TPM_KEYSTORE_AUTH='"$(WOLFBOOT_TPM_KEYSTORE_AUTH)"'
  endif
  ifneq ($(WOLFBOOT_TPM_KEYSTORE_NV_BASE),)
    CFLAGS+=-D"WOLFBOOT_TPM_KEYSTORE_NV_BASE=$(WOLFBOOT_TPM_KEYSTORE_NV_BASE)"
  endif
endif

## TPM manufacturing identity: precomputed per-device authValue is the default
## (no master secret on device). Opt into on-device derive-from-master mode:
ifeq ($(WOLFBOOT_TPM_MFG_AUTH_DERIVE),1)
  CFLAGS+=-D"WOLFBOOT_TPM_MFG_AUTH_DERIVE"
endif

ifeq ($(WOLFBOOT_ATTESTATION_IAK),1)
  CFLAGS+=-D"WOLFBOOT_ATTESTATION_IAK"
endif

ifeq ($(WOLFBOOT_UDS_UID_FALLBACK_FORTEST),1)
  $(warning WOLFBOOT_UDS_UID_FALLBACK_FORTEST=1 derives UDS from the publicly-readable device UID; do not use in production)
  CFLAGS+=-D"WOLFBOOT_UDS_UID_FALLBACK_FORTEST"
endif

ifeq ($(WOLFBOOT_UDS_OBKEYS),1)
  ifneq ($(TARGET),stm32h5)
    $(error WOLFBOOT_UDS_OBKEYS is only supported on STM32H5 targets)
  endif
  CFLAGS+=-D"WOLFBOOT_UDS_OBKEYS"
endif

## Sealing a secret into the TPM
ifeq ($(WOLFBOOT_TPM_SEAL),1)
  WOLFTPM:=1
  CFLAGS+=-D"WOLFBOOT_TPM_SEAL"
  ifneq ($(WOLFBOOT_TPM_SEAL_AUTH),)
    CFLAGS+=-DWOLFBOOT_TPM_SEAL_AUTH='"$(WOLFBOOT_TPM_SEAL_AUTH)"'
  endif
  ifneq ($(WOLFBOOT_TPM_SEAL_NV_BASE),)
    CFLAGS+=-D"WOLFBOOT_TPM_SEAL_NV_BASE=$(WOLFBOOT_TPM_SEAL_NV_BASE)"
  endif
  ifneq ($(WOLFBOOT_TPM_SEAL_KEY_ID),)
    CFLAGS+=-D"WOLFBOOT_TPM_SEAL_KEY_ID=$(WOLFBOOT_TPM_SEAL_KEY_ID)"
  endif
  ifneq ($(POLICY_FILE),)
    SIGN_OPTIONS+=--policy $(POLICY_FILE)
  endif
endif

## Monolithic self-update: erase covers fw_size so the payload can span
## the bootloader region into the contiguous boot partition.
ifeq ($(WOLFBOOT_SELF_UPDATE_MONOLITHIC),1)
  SELF_UPDATE_MONOLITHIC:=1
endif
ifeq ($(SELF_UPDATE_MONOLITHIC),1)
  CFLAGS+=-DWOLFBOOT_SELF_UPDATE_MONOLITHIC
  DISABLE_BACKUP=1
endif

## Persist wolfBoot self header at fixed address
## Invariants and defaults are enforced in wolfboot.h
ifeq ($(WOLFBOOT_SELF_HEADER),1)
  CFLAGS+=-DWOLFBOOT_SELF_HEADER
  ifeq ($(WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS),)
    $(error WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS must be set when WOLFBOOT_SELF_HEADER=1)
  endif
  ifneq ($(WOLFBOOT_SELF_HEADER_SIZE),)
    CFLAGS+=-D"WOLFBOOT_SELF_HEADER_SIZE=$(WOLFBOOT_SELF_HEADER_SIZE)"
  endif
  ifeq ($(SELF_HEADER_EXT),1)
    CFLAGS+=-DWOLFBOOT_SELF_HEADER_EXT
  endif
endif

## DSA Settings
ifeq ($(SIGN),NONE)
  ifeq ($(WOLFBOOT_SECURE_APP),1)
    $(error SIGN=NONE is incompatible with the authenticated secure-app handoff)
  endif
  $(warning SIGN=NONE / WOLFBOOT_NO_SIGN=1 disables firmware signature verification; images are NOT authenticated. Do not use in production.)
  SIGN_OPTIONS+=--no-sign
  ifeq ($(HASH),SHA384)
    STACK_USAGE=3760
  else
    STACK_USAGE=1216
  endif

  CFLAGS+=-DWOLFBOOT_NO_SIGN
endif

ifeq ($(IMAGE_HEADER_SIZE),)
  IMAGE_HEADER_SIZE=256
endif

ifeq ($(WOLFBOOT_SMALL_STACK),1)
  CFLAGS+=-D"WOLFBOOT_SMALL_STACK" -D"XMALLOC_USER"
  STACK_USAGE=4096
  OBJS+=./src/xmalloc.o
endif

# GCC 13 overestimates some wolfTPM wrapper stack usage; keep TPM
# limits above 10 KB to avoid false -Wstack-usage failures.
STACK_USAGE_WOLFTPM=10680


ECC_OBJS= \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/ecc.o

# SM2/SM3 from the wolfsm submodule. The in-tree wolfSSL copies are stubs
# that #error pointing at wolfsm; the header shim (build-wolfsm/) maps the
# <wolfssl/wolfcrypt/smX.h> includes onto the submodule.
# SM2_SP_OBJS mirrors the SP math objects selected by arch.mk onto wolfsm's
# per-arch SM2 curve objects (sp_c32 -> sp_sm2_c32, sp_c64 -> sp_sm2_c64,
# sp_x86_64 -> sp_sm2_x86_64, sp_arm32/armthumb/cortexm/arm64 -> matching
# sp_sm2 file); sp_int.o is the math core, not a curve, so it is filtered.
# Required for SP math builds (ecc.c compiles the generic software keygen
# and point paths out under WOLFSSL_SP_MATH); empty for FAST_MATH builds.
SM_OBJS= \
    $(WOLFBOOT_LIB_WOLFSM)/sm2.o \
    $(WOLFBOOT_LIB_WOLFSM)/sm3.o
SM2_SP_OBJS=$(patsubst $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sp_%.o,$(WOLFBOOT_LIB_WOLFSM)/sp_sm2_%.o,$(filter-out $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sp_int.o,$(filter $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sp_%.o,$(MATH_OBJS))))

ED25519_OBJS=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha512.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/ed25519.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/ge_low_mem.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/fe_low_mem.o

ED448_OBJS=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/ed448.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/ge_low_mem.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/ge_448.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/fe_448.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/fe_low_mem.o

RSA_OBJS=\
    $(RSA_EXTRA_OBJS) \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/rsa.o

LMS_OBJS=\
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/wc_lms.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/wc_lms_impl.o

LMS_EXTRA=\
    -D"WOLFSSL_HAVE_LMS" \
    -D"WOLFSSL_WC_LMS_SMALL" \
    -D"WOLFSSL_LMS_MAX_LEVELS=$(LMS_LEVELS)" \
    -D"WOLFSSL_LMS_MAX_HEIGHT=$(LMS_HEIGHT)" \
    -D"LMS_LEVELS=$(LMS_LEVELS)" -D"LMS_HEIGHT=$(LMS_HEIGHT)" \
    -D"LMS_WINTERNITZ=$(LMS_WINTERNITZ)" \
    -D"LMS_IMAGE_SIGNATURE_SIZE"=$(IMAGE_SIGNATURE_SIZE) \
    -D"WOLFSSL_LMS_VERIFY_ONLY"

XMSS_OBJS=\
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/wc_xmss.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/wc_xmss_impl.o

XMSS_EXTRA=\
    -D"WOLFSSL_HAVE_XMSS" \
    -D"WOLFSSL_WC_XMSS_SMALL" \
    -DWOLFBOOT_XMSS_PARAMS=\"$(XMSS_PARAMS)\"  \
    -D"XMSS_IMAGE_SIGNATURE_SIZE"=$(IMAGE_SIGNATURE_SIZE) \
    -D"WOLFSSL_XMSS_VERIFY_ONLY" -D"WOLFSSL_XMSS_MAX_HEIGHT=32"

ML_DSA_OBJS=\
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/wc_mldsa.o

ML_DSA_EXTRA=\
    -D"ML_DSA_IMAGE_SIGNATURE_SIZE"=$(IMAGE_SIGNATURE_SIZE) \
    -D"ML_DSA_LEVEL"=$(ML_DSA_LEVEL)

ifeq ($(SIGN),ECC256)
  KEYGEN_OPTIONS+=--ecc256
  SIGN_OPTIONS+=--ecc256
  WOLFCRYPT_OBJS+=$(ECC_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_ECC256"
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
       STACK_USAGE=4096
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=5264
      else
        STACK_USAGE=7632
      endif
    endif
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 256; echo $$?),0)
    IMAGE_HEADER_SIZE=256
  endif
endif

ifeq ($(SIGN),ECC384)
  KEYGEN_OPTIONS+=--ecc384
  SIGN_OPTIONS+=--ecc384
  WOLFCRYPT_OBJS+=$(ECC_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_ECC384"
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
       STACK_USAGE=5880
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=11248
      else ifeq ($(ARCH),AARCH64)
        # sp_arm64.c sp_384_ecc_mulmod_win_add_sub_6 needs 11232 with GCC 13
        STACK_USAGE=11264
      else
        STACK_USAGE=11216
      endif
    endif
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 512; echo $$?),0)
    IMAGE_HEADER_SIZE=512
  endif
endif

ifeq ($(SIGN),ECC521)
  KEYGEN_OPTIONS+=--ecc521
  SIGN_OPTIONS+=--ecc521
  CFLAGS+=-D"WOLFBOOT_SIGN_ECC521"
  WOLFCRYPT_OBJS+=$(ECC_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
       STACK_USAGE=4096
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=11256
      else
        STACK_USAGE=8480
      endif
    endif
  endif

  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 512; echo $$?),0)
    IMAGE_HEADER_SIZE=512
  endif
endif

ifeq ($(SIGN),ED25519)
  KEYGEN_OPTIONS+=--ed25519
  SIGN_OPTIONS+=--ed25519
  WOLFCRYPT_OBJS+=$(ED25519_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_ED25519"
  ifeq ($(WOLFTPM),1)
    STACK_USAGE=$(STACK_USAGE_WOLFTPM)
  else
    STACK_USAGE?=5000
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 256; echo $$?),0)
    IMAGE_HEADER_SIZE=256
  endif
endif

ifeq ($(SIGN),ED448)
  KEYGEN_OPTIONS+=--ed448
  SIGN_OPTIONS+=--ed448
  WOLFCRYPT_OBJS+= $(ED448_OBJS)
  ifeq ($(WOLFTPM),1)
    STACK_USAGE=$(STACK_USAGE_WOLFTPM)
  else
    ifeq ($(WOLFBOOT_SMALL_STACK),1)
      STACK_USAGE?=1024
    else
      STACK_USAGE?=4578
    endif
  endif


  ifneq ($(HASH),SHA3)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha3.o
  endif
  CFLAGS+=-D"WOLFBOOT_SIGN_ED448"
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 512; echo $$?),0)
    IMAGE_HEADER_SIZE=512
  endif
endif

ifeq ($(SIGN),RSAPSS2048)
  KEYGEN_OPTIONS+=--rsapss2048
  SIGN_OPTIONS+=--rsapss2048
  SIGN_ALG=RSAPSS2048
  WOLFCRYPT_OBJS+= $(RSA_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_RSAPSS2048" $(RSA_EXTRA_CFLAGS)
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    ifneq ($(SPMATH),1)
      STACK_USAGE=5008
    else
      STACK_USAGE=4096
    endif
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=35952
      else
        STACK_USAGE=17568
      endif
    endif
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 512; echo $$?),0)
    IMAGE_HEADER_SIZE=512
  endif
endif

ifeq ($(SIGN),RSAPSS3072)
  KEYGEN_OPTIONS+=--rsapss3072
  SIGN_OPTIONS+=--rsapss3072
  SIGN_ALG=RSAPSS3072
  WOLFCRYPT_OBJS+= $(RSA_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_RSAPSS3072" $(RSA_EXTRA_CFLAGS)
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    ifneq ($(SPMATH),1)
      STACK_USAGE=5008
    else
      STACK_USAGE=4364
    endif
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=52592
      else
        STACK_USAGE=12288
      endif
    endif
  endif
  ifneq ($(HASH),SHA256)
    ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 1024; echo $$?),0)
      IMAGE_HEADER_SIZE=1024
    endif
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 512; echo $$?),0)
    IMAGE_HEADER_SIZE=512
  endif
endif

ifeq ($(SIGN),RSAPSS4096)
  KEYGEN_OPTIONS+=--rsapss4096
  SIGN_OPTIONS+=--rsapss4096
  SIGN_ALG=RSAPSS4096
  WOLFCRYPT_OBJS+= $(RSA_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_RSAPSS4096" $(RSA_EXTRA_CFLAGS)
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    ifneq ($(SPMATH),1)
      STACK_USAGE=5888
    else
      STACK_USAGE=5768
    endif
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=69232
      else
        STACK_USAGE=18064
      endif
    endif
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 1024; echo $$?),0)
    IMAGE_HEADER_SIZE=1024
  endif
endif

ifneq ($(findstring RSA2048,$(SIGN)),)
  KEYGEN_OPTIONS+=--rsa2048
  ifeq ($(SIGN),RSA2048ENC)
    SIGN_OPTIONS+=--rsa2048enc
  else
    SIGN_OPTIONS+=--rsa2048
  endif
  SIGN_ALG=RSA2048 # helps keystore.c check
  WOLFCRYPT_OBJS+= $(RSA_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_RSA2048" $(RSA_EXTRA_CFLAGS)
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    ifneq ($(SPMATH),1)
      STACK_USAGE=5008
    else
      STACK_USAGE=4096
    endif
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=35952
      else
        STACK_USAGE=17568
      endif
    endif
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 512; echo $$?),0)
    IMAGE_HEADER_SIZE=512
  endif
endif

ifneq ($(findstring RSA3072,$(SIGN)),)
  KEYGEN_OPTIONS+=--rsa3072
  ifeq ($(SIGN),RSA3072ENC)
    SIGN_OPTIONS+=--rsa3072enc
  else
    SIGN_OPTIONS+=--rsa3072
  endif
  SIGN_ALG=RSA3072 # helps keystore.c check
  WOLFCRYPT_OBJS+= $(RSA_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_RSA3072" $(RSA_EXTRA_CFLAGS)
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    ifneq ($(SPMATH),1)
      STACK_USAGE=5008
    else
      STACK_USAGE=4364
    endif
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=52592
      else
        STACK_USAGE=12288
      endif
    endif
  endif
  ifneq ($(HASH),SHA256)
    ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 1024; echo $$?),0)
      IMAGE_HEADER_SIZE=1024
    endif
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 512; echo $$?),0)
    IMAGE_HEADER_SIZE=512
  endif
endif

ifneq ($(findstring RSA4096,$(SIGN)),)
  SIGN:=RSA4096
  KEYGEN_OPTIONS+=--rsa4096
  ifeq ($(SIGN),RSA4096ENC)
    SIGN_OPTIONS+=--rsa4096enc
  else
    SIGN_OPTIONS+=--rsa4096
  endif
  SIGN_ALG=RSA4096 # helps keystore.c check
  WOLFCRYPT_OBJS+= $(RSA_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_RSA4096" $(RSA_EXTRA_CFLAGS)
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    ifneq ($(SPMATH),1)
      STACK_USAGE=5888
    else
      STACK_USAGE=5768
    endif
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=69232
      else
        STACK_USAGE=18064
      endif
    endif
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 1024; echo $$?),0)
    IMAGE_HEADER_SIZE=1024
  endif
endif

ifeq ($(SIGN),LMS)
  # For LMS the signature size is a function of the LMS parameters.
  # All five of these parms must be set in the LMS .config file:
  #   LMS_LEVELS, LMS_HEIGHT, LMS_WINTERNITZ, IMAGE_SIGNATURE_SIZE,
  #   IMAGE_HEADER_SIZE

  ifndef LMS_LEVELS
    $(error LMS_LEVELS not set)
  endif

  ifndef LMS_HEIGHT
    $(error LMS_HEIGHT not set)
  endif

  ifndef LMS_WINTERNITZ
    $(error LMS_WINTERNITZ not set)
  endif

  ifndef IMAGE_SIGNATURE_SIZE
    $(error IMAGE_SIGNATURE_SIZE not set)
  endif

  ifndef IMAGE_HEADER_SIZE
    $(error IMAGE_HEADER_SIZE not set)
  endif
endif

ifeq ($(SIGN),LMS)
  KEYGEN_OPTIONS+=--lms
  SIGN_OPTIONS+=--lms
  WOLFCRYPT_OBJS+= $(LMS_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_LMS" $(LMS_EXTRA)
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    $(error WOLFBOOT_SMALL_STACK with LMS not supported)
  else
    STACK_USAGE=1320
  endif
endif

ifeq ($(SIGN),XMSS)
  ifndef XMSS_PARAMS
    $(error XMSS_PARAMS not set)
  endif

  ifndef IMAGE_SIGNATURE_SIZE
    $(error IMAGE_SIGNATURE_SIZE not set)
  endif

  ifndef IMAGE_HEADER_SIZE
    $(error IMAGE_HEADER_SIZE not set)
  endif
endif

ifeq ($(SIGN),XMSS)
  # Use wc_xmss implementation.
  KEYGEN_OPTIONS+=--xmss
  SIGN_OPTIONS+=--xmss
  WOLFCRYPT_OBJS+=$(XMSS_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_XMSS"
  CFLAGS+=$(XMSS_EXTRA)
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    $(error WOLFBOOT_SMALL_STACK with XMSS not supported)
  else
    STACK_USAGE=9352
  endif
endif

ifeq ($(SIGN),ML_DSA)
  # Use wolfcrypt ML-DSA implementation.
  KEYGEN_OPTIONS+=--ml_dsa
  SIGN_OPTIONS+=--ml_dsa
  WOLFCRYPT_OBJS+= $(ML_DSA_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_ML_DSA" $(ML_DSA_EXTRA)
  ifneq ($(HASH),SHA3)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha3.o
  endif

  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    $(error WOLFBOOT_SMALL_STACK with ML-DSA not supported yet)
  else
    STACK_USAGE=25000
  endif
endif

# SM2 is a 256-bit curve, so the sizes follow ECC256. SM2's Z digest is
# SM3, so SM3 is compiled in even when the image hash is something else.
ifeq ($(SIGN),SM2)
  ifneq ($(filter 1,$(WOLFBOOT_TPM_VERIFY) $(WOLFBOOT_TPM_SEAL)),)
    $(error SIGN=SM2 is not supported with WOLFBOOT_TPM_VERIFY or WOLFBOOT_TPM_SEAL)
  endif
  KEYGEN_OPTIONS+=--sm2
  SIGN_OPTIONS+=--sm2
  WOLFSM_SHIM_NEEDED=1
  WOLFCRYPT_OBJS+= $(SM_OBJS)
  WOLFCRYPT_OBJS+=$(ECC_OBJS)
  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  WOLFCRYPT_OBJS+=$(SM2_SP_OBJS)
  CFLAGS+=-D"WOLFBOOT_SIGN_SM2"
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    # The xmalloc pools cover the SP SM2 verifier only; the generic
    # (FAST_MATH / SP_MATH_ALL) path allocates ECC points on the heap.
    ifneq ($(SPMATH),1)
      $(error WOLFBOOT_SMALL_STACK with SIGN=SM2 requires SPMATH=1)
    endif
       STACK_USAGE=4096
  else
    ifeq ($(WOLFTPM),1)
      STACK_USAGE=$(STACK_USAGE_WOLFTPM)
    else
      ifneq ($(SPMATH),1)
        STACK_USAGE=5264
      else
        STACK_USAGE=7632
      endif
    endif
  endif
  ifeq ($(shell test $(IMAGE_HEADER_SIZE) -lt 256; echo $$?),0)
    IMAGE_HEADER_SIZE=256
  endif
endif

ifneq ($(SIGN_SECONDARY),)
  # SM2 is primary-only: there is no secondary SM2 verifier in the bootloader
  # and the shared signature-size constant cannot mix SM2 with a western
  # secondary. Reject the combination at configuration time.
  ifeq ($(SIGN),SM2)
    $(error SIGN=SM2 does not support a secondary signature (SIGN_SECONDARY); SM2 is primary-only)
  endif
  ifeq ($(SIGN_SECONDARY),SM2)
    $(error SIGN_SECONDARY=SM2 is not supported; SM2 is primary-only)
  endif
  LOWERCASE_SECONDARY=$(shell echo $(SIGN_SECONDARY) | tr '[:upper:]' '[:lower:]')
  SECONDARY_KEYGEN_OPTIONS=--$(LOWERCASE_SECONDARY)
  SECONDARY_SIGN_OPTIONS=--$(LOWERCASE_SECONDARY)
  CFLAGS+=-DSIGN_HYBRID
  CFLAGS+=-DWOLFBOOT_SIGN_SECONDARY_$(SIGN_SECONDARY)
  ifeq ($(SIGN_SECONDARY),RSA2048)
    WOLFCRYPT_OBJS+=$(RSA_OBJS)
    WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),RSA3072)
    WOLFCRYPT_OBJS+=$(RSA_OBJS)
    WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),RSA4096)
    WOLFCRYPT_OBJS+=$(RSA_OBJS)
    WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),RSAPSS2048)
    WOLFCRYPT_OBJS+=$(RSA_OBJS)
    WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),RSAPSS3072)
    WOLFCRYPT_OBJS+=$(RSA_OBJS)
    WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),RSAPSS4096)
    WOLFCRYPT_OBJS+=$(RSA_OBJS)
    WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),ECC256)
    WOLFCRYPT_OBJS+=$(ECC_OBJS)
    WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),ECC384)
    WOLFCRYPT_OBJS+=$(ECC_OBJS)
    WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),ECC521)
    WOLFCRYPT_OBJS+=$(ECC_OBJS)
    WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),ED25519)
    WOLFCRYPT_OBJS+=$(ED25519_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),ED448)
    WOLFCRYPT_OBJS+=$(ED448_OBJS)
  endif
  ifeq ($(SIGN_SECONDARY),LMS)
    WOLFCRYPT_OBJS+=$(LMS_OBJS)
    CFLAGS+=$(LMS_EXTRA)
  endif
  ifeq ($(SIGN_SECONDARY),XMSS)
    WOLFCRYPT_OBJS+= $(XMSS_OBJS)
    CFLAGS+=$(XMSS_EXTRA)
  endif
  ifeq ($(SIGN_SECONDARY),ML_DSA)
    WOLFCRYPT_OBJS+= $(ML_DSA_OBJS)
    ifneq ($(HASH),SHA3)
      WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha3.o
    endif
    CFLAGS+=$(ML_DSA_EXTRA)
  endif

  # The two signatures are verified in sequence, so the ceiling is the deeper
  # of the two paths. STACK_USAGE above describes the primary only, which
  # under-reports whenever a hash-based primary is paired with ECC or RSA.
  # These are the worst case for the family rather than for the exact size.
  ifneq ($(filter $(SIGN_SECONDARY),ECC256 ED25519 ED448),)
    STACK_USAGE_SECONDARY=7632
  endif
  ifneq ($(filter $(SIGN_SECONDARY),ECC384 ECC521),)
    STACK_USAGE_SECONDARY=11256
  endif
  ifneq ($(filter $(SIGN_SECONDARY),RSA2048 RSA3072 RSA4096 RSAPSS2048 RSAPSS3072 RSAPSS4096),)
    ifneq ($(SPMATH),1)
      STACK_USAGE_SECONDARY=69232
    else
      STACK_USAGE_SECONDARY=18064
    endif
  endif
  ifeq ($(SIGN_SECONDARY),LMS)
    STACK_USAGE_SECONDARY=1320
  endif
  ifeq ($(SIGN_SECONDARY),XMSS)
    STACK_USAGE_SECONDARY=9352
  endif
  ifeq ($(SIGN_SECONDARY),ML_DSA)
    STACK_USAGE_SECONDARY=25000
  endif
  ifneq ($(STACK_USAGE_SECONDARY),)
    ifeq ($(shell test $(STACK_USAGE_SECONDARY) -gt $(STACK_USAGE); echo $$?),0)
      STACK_USAGE=$(STACK_USAGE_SECONDARY)
    endif
  endif
endif


ifeq ($(RAM_CODE),1)
  CFLAGS+= -D"RAM_CODE"
endif

ifeq ($(FLAGS_HOME),1)
  CFLAGS+=-D"FLAGS_HOME=1"
endif
ifeq ($(PARTITION_FLAGS_HOME),1)
  CFLAGS+=-D"PARTITION_FLAGS_HOME=1"
endif
ifeq ($(EXT_FLAGS_INVERT),1)
  CFLAGS+=-D"WOLFBOOT_EXT_FLAGS_INVERT=1"
endif

ifeq ($(FLAGS_INVERT),1)
  CFLAGS+=-D"WOLFBOOT_FLAGS_INVERT=1"
  FILL_BYTE?=0x00
else
  FILL_BYTE?=0xFF
endif
CFLAGS+=-D"FILL_BYTE=$(FILL_BYTE)"


ifeq ($(DUALBANK_SWAP),1)
  CFLAGS+=-D"DUALBANK_SWAP=1"
endif

ifeq ($(SPI_FLASH),1)
  EXT_FLASH=1
  CFLAGS+=-D"SPI_FLASH=1"
  OBJS+= src/spi_flash.o
  ifeq ($(ARCH),RENESAS_RX)
    WOLFCRYPT_OBJS+=hal/spi/spi_drv_renesas_rx.o
  else
    WOLFCRYPT_OBJS+=hal/spi/spi_drv_$(SPI_TARGET).o
  endif
endif

ifeq ($(OCTOSPI_FLASH),1)
  EXT_FLASH=1
  QSPI_FLASH=1
  CFLAGS+=-D"OCTOSPI_FLASH=1"
endif

ifeq ($(QSPI_FLASH),1)
  EXT_FLASH=1
  CFLAGS+=-D"QSPI_FLASH=1"
  OBJS+= src/qspi_flash.o
  ifeq ($(ARCH),RENESAS_RX)
    WOLFCRYPT_OBJS+=hal/spi/spi_drv_renesas_rx.o
  else
    WOLFCRYPT_OBJS+=hal/spi/spi_drv_$(SPI_TARGET).o
  endif
endif

# SD Card support (Cadence SDHCI controller)
ifeq ($(DISK_SDCARD),1)
  CFLAGS+=-D"DISK_SDCARD=1"
endif

# eMMC support (Cadence SDHCI controller)
ifeq ($(DISK_EMMC),1)
  CFLAGS+=-D"DISK_EMMC=1"
endif

# Add the SD/eMMC block driver if SD card or eMMC is enabled (only once).
# DISK_DRIVER picks one: Cadence SDHCI (src/sdhci.c, default), Freescale eSDHC
# (hal/nxp_esdhc.o) or i.MX uSDHC (hal/imx95_a55.c), set by the target's arch.mk.
# Exactly one may link: they all define the disk_* entry points.
DISK_DRIVER?=cadence
ifneq ($(filter 1,$(DISK_SDCARD) $(DISK_EMMC)),)
  ifeq ($(DISK_DRIVER),cadence)
    OBJS+= src/sdhci.o
  endif
endif

# Dual-boot (two fixed slots, no swap): an image that was booted on probation
# and never confirmed is dropped in favour of the other slot even when that
# slot holds a lower version. Anti-rollback still applies to confirmed images.
ifeq ($(DUALBOOT_ROLLBACK_UNCONFIRMED),1)
  CFLAGS+=-D"WOLFBOOT_DUALBOOT_ROLLBACK_UNCONFIRMED"
endif

# Optional boot confirmation and rollback for disk boot (src/update_disk.c).
# wolfBoot marks the slot it boots as TESTING in the last sector of that raw
# partition; the OS clears it to SUCCESS once it is up. A slot still marked
# TESTING on the next boot did not come up and is failed over. Off by default,
# so every existing disk target keeps its stateless select-verify-boot
# behaviour. Raw partitions only: a DISK_FS slot has no partition tail to use.
DISK_BOOT_CONFIRM ?= 0
ifeq ($(DISK_BOOT_CONFIRM),1)
  ifeq ($(WOLFBOOT_TARGET_BUILD),1)
    ifeq (,$(findstring WOLFBOOT_UPDATE_DISK,$(CFLAGS)))
      $(error DISK_BOOT_CONFIRM requires a disk-boot target (DISK_SDCARD=1, DISK_EMMC=1, or an x86 FSP/AHCI target))
    endif
  endif
  CFLAGS+=-D"DISK_BOOT_CONFIRM=1"
endif

# Optional golden slot for disk boot (src/update_disk.c): tried once after the
# A/B attempts are spent, never written, exempt from anti-rollback. The
# partition is BOOT_PART_GOLDEN (default 2), or BOOT_LABEL_GOLDEN / BOOT_FILE_GOLDEN
# like the A/B slots.
DISK_GOLDEN_SLOT ?= 0
ifeq ($(DISK_GOLDEN_SLOT),1)
  ifeq ($(WOLFBOOT_TARGET_BUILD),1)
    ifeq (,$(findstring WOLFBOOT_UPDATE_DISK,$(CFLAGS)))
      $(error DISK_GOLDEN_SLOT requires a disk-boot target (DISK_SDCARD=1, DISK_EMMC=1, or an x86 FSP/AHCI target))
    endif
  endif
  CFLAGS+=-D"DISK_GOLDEN_SLOT=1"
endif

# Optional read-only filesystem support for disk boot (src/update_disk.c),
# so a boot slot can name a file instead of requiring the signed image at
# raw offset 0 of a partition. DISK_FS = fat32 | ext4 | both. Leaving it
# unset keeps raw partition access completely unchanged.
#
# The WOLFBOOT_UPDATE_DISK test works because arch.mk is included before
# this file (see the Makefile) and every disk-capable arch block puts that
# define into CFLAGS. Gating here rather than in arch.mk keeps the knob in
# one place instead of four.
DISK_FS ?=
ifneq ($(DISK_FS),)
  ifeq (,$(filter fat32 ext4 both,$(DISK_FS)))
    $(error DISK_FS must be one of: fat32, ext4, both)
  endif
  ifeq ($(WOLFBOOT_TARGET_BUILD),1)
    ifeq (,$(findstring WOLFBOOT_UPDATE_DISK,$(CFLAGS)))
      $(error DISK_FS requires a disk-boot target (DISK_SDCARD=1, DISK_EMMC=1, or an x86 FSP/AHCI target))
    endif
  endif
  CFLAGS+=-D"WOLFBOOT_DISK_FS=1"
  OBJS+= src/disk_fs.o
  ifneq (,$(filter fat32 both,$(DISK_FS)))
    CFLAGS+=-D"WOLFBOOT_FAT32=1"
    OBJS+= src/fat32.o
  endif
  ifneq (,$(filter ext4 both,$(DISK_FS)))
    CFLAGS+=-D"WOLFBOOT_EXT4=1"
    OBJS+= src/ext4.o
  endif
  ifneq ($(WOLFBOOT_FS_CACHE_SIZE),)
    CFLAGS+=-D"WOLFBOOT_FS_CACHE_SIZE=$(WOLFBOOT_FS_CACHE_SIZE)"
  endif
  ifneq ($(DEBUG_FS),)
    CFLAGS+=-D"DEBUG_FS=$(DEBUG_FS)"
  endif
endif

ifeq ($(UART_FLASH),1)
  EXT_FLASH=1
endif

ifeq ($(ENCRYPT),1)
  CFLAGS+=-D"EXT_ENCRYPTED=1"
  ifeq ($(ENCRYPT_PKCS11),1)
    CFLAGS+=-DENCRYPT_PKCS11 -D'ENCRYPT_PKCS11_PIN=$(ENCRYPT_PKCS11_PIN)'
    ifeq ($(ENCRYPT_PKCS11_KEY_ID_SIZE),)
      ENCRYPT_PKCS11_KEY_ID_SIZE=4
    endif
    CFLAGS+=-DENCRYPT_PKCS11_KEY_ID_SIZE=$(ENCRYPT_PKCS11_KEY_ID_SIZE)
    ifeq ($(ENCRYPT_PKCS11_MECHANISM),)
      # No mechanism defined; assume AES-CTR
      CFLAGS+=-DENCRYPT_PKCS11_MECHANISM=0x00001086UL
      CFLAGS+=-DENCRYPT_PKCS11_BLOCK_SIZE=16
      CFLAGS+=-DENCRYPT_PKCS11_NONCE_SIZE=16
    else
      CFLAGS+=-DENCRYPT_PKCS11_MECHANISM=$(ENCRYPT_PKCS11_MECHANISM)
      CFLAGS+=-DENCRYPT_PKCS11_BLOCK_SIZE=$(ENCRYPT_PKCS11_BLOCK_SIZE)
      CFLAGS+=-DENCRYPT_PKCS11_NONCE_SIZE=$(ENCRYPT_PKCS11_NONCE_SIZE)
    endif
  else
    ifeq ($(ENCRYPT_WITH_AES128),1)
      CFLAGS+=-DWOLFSSL_AES_COUNTER -DWOLFSSL_AES_DIRECT
      CFLAGS+=-DENCRYPT_WITH_AES128 -DWOLFSSL_AES_128
      WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/aes.o
    else
      ifeq ($(ENCRYPT_WITH_AES256),1)
        CFLAGS+=-DWOLFSSL_AES_COUNTER -DWOLFSSL_AES_DIRECT
        CFLAGS+=-DENCRYPT_WITH_AES256 -DWOLFSSL_AES_256
        WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/aes.o
      else
        ifeq ($(ENCRYPT_WITH_SM4),1)
          CFLAGS+=-DENCRYPT_WITH_SM4
          WOLFSM_SHIM_NEEDED=1
          WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSM)/sm4.o
        else
          ENCRYPT_WITH_CHACHA=1
          WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/chacha.o
          CFLAGS+=-DENCRYPT_WITH_CHACHA -DHAVE_CHACHA
        endif
      endif
    endif
  endif
  ifeq ($(CUSTOM_ENCRYPT_KEY),1)
    CFLAGS+=-D"CUSTOM_ENCRYPT_KEY"
  endif
endif

ifeq ($(EXT_FLASH),1)
  CFLAGS+= -D"EXT_FLASH=1" -D"PART_UPDATE_EXT=1"
  ifeq ($(NO_SWAP_EXT),)
    CFLAGS+= -D"PART_SWAP_EXT=1"
  endif
  ifeq ($(NO_XIP),1)
    CFLAGS+=-D"PART_BOOT_EXT=1"
  endif
  ifeq ($(UART_FLASH),1)
    CFLAGS+=-D"UART_FLASH=1"
    # Override to replace the default UART-flash protocol with a project
    # implementation
    UART_FLASH_PROTOCOL_SRC?=src/uart_flash.c
    OBJS+=$(patsubst %.c,%.o,$(UART_FLASH_PROTOCOL_SRC))
    ifneq ($(WOLFHAL),1)
      WOLFCRYPT_OBJS+=hal/uart/uart_drv_$(UART_TARGET).o
    endif
  endif
endif

ifeq ($(NO_XIP),1)
  CFLAGS+=-D"NO_XIP"
endif

ifeq ($(DEBUG_UART),1)
  ifeq ($(WOLFHAL),1)
    # wolfHAL provides uart_write via hal/wolfhal.c; the wolfHAL board.mk
    # pulls in the wolfHAL uart driver. Don't auto-add the legacy
    # hal/uart/uart_drv_$(TARGET).o or its symbols would collide.
    CFLAGS+=-DDEBUG_UART
  else ifeq ($(strip $(UART_TARGET)),)
  else
    UART_DRV_OBJ:=hal/uart/uart_drv_$(UART_TARGET).o
    # Test for the driver SOURCE, not the object: the object does not exist on a
    # clean tree, so testing for it meant DEBUG_UART was silently dropped on the
    # very build that was supposed to enable it.
    ifneq ($(wildcard $(UART_DRV_OBJ:.o=.c)),)
      CFLAGS+=-DDEBUG_UART
      ifneq ($(findstring $(UART_DRV_OBJ),$(OBJS)),$(UART_DRV_OBJ))
        OBJS+=$(UART_DRV_OBJ)
      endif
    endif
  endif
endif

ifneq ($(strip $(DEBUG_RTT)),)
  CFLAGS+=-DDEBUG_RTT
  CFLAGS+=-I$(DEBUG_RTT)
  CFLAGS+=-DPRINTF_ENABLED
  OBJS+=$(DEBUG_RTT)/RTT/SEGGER_RTT.o
endif

# Flash erase/write/read test at WOLFBOOT_PARTITION_UPDATE_ADDRESS.
ifeq ($(TEST_FLASH),1)
  CFLAGS+=-DTEST_FLASH
endif
ifeq ($(NO_QNX),1)
  CFLAGS+=-D"NO_QNX"
endif
ifeq ($(SKIP_GIC_INIT),1)
  CFLAGS+=-D"SKIP_GIC_INIT"
endif

# Boot Exception Level (mutually exclusive)
ifeq ($(BOOT_EL1),1)
  ifeq ($(BOOT_EL2),1)
    $(error BOOT_EL1 and BOOT_EL2 are mutually exclusive. Choose one.)
  endif
  CFLAGS+=-D"BOOT_EL1"
endif

ifeq ($(BOOT_EL2),1)
  CFLAGS+=-D"BOOT_EL2"
endif

ifeq ($(BOOT_BENCHMARK),1)
  CFLAGS+=-D"BOOT_BENCHMARK"
endif

# WATCHDOG=1 lets the HAL manage a hardware watchdog: wolfBoot services it
# from its hash, decompression, flash and disk loops via
# wolfBoot_watchdog_feed() and settles it in hal_prepare_boot(). The older
# targets enable it with -DWATCHDOG in CFLAGS_EXTRA, which keeps working and
# counts here too. The sub-options reach the compiler only when the watchdog
# is on, and only the HALs that know them read them.
ifeq ($(WATCHDOG),1)
  WATCHDOG_ON:=1
else ifneq ($(filter -DWATCHDOG -DWATCHDOG=1,$(subst ",,$(CFLAGS_EXTRA))),)
  WATCHDOG_ON:=1
else
  WATCHDOG_ON:=0
endif

ifeq ($(WATCHDOG_ON),1)
  ifeq ($(WATCHDOG),1)
    CFLAGS+=-D"WATCHDOG"
  endif
  ifneq ($(WATCHDOG_TIMEOUT_MS),)
    CFLAGS+=-DWATCHDOG_TIMEOUT_MS=$(WATCHDOG_TIMEOUT_MS)
  endif
  ifneq ($(WATCHDOG_BASE),)
    CFLAGS+=-DWATCHDOG_BASE=$(WATCHDOG_BASE)
  endif
  ifneq ($(WATCHDOG_CLK_HZ),)
    CFLAGS+=-DWATCHDOG_CLK_HZ=$(WATCHDOG_CLK_HZ)
  endif
  ifeq ($(WATCHDOG_HANDOFF),1)
    CFLAGS+=-D"WATCHDOG_HANDOFF"
  endif
else ifeq ($(WATCHDOG_HANDOFF),1)
  $(error WATCHDOG_HANDOFF requires WATCHDOG=1)
endif

ifeq ($(KEY_REVOCATION),1)
  CFLAGS+= -D"WOLFBOOT_KEY_REVOCATION"
endif

ifeq ($(SECURITY_VERSION),1)
  CFLAGS+= -D"WOLFBOOT_SECURITY_VERSION"
endif

# Key revocation and security version storage in TPM NV bit-field indices
ifeq ($(WOLFBOOT_TPM_POLICY_NV),1)
  ifeq ($(filter 1,$(KEY_REVOCATION) $(SECURITY_VERSION)),)
    $(error WOLFBOOT_TPM_POLICY_NV=1 needs KEY_REVOCATION=1 or SECURITY_VERSION=1)
  endif
  ifneq ($(WOLFTPM),1)
    $(error WOLFBOOT_TPM_POLICY_NV=1 needs WOLFTPM=1)
  endif
  ifeq ($(TARGET),zynq)
    $(error WOLFBOOT_TPM_POLICY_NV=1 is not supported on zynq, which keeps the policy in user eFuses)
  endif
  CFLAGS+= -D"WOLFBOOT_TPM_POLICY_NV"
  OBJS+=./src/tpm_policy_nv.o
endif

ifeq ($(ALLOW_DOWNGRADE),1)
  $(warning ALLOW_DOWNGRADE=1 disables anti-rollback enforcement; signed older firmware images can replace newer ones)
  CFLAGS+= -D"ALLOW_DOWNGRADE"
endif

# Raw (non-FIT) device tree authentication (see docs/Signing.md '--dts'). A
# device tree bound to the image via HDR_DEVICE_TREE_DIGEST is always verified;
# WOLFBOOT_REQUIRE_SIGNED_DTB additionally makes a missing digest a hard failure
# (fail-closed) instead of a warning, once every raw-DTB payload is signed with
# 'sign --dts'.
ifeq ($(WOLFBOOT_REQUIRE_SIGNED_DTB),1)
  $(warning WOLFBOOT_REQUIRE_SIGNED_DTB=1 makes wolfBoot panic on a raw device tree that carries no authenticated HDR_DEVICE_TREE_DIGEST; sign every raw DTB payload with 'sign --dts' first or the target will not boot)
  CFLAGS+= -D"WOLFBOOT_REQUIRE_SIGNED_DTB"
endif

ifeq ($(WOLFBOOT_SKIP_BOOT_VERIFY),1)
  ifeq ($(WOLFBOOT_SECURE_APP),1)
    $(error WOLFBOOT_SKIP_BOOT_VERIFY=1 is incompatible with the authenticated secure-app handoff)
  endif
  ifneq ($(WOLFBOOT_SELF_HEADER),1)
    $(error WOLFBOOT_SKIP_BOOT_VERIFY=1 requires WOLFBOOT_SELF_HEADER=1)
  endif
  ifneq ($(SELF_UPDATE_MONOLITHIC),1)
    $(error WOLFBOOT_SKIP_BOOT_VERIFY=1 requires WOLFBOOT_SELF_UPDATE_MONOLITHIC (set SELF_UPDATE_MONOLITHIC=1))
  endif
  $(warning WOLFBOOT_SKIP_BOOT_VERIFY=1 disables ALL boot-time firmware signature and integrity verification; only safe when an external verifier authenticates the full monolithic payload before boot. Do not use in production.)
  CFLAGS+=-D"WOLFBOOT_SKIP_BOOT_VERIFY"
endif

ifeq ($(NVM_FLASH_WRITEONCE),1)
  CFLAGS+= -D"NVM_FLASH_WRITEONCE"
endif

ifeq ($(NVM_FLASH_JOURNAL),1)
  CFLAGS+= -D"NVM_FLASH_JOURNAL"
endif

ifeq ($(NVM_FLASH_JOURNAL_DUAL),1)
  CFLAGS+= -D"NVM_FLASH_JOURNAL_DUAL"
endif

ifeq ($(NVM_FLASH_ECC),1)
  CFLAGS+= -D"NVM_FLASH_ECC"
endif

ifneq ($(FLASH_WRITE_UNIT),)
  CFLAGS+= -D"WOLFBOOT_FLASH_WRITE_UNIT=$(FLASH_WRITE_UNIT)"
endif

ifneq ($(FLASH_ERASE_UNIT),)
  CFLAGS+= -D"WOLFBOOT_FLASH_ERASE_UNIT=$(FLASH_ERASE_UNIT)"
endif

ifeq ($(CUSTOM_PARTITION_TRAILER),1)
  CFLAGS+= -D"CUSTOM_PARTITION_TRAILER"
endif

# COMPRESSED_UPDATE=1 inflates a compressed UPDATE partition into BOOT, which
# is then executed in place. There is no swap and no backup of the outgoing
# image, so it builds on DISABLE_BACKUP, and the inflater is mandatory. Both
# are set here because their own blocks below have already run by the time
# the COMPRESSED_UPDATE block is reached.
COMPRESSED_UPDATE?=0
ifeq ($(COMPRESSED_UPDATE),1)
  DISABLE_BACKUP=1
  GZIP=1
endif

ifeq ($(DISABLE_BACKUP),1)
  # Not said for COMPRESSED_UPDATE: that installer only reads the UPDATE
  # partition, so an interrupted install restarts from an intact source.
  ifneq ($(COMPRESSED_UPDATE),1)
    $(warning DISABLE_BACKUP=1 disables power-fail-safe updates; losing power during an update can leave BOOT partially written and unrecoverable)
  endif
  CFLAGS+= -D"DISABLE_BACKUP"
  WOLFBOOT_PARTITION_SWAP_ADDRESS?=0
endif

DEBUG_SYMBOLS?=0
ifeq ($(DEBUG),1)
  CFLAGS+=-O0 -D"DEBUG"
  DEBUG_SYMBOLS=1
else
  ifeq ($(OPTIMIZATION_LEVEL),)
    CFLAGS+=-Os
  else
    CFLAGS+=-O$(OPTIMIZATION_LEVEL)
  endif
endif

# allow elf inclusion of debug symbols even with optimizations enabled
# make DEBUG_SYMBOLS=1
ifeq ($(DEBUG_SYMBOLS),1)
  CFLAGS+=-g -DDEBUG_SYMBOLS
  ifeq ($(USE_GCC),1)
    CFLAGS+=-ggdb3
  else ifneq ($(ARCH),AURIX)
    ifneq ($(TARGET),ti_am64x_r5)
      ifneq ($(USE_CLANG),1)
        # -gstabs was removed in GCC 12; -gdwarf-4 works on old and new GCC
        CFLAGS+=-gdwarf-4
      endif
    endif
  endif
endif


Q?=@
ifeq ($(V),1)
  Q=
endif

ifeq ($(NO_MPU),1)
  CFLAGS+=-D"WOLFBOOT_NO_MPU"
endif

ifeq ($(VTOR),0)
  CFLAGS+=-D"NO_VTOR"
endif

# PKA=1 (ECDSA verify) and STM32_HASH=1 (image hash) run on the STM32H5/U5
# peripherals through wolfCrypt's register-level port, which needs only the
# CMSIS device header from an STM32Cube tree. wolfBoot only, not the test-app.
# The STM32C5 PKA cannot verify, so only STM32_HASH=1 applies there.
ifeq ($(WOLFBOOT_TARGET_BUILD),1)
  ifneq ($(filter stm32h5 stm32u5 stm32c5,$(TARGET)),)
    STM32_HW_PKA:=$(if $(filter stm32c5,$(TARGET)),0,$(PKA))
    ifneq ($(filter 1,$(STM32_HW_PKA) $(STM32_HASH)),)
      STM32_CMSIS_CORE=$(STM32CUBE_FW)/Drivers/CMSIS/Include
      ifeq ($(TARGET),stm32c5)
        STM32CUBE_FW=$(STM32CUBE_C5)
        STM32_CMSIS_DEVICE=$(STM32CUBE_FW)/stm32c5xx_dfp/Include
        STM32_CMSIS_CORE=$(STM32CUBE_FW)/arch/cmsis/CMSIS/Core/Include
        STM32_DEVICE?=STM32C5A3xx
        STM32_FAMILY=WOLFSSL_STM32C5
      else ifeq ($(TARGET),stm32h5)
        STM32CUBE_H5?=$(shell ls -d $(HOME)/STM32Cube/Repository/STM32Cube_FW_H5_V* 2>/dev/null | sort -V | tail -n 1)
        STM32CUBE_FW=$(STM32CUBE_H5)
        STM32_CMSIS_DEVICE=$(STM32CUBE_FW)/Drivers/CMSIS/Device/ST/STM32H5xx/Include
        ifeq ($(STM32H5_BOARD),h573i_dk)
          STM32_DEVICE?=STM32H573xx
        else
          STM32_DEVICE?=STM32H563xx
        endif
        STM32_FAMILY=WOLFSSL_STM32H5
      else
        STM32CUBE_U5?=$(shell ls -d $(HOME)/STM32Cube/Repository/STM32Cube_FW_U5_V* 2>/dev/null | sort -V | tail -n 1)
        STM32CUBE_FW=$(STM32CUBE_U5)
        STM32_CMSIS_DEVICE=$(STM32CUBE_FW)/Drivers/CMSIS/Device/ST/STM32U5xx/Include
        STM32_DEVICE?=STM32U585xx
        STM32_FAMILY=WOLFSSL_STM32U5
      endif
      ifeq ($(wildcard $(STM32_CMSIS_DEVICE)),)
        $(error PKA=1/STM32_HASH=1 need the STM32Cube CMSIS headers: set STM32CUBE_H5, STM32CUBE_U5 or STM32CUBE_C5)
      endif
      OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/port/st/stm32.o
      STM32_PORT_CFLAGS:=-DWOLFSSL_STM32_BARE -D$(STM32_FAMILY) -D$(STM32_DEVICE) \
          -DNO_STM32_RNG -DNO_STM32_CRYPTO -DNO_STM32_HMAC \
          -I$(STM32_CMSIS_DEVICE) -I$(STM32_CMSIS_CORE)
      ifeq ($(STM32_HW_PKA),1)
        STM32_PORT_CFLAGS+=-DWOLFSSL_STM32_PKA
        # PKA init needs the RNG kernel clock, which hal_init starts
        CFLAGS+=-DSTM32_PKA_HSI48
      endif
      ifeq ($(STM32_HASH),1)
        ifneq ($(filter 1,$(WOLFTPM) $(SPI_FLASH) $(QSPI_FLASH) $(OCTOSPI_FLASH) \
            $(WOLFCRYPT_TZ_PSA) $(WOLFCRYPT_TZ_WOLFHSM)),)
          $(error STM32_HASH=1 is not supported with WOLFTPM, SPI/QSPI/OCTOSPI flash, WOLFCRYPT_TZ_PSA or WOLFCRYPT_TZ_WOLFHSM)
        endif
        # The hash context layout changes, so every object sees the port;
        # the register-level HAL objects hide it again.
        STM32_HASH_BLOCK_SIZE?=4096
        CFLAGS+=$(STM32_PORT_CFLAGS) -DWOLFBOOT_SHA_BLOCK_SIZE=$(STM32_HASH_BLOCK_SIZE)
        hal/%.o src/flash_otp_keystore.o: CFLAGS+=-include hal/stm32_hwcrypto.h
      else
        # The PKA leaves the public wolfCrypt types unchanged, so only
        # wolfCrypt itself needs the port.
        $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/%.o: CFLAGS+=$(STM32_PORT_CFLAGS) -DNO_STM32_HASH
      endif
    endif
  endif
endif

ifeq ($(PKA),1)
  OBJS += $(PKA_EXTRA_OBJS)
  CFLAGS+=$(PKA_EXTRA_CFLAGS)
endif

ifneq ($(WOLFBOOT_VERSION),0)
  ifneq ($(WOLFBOOT_VERSION),)
    CFLAGS+=-DWOLFBOOT_VERSION=$(WOLFBOOT_VERSION)
  endif
endif

ifeq ($(DELTA_UPDATES),1)
  OBJS += src/delta.o
  CFLAGS+=-DDELTA_UPDATES
  ifneq ($(DELTA_BLOCK_SIZE),)
    CFLAGS+=-DDELTA_BLOCK_SIZE=$(DELTA_BLOCK_SIZE)
  endif
endif

# GZIP=1 enables native gzip decompression of FIT subimages
# (RFC 1951 + RFC 1952). Enabled by default in FIT-using example configs.
GZIP ?= 0
GZIP_SMALL ?= 0
ifeq ($(GZIP),1)
  OBJS += src/gzip.o
  CFLAGS+=-DWOLFBOOT_GZIP
  # GZIP_SMALL=1 selects the bit-serial Huffman decoder in src/gzip.c: a
  # few KB less code and no static tables, at a fraction of the default
  # table-driven decoder's rate.
  ifeq ($(GZIP_SMALL),1)
    CFLAGS+=-DWOLFBOOT_GZIP_SMALL
  endif
endif

# COMPRESSED_UPDATE=1: the UPDATE partition holds a gzip-compressed, signed
# image and is inflated into BOOT, which keeps executing in place. The payload
# is the already-signed inner image, so BOOT stays an ordinary partition that
# the normal boot path verifies. Handled by update_flash.o, the default
# strategy object, so no arch.mk change is needed.
ifeq ($(COMPRESSED_UPDATE),1)
  CFLAGS+=-DWOLFBOOT_COMPRESSED_UPDATE -DWOLFBOOT_GZIP_SINK
  # ENCRYPT=1 composes, because it hooks the external flash read, which is
  # the same seam the installer and the image hasher pull the container
  # through.
  ifeq ($(ENCRYPT),1)
    ifneq ($(EXT_FLASH),1)
      $(error ENCRYPT=1 with COMPRESSED_UPDATE needs EXT_FLASH=1: the encryption layer hooks the external flash interface)
    endif
  endif
  # LZ77 window the image was compressed with. The decoder needs twice this
  # in RAM and refuses an image compressed with a larger one.
  WOLFBOOT_COMPRESSED_WINDOW?=16384
  ifeq ($(WOLFBOOT_COMPRESSED_WINDOW),4096)
    COMPRESSED_WINDOW_BITS=12
  else ifeq ($(WOLFBOOT_COMPRESSED_WINDOW),8192)
    COMPRESSED_WINDOW_BITS=13
  else ifeq ($(WOLFBOOT_COMPRESSED_WINDOW),16384)
    COMPRESSED_WINDOW_BITS=14
  else ifeq ($(WOLFBOOT_COMPRESSED_WINDOW),32768)
    COMPRESSED_WINDOW_BITS=15
  else
    $(error WOLFBOOT_COMPRESSED_WINDOW must be 4096, 8192, 16384 or 32768)
  endif
  CFLAGS+=-DWOLFBOOT_COMPRESSED_WINDOW_BITS=$(COMPRESSED_WINDOW_BITS)
endif

# FIT_RAMDISK=1 enables FIT ramdisk (initramfs) extraction and DTB
# /chosen/linux,initrd-{start,end} fixup. Compressed (gzip) ramdisks
# decompress through the same path when GZIP=1.
FIT_RAMDISK ?= 0
ifeq ($(FIT_RAMDISK),1)
  CFLAGS+=-DWOLFBOOT_FIT_RAMDISK
endif
# A failed ramdisk load is logged and the boot continues, which is right where
# the kernel has a root filesystem elsewhere. Set this on an initramfs-only
# image, whose ramdisk is the only root filesystem it has, to panic instead.
ifeq ($(FIT_RAMDISK_REQUIRED),1)
  ifneq ($(FIT_RAMDISK),1)
    $(error FIT_RAMDISK_REQUIRED=1 requires FIT_RAMDISK=1)
  endif
  CFLAGS+=-DWOLFBOOT_FIT_RAMDISK_REQUIRED
endif
# Destination for the (decompressed) ramdisk. 0 honors the FIT's own `load`.
#
# This and the two load addresses below are CFLAGS, not include/target.h.in
# entries: target.h is generated by three paths and only this Makefile
# substitutes them. Defaulted here and in tools/config.mk, since the host
# tools include options.mk on its own.
WOLFBOOT_LOAD_RAMDISK_ADDRESS ?= 0
ifneq ($(WOLFBOOT_LOAD_RAMDISK_ADDRESS),0)
  CFLAGS+=-DWOLFBOOT_LOAD_RAMDISK_ADDRESS=$(WOLFBOOT_LOAD_RAMDISK_ADDRESS)
endif

# Load address for the FIT kernel sub-image. 0 (the default) honors the
# FIT's own `load`. Set this when the FIT was built without `load`/`entry`
# on the kernel node; pick a region clear of WOLFBOOT_LOAD_ADDRESS and of
# the DTB/ramdisk addresses.
WOLFBOOT_LOAD_KERNEL_ADDRESS ?= 0
ifneq ($(WOLFBOOT_LOAD_KERNEL_ADDRESS),0)
  CFLAGS+=-DWOLFBOOT_LOAD_KERNEL_ADDRESS=$(WOLFBOOT_LOAD_KERNEL_ADDRESS)
endif

# FPGA_BITSTREAM=1 enables loading an "fpga" sub-image from a FIT and
# programming the PL before booting (Xilinx ZynqMP/Zynq-7000; Versal is
# stubbed pending a PLM Load-PDI path). Off by default.
FPGA_BITSTREAM ?= 0
ifeq ($(FPGA_BITSTREAM),1)
  CFLAGS+=-DWOLFBOOT_FPGA_BITSTREAM
endif
# DDR staging address for the (decompressed) FPGA bitstream. The fpga
# sub-image typically has no `load` property and is gzip-compressed, so
# it is decompressed to this address before the PL is programmed. 0 (the
# default) means "honor the FIT's own `load` property instead". Pick a
# region clear of the FIT staging area (WOLFBOOT_LOAD_ADDRESS) and the
# kernel/DTB/ramdisk load addresses. A CFLAG for the same reason as above.
WOLFBOOT_LOAD_FPGA_ADDRESS ?= 0
ifneq ($(WOLFBOOT_LOAD_FPGA_ADDRESS),0)
  CFLAGS+=-DWOLFBOOT_LOAD_FPGA_ADDRESS=$(WOLFBOOT_LOAD_FPGA_ADDRESS)
endif
# High DDR aperture (AArch64, shared table in src/boot_aarch64_start.S).
# DDR_HIGH_BASE/DDR_HIGH_SIZE add a Normal-memory window; NO_DDR_LOW=1
# drops the default low-DDR mapping. Both 512 GB aligned, plain hex with
# no UL/ULL suffix - the assembler consumes them and bounds-checks them.
DDR_HIGH_BASE ?=
DDR_HIGH_SIZE ?=
NO_DDR_LOW ?= 0
ifneq ($(DDR_HIGH_BASE),)
  ifeq ($(DDR_HIGH_SIZE),)
    $(error DDR_HIGH_BASE requires DDR_HIGH_SIZE)
  endif
  CFLAGS+=-DWOLFBOOT_DDR_HIGH_BASE=$(DDR_HIGH_BASE)
  CFLAGS+=-DWOLFBOOT_DDR_HIGH_SIZE=$(DDR_HIGH_SIZE)
else
  ifneq ($(DDR_HIGH_SIZE),)
    $(error DDR_HIGH_SIZE requires DDR_HIGH_BASE)
  endif
endif
ifeq ($(NO_DDR_LOW),1)
  ifeq ($(DDR_HIGH_BASE),)
    $(error NO_DDR_LOW requires DDR_HIGH_BASE, or no DDR is mapped at all)
  endif
  CFLAGS+=-DWOLFBOOT_NO_DDR_LOW
endif

# FPGA_NONFATAL=1 downgrades a failed PL load from fatal (panic) to a
# logged warning that continues the boot.
FPGA_NONFATAL ?= 0
ifeq ($(FPGA_NONFATAL),1)
  $(warning FPGA_NONFATAL=1 continues booting when the FPGA bitstream fails to load; the device may run without security-relevant programmable logic)
  CFLAGS+=-DWOLFBOOT_FPGA_NONFATAL
endif
# FIT_CONFIG_SELECT=1 lets the target pick a per-board FIT configuration
# at runtime (hal_fit_config_name) instead of always booting the FIT's
# `default` config - mirrors U-Boot's `bootm <addr>#conf-<board>`.
FIT_CONFIG_SELECT ?= 0
ifeq ($(FIT_CONFIG_SELECT),1)
  CFLAGS+=-DWOLFBOOT_FIT_CONFIG_SELECT
endif

ifeq ($(ARMORED),1)
  CFLAGS+=-DWOLFBOOT_ARMORED
endif

ifeq ($(WOLFBOOT_IMG_HASH_ONESHOT),1)
  CFLAGS+=-DWOLFBOOT_IMG_HASH_ONESHOT
endif

ifeq ($(WOLFBOOT_HUGE_STACK),1)
  CFLAGS+=-DWOLFBOOT_HUGE_STACK
endif

ifeq ($(WOLFCRYPT_TZ_PKCS11),1)
  ifeq ($(WOLFCRYPT_TZ_PSA),1)
    $(error WOLFCRYPT_TZ_PKCS11 and WOLFCRYPT_TZ_PSA are mutually exclusive)
  endif
  ifeq ($(WOLFCRYPT_TZ_FWTPM),1)
    $(error WOLFCRYPT_TZ_PKCS11 and WOLFCRYPT_TZ_FWTPM are mutually exclusive)
  endif
  ifeq ($(WOLFCRYPT_TZ_WOLFHSM),1)
    $(error WOLFCRYPT_TZ_PKCS11 and WOLFCRYPT_TZ_WOLFHSM are mutually exclusive)
  endif
endif

ifeq ($(WOLFCRYPT_TZ_PSA),1)
  ifeq ($(WOLFCRYPT_TZ_FWTPM),1)
    $(error WOLFCRYPT_TZ_PSA and WOLFCRYPT_TZ_FWTPM are mutually exclusive)
  endif
  ifeq ($(WOLFCRYPT_TZ_WOLFHSM),1)
    $(error WOLFCRYPT_TZ_PSA and WOLFCRYPT_TZ_WOLFHSM are mutually exclusive)
  endif
endif

ifeq ($(WOLFCRYPT_TZ_FWTPM),1)
  ifeq ($(WOLFCRYPT_TZ_WOLFHSM),1)
    $(error WOLFCRYPT_TZ_FWTPM and WOLFCRYPT_TZ_WOLFHSM are mutually exclusive)
  endif
endif

ifeq ($(WOLFBOOT_DICE_HW),1)
  ifneq ($(WOLFCRYPT_TZ_PSA),1)
    $(error WOLFBOOT_DICE_HW requires WOLFCRYPT_TZ_PSA=1)
  endif
endif

ifeq ($(WOLFBOOT_HWPUF_PROVISION),1)
  ifneq ($(HWPUF),1)
    $(error WOLFBOOT_HWPUF_PROVISION requires HWPUF=1)
  endif
  CFLAGS+=-DWOLFBOOT_HWPUF_PROVISION
endif

ifeq ($(HWPUF),1)
  ifeq ($(WOLFBOOT_UDS_UID_FALLBACK_FORTEST),1)
    $(error HWPUF=1 cannot be combined with WOLFBOOT_UDS_UID_FALLBACK_FORTEST=1: the UDS would come from the public UID instead of the PUF)
  endif
  ifneq ($(WOLFBOOT_HWPUF_PROV_ADDRESS),)
    CFLAGS+=-DWOLFBOOT_HWPUF_PROV_ADDRESS=$(WOLFBOOT_HWPUF_PROV_ADDRESS)
  endif
  ifneq ($(WOLFBOOT_KEYVAULT_ADDRESS),)
    CFLAGS+=-DWOLFBOOT_KEYVAULT_ADDRESS=$(WOLFBOOT_KEYVAULT_ADDRESS)
    CFLAGS+=-DWOLFBOOT_KEYVAULT_SIZE=$(WOLFBOOT_KEYVAULT_SIZE)
  endif
endif

ifeq ($(PKCS11_STORE_STATS),1)
  CFLAGS+=-DPKCS11_STORE_STATS
endif

ifeq ($(WOLFCRYPT_TZ_PKCS11),1)
  CFLAGS+=-DSECURE_PKCS11
  ifneq (,$(filter mcxn mcxw,$(TARGET)))
    # Fit the secure image below the key vault (MCXN) or NSC region (MCXW).
    CFLAGS+=-DWOLFSSL_AES_SMALL_TABLES
    ifeq ($(USE_GCC),1)
      ifneq ($(USE_CLANG),1)
        # Limit LTO to wolfPKCS11 and keep the TrustZone gateways separate.
        $(WOLFBOOT_LIB_WOLFPKCS11)/src/%.o: private CFLAGS+=-flto
      endif
    endif
  endif
  CFLAGS+=-DWOLFPKCS11_USER_SETTINGS
  CFLAGS+=-DWOLFSSL_PKCS11_RW_TOKENS
  CFLAGS+=-DCK_CALLABLE="__attribute__((cmse_nonsecure_entry))"
  CFLAGS+=-I$(WOLFBOOT_LIB_WOLFPKCS11)
  CFLAGS+=-DWP11_HASH_PIN_COST=3
  ifeq ($(USE_CLANG),1)
    CLANG_MULTILIB_FLAGS:=$(filter -mthumb -mlittle-endian,$(LDFLAGS)) $(filter -mcpu=%,$(CFLAGS))
    LIBS+=$(shell $(CLANG_GCC_NAME) $(CLANG_MULTILIB_FLAGS) -print-file-name=libc.a)
    LIBS+=$(shell $(CLANG_GCC_NAME) $(CLANG_MULTILIB_FLAGS) -print-libgcc-file-name)
  else
    LDFLAGS+=--specs=nano.specs
  endif
  WOLFCRYPT_OBJS+=src/store_sbrk.o
  WOLFCRYPT_OBJS+=src/pkcs11_store.o
  WOLFCRYPT_OBJS+=src/pkcs11_callable.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/pwdbased.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/hmac.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/dh.o
  ifeq ($(findstring random.o,$(WOLFCRYPT_OBJS)),)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/random.o
  endif
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFPKCS11)/src/crypto.o \
        $(WOLFBOOT_LIB_WOLFPKCS11)/src/internal.o \
        $(WOLFBOOT_LIB_WOLFPKCS11)/src/slot.o \
        $(WOLFBOOT_LIB_WOLFPKCS11)/src/wolfpkcs11.o
  STACK_USAGE=16688
  ifeq ($(ENCRYPT_WITH_AES128)$(ENCRYPT_WITH_AES256),)
      WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/aes.o
  endif
  ifeq ($(findstring RSA,$(SIGN)),)
  ifeq ($(findstring RSA,$(SIGN_SECONDARY)),)
      WOLFCRYPT_OBJS+=$(RSA_OBJS)
  endif
  endif
  ifeq ($(findstring ECC,$(SIGN)),)
  ifeq ($(findstring ECC,$(SIGN_SECONDARY)),)
      WOLFCRYPT_OBJS+=$(ECC_OBJS)
  endif
  endif
  ifeq ($(findstring ECC,$(SIGN)),)
  ifeq ($(findstring ECC,$(SIGN_SECONDARY)),)
  ifeq ($(findstring RSA,$(SIGN)),)
  ifeq ($(findstring RSA,$(SIGN_SECONDARY)),)
	  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  endif
  endif
  endif
endif

ifeq ($(WOLFCRYPT_TZ_PSA),1)
  CFLAGS+=-DWOLFCRYPT_TZ_PSA
  CFLAGS+=-DWOLFCRYPT_SECURE_MODE
  ifeq ($(WOLFBOOT_DICE_HW),1)
    CFLAGS+=-DWOLFBOOT_DICE_HW
  endif
  CFLAGS+=-DWOLFSSL_PSA_ENGINE
  CFLAGS+=-DWC_ALLOW_ECC_ZERO_HASH
  CFLAGS+=-DWOLFSSL_AES_TOUCH_LINES
  CFLAGS+=-DWOLFPSA_CUSTOM_STORE
  CFLAGS+=-DNO_DES3 -DNO_DES3_TLS_SUITES
  CFLAGS+=-I$(WOLFBOOT_LIB_WOLFCOSE)/include
  CFLAGS+=-DWOLFCOSE_LEAN -DWOLFCOSE_ENABLE_EXT_SIGN
  WOLFPSA_CFLAGS+=-I$(WOLFBOOT_LIB_WOLFPSA)
  WOLFPSA_CFLAGS+=-I$(WOLFBOOT_LIB_WOLFPSA)/wolfpsa
  ifeq ($(USE_CLANG),1)
    CLANG_MULTILIB_FLAGS:=$(filter -mthumb -mlittle-endian,$(LDFLAGS)) $(filter -mcpu=%,$(CFLAGS))
    LIBS+=$(shell $(CLANG_GCC_NAME) $(CLANG_MULTILIB_FLAGS) -print-file-name=libc.a)
    LIBS+=$(shell $(CLANG_GCC_NAME) $(CLANG_MULTILIB_FLAGS) -print-libgcc-file-name)
  else
    LDFLAGS+=--specs=nano.specs
  endif
  WOLFCRYPT_OBJS+=src/store_sbrk.o
  WOLFCRYPT_OBJS+=src/psa_store.o
  WOLFCRYPT_OBJS+=src/arm_tee_psa_veneer.o
  WOLFCRYPT_OBJS+=src/arm_tee_psa_ipc.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_cbor.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_util.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_alg.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_ecc.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_hdr.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_key.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_struct.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_recipient.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_sign1.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_sign.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_countersign.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_encrypt0.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_mac0.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_encrypt.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFCOSE)/src/wolfcose_mac.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/pwdbased.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/hmac.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/dh.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/chacha.o
  ifeq ($(findstring random.o,$(WOLFCRYPT_OBJS)),)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/random.o
  endif
  WOLFPSA_SRCS := $(filter-out $(WOLFBOOT_LIB_WOLFPSA)/src/psa_store_posix.c \
      $(WOLFBOOT_LIB_WOLFPSA)/src/psa_store_zephyr.c, \
    $(wildcard $(WOLFBOOT_LIB_WOLFPSA)/src/*.c))
  WOLFPSA_OBJS := $(patsubst %.c,%.o,$(WOLFPSA_SRCS))
  WOLFCRYPT_OBJS+=$(WOLFPSA_OBJS)
  STACK_USAGE=16688
  ifneq ($(ENCRYPT),1)
      WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/aes.o
  endif
  ifeq ($(findstring RSA,$(SIGN)),)
  ifeq ($(findstring RSA,$(SIGN_SECONDARY)),)
      WOLFCRYPT_OBJS+=$(RSA_OBJS)
  endif
  endif
  ifeq ($(findstring ECC,$(SIGN)),)
  ifeq ($(findstring ECC,$(SIGN_SECONDARY)),)
      WOLFCRYPT_OBJS+=$(ECC_OBJS)
  endif
  endif
  ifeq ($(findstring ECC,$(SIGN)),)
  ifeq ($(findstring ECC,$(SIGN_SECONDARY)),)
  ifeq ($(findstring RSA,$(SIGN)),)
  ifeq ($(findstring RSA,$(SIGN_SECONDARY)),)
	  WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  endif
  endif
  endif
endif

ifeq ($(WOLFCRYPT_TZ_FWTPM),1)
  CFLAGS+=-DWOLFBOOT_TZ_FWTPM
  # fwTPM needs the full SP Montgomery API for RSA CRT. Only SPMATH=1
  # links the accelerated ECC objects. SPMATHALL already selects full SP.
  ifeq ($(SPMATH),1)
    CFLAGS+=-DWOLFSSL_SP_MATH_ALL -DWOLFSSL_HAVE_SP_ECC
  endif
  ifneq (,$(filter 1,$(SPMATH) $(SPMATHALL)))
    CFLAGS+=-DWOLFSSL_SP_SMALL
  endif
  CFLAGS+=-DWOLFCRYPT_SECURE_MODE
  CFLAGS+=-DWOLFTPM_FWTPM
  CFLAGS+=-DFWTPM_NO_NV
  CFLAGS+=-DWC_RSA_PSS
  CFLAGS+=-DWOLFSSL_PSS_SALT_LEN_DISCOVER
  CFLAGS+=-DFWTPM_MAX_COMMAND_SIZE=4096
  # NV is disabled here; the default 16x2KB NV index slots are dead weight that
  # pushes the fwTPM context into the secure stack on the 128KB STM32H5 RAM.
  CFLAGS+=-DFWTPM_MAX_NV_INDICES=2
  CFLAGS+=-DFWTPM_MAX_NV_DATA=512
  CFLAGS+=-I$(WOLFBOOT_LIB_WOLFTPM)
  ifeq ($(USE_CLANG),1)
    CLANG_MULTILIB_FLAGS:=$(filter -mthumb -mlittle-endian,$(LDFLAGS)) $(filter -mcpu=%,$(CFLAGS))
    LIBS+=$(shell $(CLANG_GCC_NAME) $(CLANG_MULTILIB_FLAGS) -print-file-name=libc.a)
    LIBS+=$(shell $(CLANG_GCC_NAME) $(CLANG_MULTILIB_FLAGS) -print-libgcc-file-name)
  else
    LDFLAGS+=--specs=nano.specs
  endif
  WOLFCRYPT_OBJS+=src/store_sbrk.o
  WOLFCRYPT_OBJS+=src/fwtpm_callable.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/src/fwtpm/fwtpm.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/src/fwtpm/fwtpm_command.o
  ifeq ($(USE_GCC),1)
    ifneq ($(USE_CLANG),1)
      # GCC 15 misses that rc == 0 guards both the assignment and use of
      # pcrIndex in PCR_Event. Keep the warning visible in this wolfTPM file.
      $(WOLFBOOT_LIB_WOLFTPM)/src/fwtpm/fwtpm_command.o: private CFLAGS+=-Wno-error=maybe-uninitialized
    endif
  endif
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/src/fwtpm/fwtpm_crypto.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/src/fwtpm/fwtpm_nv.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_util.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_packet.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_crypto.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_param_enc.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/hmac.o
  ifneq ($(SIGN),ED25519)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha512.o
  endif
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/wc_encrypt.o
  ifeq ($(ENCRYPT_WITH_AES128)$(ENCRYPT_WITH_AES256),)
      WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/aes.o
  endif
  WOLFCRYPT_OBJS+=$(RSA_OBJS)
  ifeq ($(findstring ECC,$(SIGN)),)
  ifeq ($(findstring ECC,$(SIGN_SECONDARY)),)
      WOLFCRYPT_OBJS+=$(ECC_OBJS)
      WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  endif
  STACK_USAGE=20000
endif

ifeq ($(WOLFCRYPT_TZ_WOLFHSM),1)
  CFLAGS+=-DWOLFCRYPT_TZ_WOLFHSM
  CFLAGS+=-DWOLFCRYPT_SECURE_MODE
  CFLAGS+=-DWOLFHSM_CFG_ENABLE_SERVER
  CFLAGS+=-DWOLFHSM_CFG_COMM_DATA_LEN=1280
  CFLAGS+=-DWOLFHSM_CFG_PORT_ARMV8M_TZ_NSC
  CFLAGS+=-DWOLFHSM_CFG_NO_SYS_TIME
  CFLAGS+=-I"$(WOLFBOOT_LIB_WOLFHSM)"
  CFLAGS+=-I"$(WOLFBOOT_LIB_WOLFHSM)/port/armv8m-tz"
  ifeq ($(USE_CLANG),1)
    CLANG_MULTILIB_FLAGS:=$(filter -mthumb -mlittle-endian,$(LDFLAGS)) $(filter -mcpu=%,$(CFLAGS))
    LIBS+=$(shell $(CLANG_GCC_NAME) $(CLANG_MULTILIB_FLAGS) -print-file-name=libc.a)
    LIBS+=$(shell $(CLANG_GCC_NAME) $(CLANG_MULTILIB_FLAGS) -print-libgcc-file-name)
  else
    LDFLAGS+=--specs=nano.specs
  endif
  WOLFCRYPT_OBJS+=src/store_sbrk.o
  WOLFCRYPT_OBJS+=src/wolfhsm_callable.o
  WOLFCRYPT_OBJS+=src/wolfhsm_flash_hal.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/cryptocb.o
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/hmac.o
  ifneq ($(SIGN),ED25519)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha512.o
  endif
  ifneq ($(HASH),SHA3)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha3.o
  endif
  WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/wc_encrypt.o
  ifeq ($(ENCRYPT_WITH_AES128)$(ENCRYPT_WITH_AES256),)
      WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/aes.o
  endif
  WOLFCRYPT_OBJS+=$(RSA_OBJS)
  ifeq ($(findstring ECC,$(SIGN)),)
  ifeq ($(findstring ECC,$(SIGN_SECONDARY)),)
      WOLFCRYPT_OBJS+=$(ECC_OBJS)
      WOLFCRYPT_OBJS+=$(MATH_OBJS)
  endif
  endif
  WOLFHSM_OBJS+=$(WOLFHSM_SERVER_OBJS)
  WOLFHSM_OBJS+=$(WOLFBOOT_LIB_WOLFHSM)/port/armv8m-tz/wh_transport_nsc.o
  STACK_USAGE=20000
endif

OBJS+=$(PUBLIC_KEY_OBJS)
ifneq ($(STAGE1),1)
  OBJS+=$(UPDATE_OBJS)
endif

ifeq ($(WOLFTPM),1)
  OBJS+=\
    ./src/tpm.o \
    $(WOLFBOOT_LIB_WOLFTPM)/src/tpm2.o \
    $(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_packet.o \
    $(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_tis.o \
    $(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_wrap.o \
    $(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_crypto.o \
    $(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_util.o \
    $(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_param_enc.o
  CFLAGS+=-I$(WOLFBOOT_LIB_WOLFTPM)
  CFLAGS+=-D"WOLFBOOT_TPM"
  CFLAGS+=-D"WOLFTPM_SMALL_STACK"
  # The TPM transport is chosen independently of SPI flash, because a board
  # can carry SPI flash and still reach its TPM over I2C. WOLFTPM_I2C is what
  # selects the TCG PTP I2C register map inside wolfTPM; without it the
  # transport would use the SPI offsets.
  ifeq ($(WOLFBOOT_TPM_I2C),1)
    CFLAGS+=-DWOLFBOOT_TPM_I2C -DWOLFTPM_I2C -DWOLFTPM_ADV_IO
    # The bit-banged back-end needs only two open-drain GPIOs, so it is the
    # fallback where the controller is unavailable or not worth configuring.
    ifeq ($(I2C_BITBANG),1)
      CFLAGS+=-DI2C_BITBANG
      WOLFCRYPT_OBJS+=hal/i2c/i2c_drv_bitbang.o
      WOLFCRYPT_OBJS+=hal/i2c/i2c_bitbang_$(I2C_TARGET).o
    else
      WOLFCRYPT_OBJS+=hal/i2c/i2c_drv_$(I2C_TARGET).o
    endif
  endif
  ifneq ($(SPI_FLASH),1)
    # don't use spi if we're using simulator, unless an explicit transport was
    # asked for: WOLFBOOT_TPM_I2C=1 on the simulator builds the I2C transport
    # against the stub back-end, which is how that code path is build-tested.
    ifeq ($(TARGET),sim)
      ifneq ($(WOLFBOOT_TPM_I2C),1)
        SIM_TPM=1
      endif
    endif
    ifeq ($(SIM_TPM),1)
      CFLAGS+=-DWOLFTPM_SWTPM -DTPM_TIMEOUT_TRIES=0 -DHAVE_NETDB_H -DHAVE_UNISTD_H
      OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/src/tpm2_swtpm.o
    else ifneq ($(WOLFBOOT_TPM_I2C),1)
      # Use memory-mapped WOLFTPM on x86-64
        ifeq ($(ARCH),x86_64)
          CFLAGS+=-DWOLFTPM_MMIO -DWOLFTPM_EXAMPLE_HAL -DWOLFTPM_INCLUDE_IO_FILE
          OBJS+=$(WOLFBOOT_LIB_WOLFTPM)/hal/tpm_io_mmio.o
        # By default, on other architectures, provide SPI driver
        else
          WOLFCRYPT_OBJS+=hal/spi/spi_drv_$(SPI_TARGET).o
        endif
    endif
  endif
  ifneq ($(WOLFCRYPT_TZ_PKCS11),1)
  ifneq ($(WOLFCRYPT_TZ_PSA),1)
    ifneq ($(ENCRYPT),1)
      WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/aes.o
    endif
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/hmac.o
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/random.o
  endif
  endif
  ifeq ($(DEBUG),1)
    CFLAGS+=-DWOLFBOOT_DEBUG_TPM=1
  endif
endif

## Hash settings
ifeq ($(HASH),SHA256)
  CFLAGS+=-D"WOLFBOOT_HASH_SHA256"
endif

ifeq ($(HASH),SHA384)
  CFLAGS+=-D"WOLFBOOT_HASH_SHA384"
  SIGN_OPTIONS+=--sha384
  ifneq ($(SIGN),ED25519)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha512.o
  endif
endif

ifeq ($(WOLFBOOT_NO_PARTITIONS),1)
  CFLAGS+=-D"WOLFBOOT_NO_PARTITIONS"
endif

ifeq ($(HASH),SHA3)
  ifeq ($(HASH_HAL),)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha3.o
  else ifneq ($(filter ML_DSA ED448,$(SIGN) $(SIGN_SECONDARY)),)
    # The HAL provides SHA3-384 only, SHAKE comes from wolfCrypt
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha3.o
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha3.o: CFLAGS+=-DWOLFSSL_NOSHA3_384
  endif
  CFLAGS+=-D"WOLFBOOT_HASH_SHA3_384"
  SIGN_OPTIONS+=--sha3
endif

ifeq ($(HASH),SM3)
  ifeq ($(WOLFCRYPT_TZ_PSA),1)
    $(error HASH=SM3 is not supported with WOLFCRYPT_TZ_PSA)
  endif
  ifneq ($(filter RSA2048 RSA3072 RSA4096 RSA2048ENC RSA3072ENC RSA4096ENC,$(SIGN) $(SIGN_SECONDARY)),)
    $(error HASH=SM3 is not supported with RSA signing)
  endif
  WOLFSM_SHIM_NEEDED=1
  ifneq ($(SIGN),SM2)
    WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSM)/sm3.o
  endif
  CFLAGS+=-D"WOLFBOOT_HASH_SM3"
  SIGN_OPTIONS+=--sm3
endif

CFLAGS+=-DIMAGE_HEADER_SIZE=$(IMAGE_HEADER_SIZE)
OBJS+=$(SECURE_OBJS)

# check if both encryption and self update are on
#
ifeq ($(RAM_CODE),1)
  ifeq ($(ENCRYPT),1)
    ifeq ($(ENCRYPT_WITH_CHACHA),1)
      ifneq ($(WOLFHAL),1)
        # RAM+ChaCha layout overrides the target default set earlier; a
        # user-provided LSCRIPT_IN still wins.
        ifeq ($(LSCRIPT_IN_USER),)
          LSCRIPT_IN:=hal/$(TARGET)_chacha_ram.ld
        endif
      endif
    endif
  endif
  ifeq ($(ARCH),ARM)
    CFLAGS+=-mlong-calls
  endif
endif

# Support external encryption cache
#
ifeq ($(ENCRYPT),1)
  ifneq ($(ENCRYPT_CACHE),)
	CFLAGS+=-D"WOLFBOOT_ENCRYPT_CACHE=$(ENCRYPT_CACHE)"
  endif
endif

# support for elf32 or elf64 loader
ifeq ($(ELF),1)
  CFLAGS+=-DWOLFBOOT_ELF
  OBJS += src/elf.o

  ifneq ($(DEBUG_ELF),)
    CFLAGS+=-DDEBUG_ELF=$(DEBUG_ELF)
  endif
  ifeq ($(ELF_FLASH_SCATTER),1)
    CFLAGS+=-D"WOLFBOOT_ELF_FLASH_SCATTER=1"
    ifeq ($(ELF_FLASH_SCATTER_PRESERVE_SECTORS),1)
      CFLAGS+=-D"WOLFBOOT_ELF_FLASH_SCATTER_PRESERVE_SECTORS"
    endif
  endif

endif

ifeq ($(MULTIBOOT2),1)
  CFLAGS+=-DWOLFBOOT_MULTIBOOT2
  OBJS += src/multiboot.o
endif

ifeq ($(LINUX_PAYLOAD),1)
  CFLAGS+=-DWOLFBOOT_LINUX_PAYLOAD
  ifeq ($(ARCH),x86_64)
    OBJS+=src/x86/linux_loader.o
  endif
endif

ifeq ($(64BIT),1)
  CFLAGS+=-DWOLFBOOT_64BIT
endif

ifeq ($(WOLFBOOT_UNIVERSAL_KEYSTORE),1)
  CFLAGS+=-DWOLFBOOT_UNIVERSAL_KEYSTORE
endif

ifeq ($(DISK_LOCK),1)
  CFLAGS+=-DWOLFBOOT_ATA_DISK_LOCK
  ifneq ($(DISK_LOCK_PASSWORD),)
    CFLAGS+=-DWOLFBOOT_ATA_DISK_LOCK_PASSWORD=\"$(DISK_LOCK_PASSWORD)\"
  endif
endif

ifeq ($(FSP), 1)
  X86_FSP_OPTIONS := \
    X86_UART_BASE \
    X86_UART_REG_WIDTH \
    X86_UART_MMIO \
    X86_UART_NUMBER \
    PCH_HAS_PCR \
    PCI_USE_ECAM \
    PCH_PCR_BASE \
    PCI_ECAM_BASE \
    WOLFBOOT_LOAD_BASE \
    FSP_S_LOAD_BASE \
    MP_CPU_NUM_ENTRY \
    WOLFBOOT_CMDLINE_MAX \
    FSP_TCO_TIMER

    # set CFLAGS defines for each x86_fsp option
    $(foreach option,$(X86_FSP_OPTIONS),$(if $($(option)), $(eval CFLAGS += -D$(option)=$($(option)))))

  ifeq ($(FSP_NVS_CACHE),1)
    ifeq ($(and $(FSP_NVS_BASE),$(FSP_NVS_SIZE)),)
      $(error FSP_NVS_CACHE=1 needs FSP_NVS_BASE and FSP_NVS_SIZE)
    endif
    ifeq ($(filter $(TARGET),kontron_vx3060_s2 nai_68int6),)
      $(error FSP_NVS_CACHE=1 is only supported on the Tiger Lake targets)
    endif
    CFLAGS+=-DWOLFBOOT_FSP_NVS_CACHE
    CFLAGS+=-DFSP_NVS_BASE=$(FSP_NVS_BASE) -DFSP_NVS_SIZE=$(FSP_NVS_SIZE)
    ifeq ($(FSP_NVS_TPM),1)
      # anti-rollback disables the platform hierarchy before handoff, which
      # is what keeps the OS from rewriting the reference hash, so a boot
      # that cannot disable it must halt
      ifneq ($(ANTI_ROLLBACK),1)
        $(error FSP_NVS_TPM=1 needs ANTI_ROLLBACK=1)
      endif
      ifneq ($(ANTI_ROLLBACK_HALT_ON_FAILURE),1)
        $(error FSP_NVS_TPM=1 needs ANTI_ROLLBACK_HALT_ON_FAILURE=1)
      endif
      CFLAGS+=-DWOLFBOOT_FSP_NVS_TPM
    endif
  endif
endif

ifeq ($(FLASH_MULTI_SECTOR_ERASE),1)
    CFLAGS+=-DWOLFBOOT_FLASH_MULTI_SECTOR_ERASE
endif

# Per-hart secondary stack size: single source of truth shared by the
# startup asm (via this -D) and the linker script (via @STACK_SIZE_PER_HART@
# substitution in the LSCRIPT rule).  Set in the target .config; defaults to
# 0 (no secondary park/wake stacks).  The concept (and the consuming startup
# asm) is RISC-V only, so gate the -D to RISC-V; the default is kept
# unconditional because the LSCRIPT sed always needs a value to substitute.
STACK_SIZE_PER_HART ?= 0
ifneq (,$(filter RISCV RISCV64,$(ARCH)))
  CFLAGS+=-DSTACK_SIZE_PER_HART=$(STACK_SIZE_PER_HART)
endif

# Substituted into the linker script.  The scratchpad is capped at the 4 x 128 KB
# of ways the startup asm populates; the linker script asserts it.
WOLFBOOT_L2SCRATCH_SIZE ?= 256k
STACK_SIZE ?= 32k

# MCXE247 variant of the s32k1xx target. -DMCXE247 in CFLAGS_EXTRA, as older
# configurations set it, still selects it.
ifneq ($(filter -DMCXE247,$(CFLAGS_EXTRA)),)
  MCXE247:=1
endif
ifeq ($(MCXE247),1)
  CFLAGS+=-DMCXE247
endif

# S32K148 variant of the s32k1xx target, selected by -DS32K148 in CFLAGS_EXTRA
ifneq ($(filter -DS32K148 -DS32K148=%,$(CFLAGS_EXTRA)),)
  S32K148:=1
endif

CFLAGS+=$(CFLAGS_EXTRA)
LDFLAGS+=$(LDFLAGS_EXTRA)
OBJS+=$(OBJS_EXTRA)

# The authenticated STM32H5 ECC256 secure-app path retains certificate parsing.
# Do not lower the larger stack thresholds selected by other signature schemes.
ifeq ($(WOLFBOOT_SECURE_APP),1)
  ifeq ($(TARGET),stm32h5)
    ifeq ($(SIGN),ECC256)
      STACK_USAGE=16688
    endif
  endif
endif

ifeq ($(USE_GCC_HEADLESS),1)
  ifeq ($(USE_GCC),1)
    ifneq ($(USE_CLANG),1)
      ifneq ($(ARCH),RENESAS_RX)
        ifneq ($(ARCH),AURIX)
          CFLAGS+="-Wstack-usage=$(STACK_USAGE)"
        endif
      endif
    endif
  endif
endif

ifeq ($(SIGN_ALG),)
  SIGN_ALG=$(SIGN)
endif

ifneq ($(KEYVAULT_OBJ_SIZE),)
  CFLAGS+=-DKEYVAULT_OBJ_SIZE=$(KEYVAULT_OBJ_SIZE)
endif

ifneq ($(KEYVAULT_MAX_ITEMS),)
  CFLAGS+=-DKEYVAULT_MAX_ITEMS=$(KEYVAULT_MAX_ITEMS)
endif

# Support for using a custom partition ID
ifneq ($(WOLFBOOT_PART_ID),)
  CFLAGS+=-DHDR_IMG_TYPE_APP=$(WOLFBOOT_PART_ID)
  SIGN_OPTIONS+=--id $(WOLFBOOT_PART_ID)
endif

# Simulator crypto callback test option
ifeq ($(ARCH),sim)
ifeq ($(WOLFBOOT_TEST_SIM_CRYPTOCB),1)
  CFLAGS += -DWOLFBOOT_TEST_SIM_CRYPTOCB
  CFLAGS += -DWOLF_CRYPTO_CB
  CFLAGS += -DWOLFBOOT_DEVID_HASH=0xCB
  CFLAGS += -DWOLFBOOT_DEVID_PUBKEY=0xCB
  CFLAGS += -DWOLFBOOT_DEVID_CRYPT=0xCB
  WOLFCRYPT_OBJS += $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/cryptocb.o
endif
endif

# Athena F5200 (TeraFire) offload.  MPFS_ATHENA_CAL_DIR points at Microchip's
# user-crypto (CAL) directory, e.g. <hart-software-services>/services/crypto.
# Not vendored: it carries a Mercury Systems licence.
ifeq ($(MPFS_ATHENA),1)
  ifeq ($(MPFS_ATHENA_CAL_DIR),)
    $(error MPFS_ATHENA=1 requires MPFS_ATHENA_CAL_DIR to point at the \
      Microchip user-crypto (CAL) directory)
  endif
  # The engine is driven by the wolfCrypt port, so the wolfSSL in use has to
  # carry it.  Checked here because an older tree -- a stale submodule, or a
  # WOLFBOOT_LIB_WOLFSSL override -- otherwise fails as a missing header and a
  # pile of undefined wc_MpfsAthena_* symbols.
  MPFS_ATHENA_PORT_SRC = \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/port/microchip/mpfs_athena.c
  ifeq ($(wildcard $(MPFS_ATHENA_PORT_SRC)),)
    $(error MPFS_ATHENA=1 needs a wolfSSL containing the Athena port at \
      wolfcrypt/src/port/microchip/mpfs_athena.c; update the lib/wolfssl \
      submodule or point WOLFBOOT_LIB_WOLFSSL at a tree that has it)
  endif
  # Both CAL archives are soft-float lp64, so callers must be too (see arch.mk).
  # M-mode: hart-software-services/services/crypto.  S-mode: the rv64imafd
  # build from polarfire-soc-bare-metal-examples .../middleware/cal.
  # The include path is for the wolfCrypt port, which owns the CAL calls, not
  # for this HAL.  WOLFSSL_MICROCHIP_MPFS selects the SoC family and
  # WOLFSSL_MPFS_ATHENA says the part carries the engine; wolfSSL's settings.h
  # turns on WOLF_CRYPTO_CB and the COPY/FREE events from the latter, so they
  # are not repeated here.  Which engines are offloaded follows the ordinary
  # WOLFSSL_SHA384 and WOLFSSL_AES_COUNTER gates, so AES-256-CTR comes with an
  # AES-256 ENCRYPT build.
  CFLAGS += -DMPFS_ATHENA -I$(MPFS_ATHENA_CAL_DIR)
  CFLAGS += -DWOLFSSL_MICROCHIP_MPFS -DWOLFSSL_MPFS_ATHENA
  # The port's known-answer self-test is opt-in; the HAL's boot check runs it.
  CFLAGS += -DWC_MPFS_ATHENA_SELFTEST
  # Matches the port's own WC_MPFS_ATHENA_DEVID default; wolfBoot tags its
  # cipher contexts with this one.
  CFLAGS += -DWOLFBOOT_DEVID_CRYPT=0xA7
  WOLFCRYPT_OBJS += $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/cryptocb.o
  WOLFCRYPT_OBJS += \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/port/microchip/mpfs_athena.o
  # SHA-384 offload.  Over a whole image in DDR it is slower than the software
  # hash, so an encrypted build wanting only the AES win sets MPFS_ATHENA_SHA=0,
  # which leaves WOLFBOOT_DEVID_HASH at INVALID_DEVID and image hashing in
  # software.  The port's self-test still runs its SHA-384 known-answer test
  # whenever WOLFSSL_SHA384 is compiled, so the engine's hash path is still
  # brought up and checked; the knob moves the image hash, not the self-test.
  MPFS_ATHENA_SHA ?= 1
  ifeq ($(MPFS_ATHENA_SHA),1)
    CFLAGS += -DMPFS_ATHENA_SHA -DWOLFBOOT_DEVID_HASH=0xA7
  endif
  # The hash offload and its self-check are SHA-384; an image hashed with
  # something else keeps that in software and still gets the AES offload.
  ifeq ($(MPFS_ATHENA_SHA),1)
    ifneq ($(HASH),SHA384)
      AUX_HASH_ALGOS+=sha384
    endif
  endif
  # Archive name differs between Microchip's two published builds.
  MPFS_ATHENA_CAL_LIB ?= mpfs-rv64imac-user-crypto-lib.a
  LIBS += $(MPFS_ATHENA_CAL_DIR)/$(MPFS_ATHENA_CAL_LIB)
  # AES-256-CTR offload now follows the port's own WOLFSSL_AES_COUNTER gate, so
  # it is present exactly when an AES-256 ENCRYPT build compiles that path.
  # With neither offload selected the engine is brought up and self-checked for
  # nothing, so say so rather than linking CAL into a build that cannot use it.
  # ENCRYPT_WITH_AES256=1 on its own is not enough: WOLFSSL_AES_COUNTER, which
  # the port's cipher path is gated on, is only defined under ENCRYPT=1.
  ifneq ($(MPFS_ATHENA_SHA),1)
    ifneq ($(ENCRYPT)$(ENCRYPT_WITH_AES256),11)
      $(error MPFS_ATHENA=1 with MPFS_ATHENA_SHA=0 and no AES offload leaves \
              nothing offloaded: drop MPFS_ATHENA, or set ENCRYPT=1 \
              ENCRYPT_WITH_AES256=1)
    endif
  endif
endif

# Size of the wolfHSM comm data payload, shared by the client and server blocks
# below. The default is sized for certificate chains (the whole DER chain is
# shipped to the HSM in a single message) and for ML-DSA keys/signatures.
#
# Targets whose transport slot is smaller MUST override this in their .config:
# e.g. PIC32CZ's shared-memory slot is 4096 B, of which the transport CSR takes
# 8 B and the comm header another 8 B, so 4080 is a hard ceiling -- overrunning
# it silently corrupts the slot rather than failing the build. The value must
# also match the wolfHSM server's own build, or the two disagree on the layout.
WOLFHSM_CFG_COMM_DATA_LEN ?= 5000

# Maximum trusted-root count for wolfHSM cert-chain verification. Part of the
# client<->server wire format, so every wolfHSM build in the system (wolfBoot
# client or server, and any separately built HSM server firmware) must use
# the same value.
WOLFHSM_CFG_CERT_MAX_VERIFY_ROOTS ?= 8

# wolfHSM client options
ifeq ($(WOLFHSM_CLIENT),1)
  WOLFCRYPT_OBJS += \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/cryptocb.o

  ifeq ($(SIGN),ML_DSA)
    WOLFCRYPT_OBJS += $(MATH_OBJS)
    # ML-DSA asn.c decode/encode requires mp_xxx functions
    WOLFCRYPT_OBJS += \
        $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/random.o
  endif

  WOLFHSM_OBJS += $(WOLFHSM_CLIENT_OBJS)
  #includes
  CFLAGS += -I"$(WOLFBOOT_LIB_WOLFHSM)"
  # defines
  CFLAGS += -DWOLFBOOT_ENABLE_WOLFHSM_CLIENT -DWOLFHSM_CFG_ENABLE_CLIENT
  # HAL crypto devId abstraction for wolfHSM client
  CFLAGS += -DWOLFBOOT_DEVID_HASH=hsmDevIdHash
  CFLAGS += -DWOLFBOOT_DEVID_PUBKEY=hsmDevIdPubKey
  ifeq ($(ENCRYPT),1)
    CFLAGS += -DWOLFBOOT_DEVID_CRYPT=hsmDevIdCrypt
  endif
  # Make sure we export generated public keys so they can be used to load into
  # HSM out-of-band
  KEYGEN_OPTIONS += --exportpubkey --der

  # wolfHSM clients always use HSM-resident public keys, referenced by key ID or
  # authenticated via a certificate chain. Public keys baked into a local
  # keystore.c are not supported.
  KEYGEN_OPTIONS += --nolocalkeys
  CFLAGS += -DWOLFHSM_CFG_COMM_DATA_LEN=$(WOLFHSM_CFG_COMM_DATA_LEN)
  CFLAGS += -DWOLFHSM_CFG_CERT_MAX_VERIFY_ROOTS=$(WOLFHSM_CFG_CERT_MAX_VERIFY_ROOTS)

  # wolfHSM client ID presented to the HSM server during the connection
  # handshake. Single value shared by all targets; defaults to 1. Override in the
  # .config or on the make command line. This MUST match the client/user ID the
  # server provisions the wolfBoot public key under -- e.g. the whnvmtool
  # 'key <clientId> ...' field (tools/scripts/tc3xx/*.nvminit) or the example
  # POSIX server's '--client <id>' argument.
  WOLFHSM_CLIENT_ID ?= 1
  CFLAGS += -DWOLFBOOT_WOLFHSM_CLIENT_ID=$(WOLFHSM_CLIENT_ID)

  # Ensure wolfHSM is configured to use certificate manager if we are
  # doing cert chain verification
  ifneq ($(CERT_CHAIN_VERIFY),)
    WOLFHSM_OBJS += \
      $(WOLFBOOT_LIB_WOLFHSM)/src/wh_client_cert.o \
      $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_cert.o
    CFLAGS += -DWOLFHSM_CFG_CERTIFICATE_MANAGER
  endif
endif

# wolfHSM server options
ifeq ($(WOLFHSM_SERVER),1)
  # Currently, cert chain auth is the only supported auth mechanism for wolfHSM
  # server mode
  ifeq ($(CERT_CHAIN_VERIFY),)
    $(error WOLFHSM_SERVER=1 requires CERT_CHAIN_VERIFY=1: wolfHSM server mode \
            only supports certificate-chain authentication)
  endif

  WOLFCRYPT_OBJS += \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/cryptocb.o \
    $(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/random.o
  ifeq ($(SIGN),ML_DSA)
    WOLFCRYPT_OBJS += $(MATH_OBJS)
    # Large enough to handle the largest ML-DSA key/signature
    CFLAGS += -DWOLFHSM_CFG_COMM_DATA_LEN=$(WOLFHSM_CFG_COMM_DATA_LEN)
  endif

  WOLFHSM_OBJS += $(WOLFHSM_SERVER_OBJS)

  #includes
  CFLAGS += -I"$(WOLFBOOT_LIB_WOLFHSM)"
  # defines
  CFLAGS += -DWOLFBOOT_ENABLE_WOLFHSM_SERVER -DWOLFHSM_CFG_ENABLE_SERVER
  CFLAGS += -DWOLFHSM_CFG_CERT_MAX_VERIFY_ROOTS=$(WOLFHSM_CFG_CERT_MAX_VERIFY_ROOTS)
  # HAL crypto devId abstraction for wolfHSM server
  CFLAGS += -DWOLFBOOT_DEVID_HASH=hsmDevIdHash
  CFLAGS += -DWOLFBOOT_DEVID_PUBKEY=hsmDevIdPubKey
  ifeq ($(ENCRYPT),1)
    CFLAGS += -DWOLFBOOT_DEVID_CRYPT=hsmDevIdCrypt
  endif

  # Ensure wolfHSM is configured to use certificate manager if we are
  # doing cert chain verification
  ifneq ($(CERT_CHAIN_VERIFY),)
    CFLAGS += -I"$(WOLFBOOT_LIB_WOLFSSL)"
    WOLFCRYPT_OBJS += \
      $(WOLFBOOT_LIB_WOLFSSL)/src/internal.o \
      $(WOLFBOOT_LIB_WOLFSSL)/src/ssl.o \
      $(WOLFBOOT_LIB_WOLFSSL)/src/ssl_certman.o

    WOLFHSM_OBJS += \
      $(WOLFBOOT_LIB_WOLFHSM)/src/wh_message_cert.o \
      $(WOLFBOOT_LIB_WOLFHSM)/src/wh_server_cert.o
    CFLAGS += -DWOLFHSM_CFG_CERTIFICATE_MANAGER
  endif

endif

# NS16550-compatible UART, as an additional instance-based port (see
# include/ns16550.h). Independent of DEBUG_UART: that selects the single
# global debug console, this adds a driver for a second port whose base
# address may only be known at runtime (e.g. read from the device tree).
ifeq ($(NS16550),1)
  CFLAGS += -DWOLFBOOT_NS16550
  # arch.mk (included first) already adds this object on targets that put
  # their debug console on the same driver, so only add it when absent -
  # naming it twice makes the link fail with multiple definitions.
  ifeq (,$(filter hal/uart/ns16550.o,$(OBJS)))
    OBJS += hal/uart/ns16550.o
  endif
endif
# Non-cacheable DDR carve-out for bus-master DMA (hal/zynq.ld). Substituted
# into the linker script only; code uses the _dma_buffers_start/_end symbols
# the script exports rather than this address.
WOLFBOOT_DMA_BUFFER_ADDRESS?=0x8200000

# wolfBoot hooks framework
# WOLFBOOT_HOOKS_FILE: path to a single .c file containing hook definitions
WOLFBOOT_HOOKS_ENABLED :=
ifeq ($(WOLFBOOT_HOOK_LOADER_PREINIT),1)
  CFLAGS += -DWOLFBOOT_HOOK_LOADER_PREINIT
  WOLFBOOT_HOOKS_ENABLED := 1
endif
ifeq ($(WOLFBOOT_HOOK_LOADER_POSTINIT),1)
  CFLAGS += -DWOLFBOOT_HOOK_LOADER_POSTINIT
  WOLFBOOT_HOOKS_ENABLED := 1
endif
ifeq ($(WOLFBOOT_HOOK_PREBOOT),1)
  CFLAGS += -DWOLFBOOT_HOOK_PREBOOT
  WOLFBOOT_HOOKS_ENABLED := 1
endif
ifeq ($(WOLFBOOT_HOOK_BOOT),1)
  CFLAGS += -DWOLFBOOT_HOOK_BOOT
  WOLFBOOT_HOOKS_ENABLED := 1
endif
ifeq ($(WOLFBOOT_HOOK_PANIC),1)
  CFLAGS += -DWOLFBOOT_HOOK_PANIC
  WOLFBOOT_HOOKS_ENABLED := 1
endif
# P-BIT/POST hooks, x86 FSP only. The stage 1 hooks build the hooks file into
# the 32-bit stage 1 loader too.
WOLFBOOT_HOOKS_STAGE1 :=
ifeq ($(WOLFBOOT_HOOK_STAGE1_PREMEM),1)
  CFLAGS += -DWOLFBOOT_HOOK_STAGE1_PREMEM
  WOLFBOOT_HOOKS_ENABLED := 1
  WOLFBOOT_HOOKS_STAGE1 := 1
endif
ifeq ($(WOLFBOOT_HOOK_STAGE1_POSTMEM),1)
  CFLAGS += -DWOLFBOOT_HOOK_STAGE1_POSTMEM
  WOLFBOOT_HOOKS_ENABLED := 1
  WOLFBOOT_HOOKS_STAGE1 := 1
endif
ifeq ($(WOLFBOOT_HOOK_PBIT),1)
  CFLAGS += -DWOLFBOOT_HOOK_PBIT
  WOLFBOOT_HOOKS_ENABLED := 1
endif
ifeq ($(WOLFBOOT_TARGET_BUILD),1)
  ifneq ($(WOLFBOOT_HOOKS_STAGE1)$(filter 1,$(WOLFBOOT_HOOK_PBIT)),)
    ifneq ($(FSP),1)
      $(error WOLFBOOT_HOOK_STAGE1_PREMEM/POSTMEM and WOLFBOOT_HOOK_PBIT need an x86 FSP target)
    endif
  endif
endif
ifeq ($(WOLFBOOT_HOOK_PAYLOAD_UNWRAP),1)
  ifeq ($(WOLFBOOT_TARGET_BUILD),1)
    ifneq ($(FSP),1)
      $(error WOLFBOOT_HOOK_PAYLOAD_UNWRAP is only supported on x86 FSP targets)
    endif
    ifeq ($(SIGN),NONE)
      $(error WOLFBOOT_HOOK_PAYLOAD_UNWRAP requires signed images (not SIGN=NONE))
    endif
    ifeq ($(WOLFBOOT_SKIP_BOOT_VERIFY),1)
      $(error WOLFBOOT_HOOK_PAYLOAD_UNWRAP is incompatible with WOLFBOOT_SKIP_BOOT_VERIFY=1)
    endif
  endif
  CFLAGS += -DWOLFBOOT_HOOK_PAYLOAD_UNWRAP
  WOLFBOOT_HOOKS_ENABLED := 1
endif
ifneq ($(WOLFBOOT_HOOKS_ENABLED),)
  ifeq ($(WOLFBOOT_HOOKS_FILE),)
    $(error WOLFBOOT_HOOKS_FILE must be set to a .c file when hooks are enabled)
  endif
  ifneq ($(STAGE1),1)
    OBJS += $(patsubst %.c,%.o,$(WOLFBOOT_HOOKS_FILE))
  else ifneq ($(WOLFBOOT_HOOKS_STAGE1)$(filter 1,$(WOLFBOOT_HOOK_PANIC)),)
    OBJS += $(patsubst %.c,%.o,$(WOLFBOOT_HOOKS_FILE))
  endif
endif

# Cert chain verification options
ifneq ($(CERT_CHAIN_VERIFY),)
  CFLAGS += -DWOLFBOOT_CERT_CHAIN_VERIFY
  # export the private key in DER format so it can be used with certificates
  KEYGEN_OPTIONS += --der

  # Optional override for the wolfHSM trusted-root NVM ID list used during
  # cert-chain verification. Expects a comma-separated initializer (no quotes,
  # no spaces), e.g. WOLFHSM_NVM_ROOT_CA_LIST=1,2,3. Bounded by
  # WOLFHSM_CFG_CERT_MAX_VERIFY_ROOTS (settable in .config; must match the HSM
  # server firmware's build). When unset, falls back to a HAL-specified default
  ifneq ($(strip $(WOLFHSM_NVM_ROOT_CA_LIST)),)
    CFLAGS += '-DWOLFBOOT_WOLFHSM_NVM_ROOT_CA_LIST=$(WOLFHSM_NVM_ROOT_CA_LIST)'
  endif

  # Optional: enforce X.509 name constraints. Off by default for code size.
  ifeq ($(CERT_CHAIN_NAME_CONSTRAINTS),1)
    CFLAGS += -DWOLFBOOT_CERT_CHAIN_NAME_CONSTRAINTS
  endif

  # User-provided cert chain takes precedence. Declare the chain's
  # algorithms via AUX_PK_ALGOS/AUX_HASH_ALGOS so the verifier has them.
  ifneq ($(USER_CERT_CHAIN),)
    CERT_CHAIN_FILE = $(USER_CERT_CHAIN)
  else
    # Auto-generate dummy cert chain (when USER_CERT_CHAIN not provided)
    CERT_CHAIN_FILE = test-dummy-ca/raw-chain.der

    # The leaf cert wraps the signing key, so its algo follows SIGN
    ifeq ($(SIGN),ECC256)
      CERT_CHAIN_GEN_LEAF_ALGO:=ecc256
    endif
    ifeq ($(SIGN),ECC384)
      CERT_CHAIN_GEN_LEAF_ALGO:=ecc384
    endif
    ifeq ($(SIGN),ECC521)
      CERT_CHAIN_GEN_LEAF_ALGO:=ecc521
    endif
    ifeq ($(SIGN),RSA2048)
      CERT_CHAIN_GEN_LEAF_ALGO:=rsa2048
    endif
    ifeq ($(SIGN),RSA3072)
      CERT_CHAIN_GEN_LEAF_ALGO:=rsa3072
    endif
    ifeq ($(SIGN),RSA4096)
      CERT_CHAIN_GEN_LEAF_ALGO:=rsa4096
    endif
    ifeq ($(SIGN),RSAPSS2048)
      CERT_CHAIN_GEN_LEAF_ALGO:=rsa2048
    endif
    ifeq ($(SIGN),RSAPSS3072)
      CERT_CHAIN_GEN_LEAF_ALGO:=rsa3072
    endif
    ifeq ($(SIGN),RSAPSS4096)
      CERT_CHAIN_GEN_LEAF_ALGO:=rsa4096
    endif
    ifeq ($(CERT_CHAIN_GEN_LEAF_ALGO),)
      $(error dummy cert chain generation does not support SIGN=$(SIGN); \
        provide USER_CERT_CHAIN instead)
    endif

    # Root/intermediate key algo and cert signature hash are configurable
    CERT_CHAIN_GEN_CA_ALGO?=$(CERT_CHAIN_GEN_LEAF_ALGO)
    CERT_CHAIN_GEN_CA_HASH?=sha256

    # Compile in the CA's algorithms so the chain verifies in boot
    ifneq ($(CERT_CHAIN_GEN_CA_ALGO),$(CERT_CHAIN_GEN_LEAF_ALGO))
      AUX_PK_ALGOS:=$(AUX_PK_ALGOS),$(CERT_CHAIN_GEN_CA_ALGO)
    endif
    ifneq ($(CERT_CHAIN_GEN_CA_HASH),sha256)
      AUX_HASH_ALGOS:=$(AUX_HASH_ALGOS),$(CERT_CHAIN_GEN_CA_HASH)
    endif
  endif
  # Reasonably large default cert buffer when RSA4096 is in the chain
  ifneq (,$(filter rsa4096,$(CERT_CHAIN_GEN_CA_ALGO) $(CERT_CHAIN_GEN_LEAF_ALGO)))
    CFLAGS += -DWOLFHSM_CFG_MAX_CERT_SIZE=4096
  endif
  SIGN_OPTIONS += --cert-chain $(CERT_CHAIN_FILE)
endif

# Clock Speed (Hz)
ifneq ($(CLOCK_SPEED),)
	CFLAGS += -DCLOCK_SPEED=$(CLOCK_SPEED)
endif

# STM32F4 clock options
ifneq ($(STM32_PLLM),)
	CFLAGS += -DSTM32_PLLM=$(STM32_PLLM)
endif
ifneq ($(STM32_PLLN),)
	CFLAGS += -DSTM32_PLLN=$(STM32_PLLN)
endif
ifneq ($(STM32_PLLP),)
	CFLAGS += -DSTM32_PLLP=$(STM32_PLLP)
endif
ifneq ($(STM32_PLLQ),)
	CFLAGS += -DSTM32_PLLQ=$(STM32_PLLQ)
endif

# STM32 UART options
ifeq ($(USE_UART1),1)
	CFLAGS += -DUSE_UART1=1
endif

ifeq ($(USE_UART3),1)
	CFLAGS += -DUSE_UART3=1
endif

ifneq ($(WOLFBOOT_PARTITION_FILENAME),)
	CFLAGS += -DWOLFBOOT_PARTITION_FILENAME=$(WOLFBOOT_PARTITION_FILENAME)
endif

# Clock Restore Option (default on)
ifneq ($(WOLFBOOT_RESTORE_CLOCK),0)
	CFLAGS += -DWOLFBOOT_RESTORE_CLOCK
endif

ifeq ($(TZEN),1)
  CFLAGS+=-DTZEN
  # non-secure application data outside the partitions (STM32L5/U5/H5):
  # a SAU window the non-secure image may read and program
  ifneq ($(WOLFBOOT_NS_DATA_ADDRESS),)
    ifeq ($(WOLFBOOT_NS_DATA_SIZE),)
      $(error WOLFBOOT_NS_DATA_ADDRESS requires WOLFBOOT_NS_DATA_SIZE)
    endif
    CFLAGS+=-DWOLFBOOT_NS_DATA_ADDRESS=$(WOLFBOOT_NS_DATA_ADDRESS)
    CFLAGS+=-DWOLFBOOT_NS_DATA_SIZE=$(WOLFBOOT_NS_DATA_SIZE)
  endif
endif

ifeq ($(WOLFBOOT_SECURE_APP),1)
  CFLAGS+=-DWOLFBOOT_SECURE_APP
  ifneq ($(WOLFBOOT_SECURE_HANDOFF_ADDRESS),)
    CFLAGS+=-D"WOLFBOOT_SECURE_HANDOFF_ADDRESS=$(WOLFBOOT_SECURE_HANDOFF_ADDRESS)"
  endif
endif

# Auxiliary algorithms: compile extra wolfCrypt code beyond what SIGN/HASH
# selects, for features that need it (cert-chain verification, TPM, ...).
# Auxiliary algorithms are never used to verify image signatures.
# AUX_PK_ALGOS / AUX_HASH_ALGOS take comma-separated, case-insensitive
# entries, e.g. AUX_PK_ALGOS=rsa2048,ecc384 AUX_HASH_ALGOS=sha384.
# This section must stay below anything that appends to the two lists
# (e.g. the cert-chain block above).
AUX_PK_ALGOS?=
AUX_HASH_ALGOS?=
AUX_PK_LIST:=$(sort $(shell echo $(AUX_PK_ALGOS) | tr 'A-Z,' 'a-z '))
AUX_HASH_LIST:=$(sort $(shell echo $(AUX_HASH_ALGOS) | tr 'A-Z,' 'a-z '))
SIGN_TOKENS_LC:=$(shell echo $(SIGN) $(SIGN_SECONDARY) | tr 'A-Z' 'a-z')

# TPM needs ECC or RSA for the SRK and parameter encryption
ifeq ($(WOLFTPM),1)
  ifeq (,$(filter ecc% rsa%,$(SIGN_TOKENS_LC) $(AUX_PK_LIST)))
    AUX_PK_LIST+=ecc256
  endif
endif

ifneq (,$(strip $(AUX_PK_LIST) $(AUX_HASH_LIST)))
  ifeq ($(WOLFBOOT_SMALL_STACK),1)
    $(error auxiliary algorithms not supported with WOLFBOOT_SMALL_STACK: \
      the static pools in src/xmalloc.c only cover the primary SIGN algorithm)
  endif
endif

AUX_PK_VALID:=ecc256 ecc384 ecc521 rsa2048 rsa3072 rsa4096 \
  rsapss2048 rsapss3072 rsapss4096 ed25519 ed448
AUX_HASH_VALID:=sha256 sha384 sha512 sha3
ifneq (,$(filter-out $(AUX_PK_VALID),$(AUX_PK_LIST)))
  $(error invalid AUX_PK_ALGOS entries "$(filter-out $(AUX_PK_VALID),$(AUX_PK_LIST))". Valid: $(AUX_PK_VALID))
endif
ifneq (,$(filter-out $(AUX_HASH_VALID),$(AUX_HASH_LIST)))
  $(error invalid AUX_HASH_ALGOS entries "$(filter-out $(AUX_HASH_VALID),$(AUX_HASH_LIST))". Valid: $(AUX_HASH_VALID))
endif

# Entries matching SIGN/SIGN_SECONDARY are already compiled in
AUX_PK_EFFECTIVE:=$(filter-out $(SIGN_TOKENS_LC),$(AUX_PK_LIST))

AUX_WOLFCRYPT_OBJS:=
ifneq (,$(filter ecc256,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_ECC256
  AUX_WOLFCRYPT_OBJS+=$(ECC_OBJS) $(MATH_OBJS)
endif
ifneq (,$(filter ecc384,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_ECC384
  AUX_WOLFCRYPT_OBJS+=$(ECC_OBJS) $(MATH_OBJS)
endif
ifneq (,$(filter ecc521,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_ECC521
  AUX_WOLFCRYPT_OBJS+=$(ECC_OBJS) $(MATH_OBJS)
endif
ifneq (,$(filter rsa2048,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_RSA2048
  AUX_WOLFCRYPT_OBJS+=$(RSA_OBJS) $(MATH_OBJS)
endif
ifneq (,$(filter rsa3072,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_RSA3072
  AUX_WOLFCRYPT_OBJS+=$(RSA_OBJS) $(MATH_OBJS)
endif
ifneq (,$(filter rsa4096,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_RSA4096
  AUX_WOLFCRYPT_OBJS+=$(RSA_OBJS) $(MATH_OBJS)
endif
ifneq (,$(filter rsapss2048,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_RSAPSS2048
  AUX_WOLFCRYPT_OBJS+=$(RSA_OBJS) $(MATH_OBJS)
endif
ifneq (,$(filter rsapss3072,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_RSAPSS3072
  AUX_WOLFCRYPT_OBJS+=$(RSA_OBJS) $(MATH_OBJS)
endif
ifneq (,$(filter rsapss4096,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_RSAPSS4096
  AUX_WOLFCRYPT_OBJS+=$(RSA_OBJS) $(MATH_OBJS)
endif
ifneq (,$(filter ed25519,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_ED25519
  AUX_WOLFCRYPT_OBJS+=$(ED25519_OBJS)
endif
ifneq (,$(filter ed448,$(AUX_PK_EFFECTIVE)))
  CFLAGS+=-DWOLFBOOT_AUX_PK_ED448
  AUX_WOLFCRYPT_OBJS+=$(ED448_OBJS)
  AUX_WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha3.o
  AUX_WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha512.o
endif

# ED448 defines WOLFSSL_SHA512 in user_settings.h but ED448_OBJS carries no
# sha512.o; make sure it gets linked (deduplicated below)
ifneq (,$(filter ED448,$(SIGN) $(SIGN_SECONDARY)))
  AUX_WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha512.o
endif

ifneq (,$(filter sha256,$(AUX_HASH_LIST)))
  CFLAGS+=-DWOLFBOOT_AUX_HASH_SHA256
endif
ifneq (,$(filter sha384,$(AUX_HASH_LIST)))
  CFLAGS+=-DWOLFBOOT_AUX_HASH_SHA384
  AUX_WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha512.o
endif
ifneq (,$(filter sha512,$(AUX_HASH_LIST)))
  CFLAGS+=-DWOLFBOOT_AUX_HASH_SHA512
  AUX_WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha512.o
endif
ifneq (,$(filter sha3,$(AUX_HASH_LIST)))
  CFLAGS+=-DWOLFBOOT_AUX_HASH_SHA3
  AUX_WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/sha3.o
endif

# Append only objects not already selected by SIGN/HASH/features.
# Snapshot with := first: WOLFCRYPT_OBJS is a recursive variable in some
# includers (test-app), where a self-referencing += would not terminate.
AUX_WOLFCRYPT_OBJS_NEW:=$(filter-out $(WOLFCRYPT_OBJS),$(sort $(AUX_WOLFCRYPT_OBJS)))
WOLFCRYPT_OBJS+=$(AUX_WOLFCRYPT_OBJS_NEW)

# Under WOLFSSL_ARMASM, chacha.c defers the block function to
# wc_chacha_crypt_bytes(), which lives in the port. arch.mk adds the aes/sha
# equivalents unconditionally; ChaCha is only selected here, so add it last.
ifeq ($(ARCH),AARCH64)
  ifneq ($(NO_ARM_ASM),1)
    ifneq (,$(filter %/wolfcrypt/src/chacha.o,$(WOLFCRYPT_OBJS)))
      WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/port/arm/armv8-chacha-asm_c.o
    endif
    # wc_mldsa.c calls the NEON polynomial routines in this port file.
    ifneq (,$(filter %/wolfcrypt/src/wc_mldsa.o,$(WOLFCRYPT_OBJS)))
      WOLFCRYPT_OBJS+=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src/port/arm/armv8-mldsa-asm_c.o
    endif
  endif
endif
# ---------------------------------------------------------------------------
# wolfCrypt FIPS 140-3 module (FIPS=1)
#
# Point WOLFBOOT_LIB_WOLFSSL at an unpacked FIPS / FIPS-ready wolfSSL tree.
# The in-core integrity hash on GCC/ELF is enforced by LINK ORDER:
# wolfcrypt_first.o must be first and wolfcrypt_last.o last, with the FIPS
# boundary (crypto + fips.o + fips_test.o) between them. We therefore rebuild
# WOLFCRYPT_OBJS from scratch in that order, replacing the piecemeal per-SIGN
# selection above (the SIGN/HASH CFLAGS remain in effect). This also drops
# AUX_WOLFCRYPT_OBJS: hybrid / secondary-signature configurations are not
# supported with FIPS=1. See docs/FIPS.md.
ifeq ($(FIPS),1)
  # Intercept impossible FIPS build cases early with a clear error. Skip for
  # clean-style goals (which do not compile/link) so 'make clean' still works
  # with FIPS=1 in .config.
  ifeq ($(filter %clean,$(MAKECMDGOALS)),)
    # AArch64 links the module's ARMv8 asm inside the boundary (FIPS_ASM_OBJS
    # below). 32-bit ARM has no asm objects wired into the boundary, so it must
    # build the portable-C module: force NO_ARM_ASM there, and fail closed if
    # arch.mk (included first) already selected the asm path.
    ifeq ($(ARCH),ARM)
      ifeq ($(NO_ARM_ASM),0)
        $(error FIPS=1 on ARM requires NO_ARM_ASM=1; NO_ARM_ASM=0 was set)
      endif
      NO_ARM_ASM=1
      ifneq ($(filter -DWOLFSSL_ARMASM,$(CFLAGS)),)
        $(error FIPS=1 on ARM: ARM asm crypto (-DWOLFSSL_ARMASM) was already selected before options.mk; set NO_ARM_ASM=1 explicitly so arch.mk sees it first (see docs/FIPS.md))
      endif
    endif
    # The test-app links the module for WOLFBOOT_SELF_HEADER, but includes
    # options.mk before arch.mk, which appends the ARMv8 asm again
    ifeq ($(ARCH)$(WOLFBOOT_SELF_HEADER),AARCH641)
      $(error FIPS=1 with WOLFBOOT_SELF_HEADER=1 is not supported on AArch64)
    endif
    # Only the ECDSA object set is wired into the FIPS boundary below. RSA-PSS
    # would additionally need rsa.o inside the boundary and its own CI job.
    ifeq ($(filter $(SIGN),ECC256 ECC384 ECC521),)
      $(error FIPS=1 requires a FIPS-approved ECDSA SIGN (ECC256/ECC384/ECC521, see docs/FIPS.md); got $(SIGN))
    endif
    # The WOLFCRYPT_OBJS := reset below rebuilds ONLY the ECDSA FIPS boundary. It
    # drops the objects the following features add while their -D CFLAGS survive,
    # producing a confusing link error instead of a clear message. The FIPS
    # boundary is ECDSA-only; reject unsupported combinations up front.
    ifneq ($(SIGN_SECONDARY),)
      $(error FIPS=1 does not support hybrid/secondary signatures (SIGN_SECONDARY=$(SIGN_SECONDARY)); see docs/FIPS.md)
    endif
    ifneq ($(strip $(AUX_PK_ALGOS)),)
      $(error FIPS=1 does not support auxiliary public-key algorithms (AUX_PK_ALGOS=$(AUX_PK_ALGOS)); see docs/FIPS.md)
    endif
    # Image encryption uses the module's own AES-CTR (aes.o is inside the
    # boundary below). ChaCha20 and the PKCS#11 cipher are not in the module.
    ifeq ($(ENCRYPT),1)
      ifeq ($(ENCRYPT_PKCS11),1)
        $(error FIPS=1 does not support ENCRYPT_PKCS11 (the cipher runs outside the FIPS module); see docs/FIPS.md)
      endif
      ifeq ($(filter 1,$(ENCRYPT_WITH_AES128) $(ENCRYPT_WITH_AES256)),)
        $(error FIPS=1 with ENCRYPT=1 requires ENCRYPT_WITH_AES128=1 or ENCRYPT_WITH_AES256=1 (ChaCha20 is not in the FIPS module); see docs/FIPS.md)
      endif
    endif
    ifeq ($(WOLFTPM),1)
      $(error FIPS=1 with WOLFTPM is not supported)
    endif
    ifeq ($(WOLFHSM_CLIENT),1)
      $(error FIPS=1 with WOLFHSM_CLIENT is not supported)
    endif
    ifeq ($(WOLFHSM_SERVER),1)
      $(error FIPS=1 with WOLFHSM_SERVER is not supported)
    endif
    # Non-wolfcrypt driver objects are appended to WOLFCRYPT_OBJS too and are
    # likewise dropped by the reset while their src/*.o consumers stay in OBJS
    # (undefined spi_init/spi_xfer/etc. at link). Reject them as well.
    ifeq ($(SPI_FLASH),1)
      $(error FIPS=1 with SPI_FLASH is not supported (driver object dropped by the FIPS WOLFCRYPT_OBJS reset))
    endif
    ifeq ($(QSPI_FLASH),1)
      $(error FIPS=1 with QSPI_FLASH is not supported)
    endif
    ifeq ($(OCTOSPI_FLASH),1)
      $(error FIPS=1 with OCTOSPI_FLASH is not supported)
    endif
    ifeq ($(UART_FLASH),1)
      $(error FIPS=1 with UART_FLASH is not supported)
    endif
    ifeq ($(WOLFCRYPT_TZ_PKCS11),1)
      $(error FIPS=1 with WOLFCRYPT_TZ_PKCS11 (SECURE_PKCS11) is not supported)
    endif
    # M10: SPMATH must be on. The fastmath fallback (SPMATH!=1) defines
    # WC_NO_HARDEN in user_settings.h, disabling the side-channel hardening a
    # FIPS build must keep (it also does ECDSA signing in its CASTs). Shipped
    # FIPS configs set SPMATH=1 (cm4.config, sim-fips.config).
    ifneq ($(SPMATH),1)
      $(error FIPS=1 requires SPMATH=1 (fastmath defines WC_NO_HARDEN, dropping side-channel hardening); see docs/FIPS.md)
    endif
  endif
  CFLAGS+=-DHAVE_FIPS
  # Evaluation "FIPS-ready" bundle by default: -DWOLFBOOT_FIPS_READY defines
  # WOLFSSL_FIPS_READY, which forces HAVE_FIPS_VERSION 7 in settings.h.
  FIPS_READY?=1
  ifeq ($(FIPS_READY),1)
    CFLAGS+=-DWOLFBOOT_FIPS_READY
  else
    # Production/validated-bundle path. wolfBoot builds with
    # -DWOLFSSL_USER_SETTINGS, so settings.h includes only user_settings.h and
    # never the configure-generated wolfssl/options.h where a validated bundle
    # supplies HAVE_FIPS_VERSION. Without WOLFSSL_FIPS_READY it would therefore
    # fall back to FIPS v1 (140-2) silently, so pin the module version
    # explicitly. e.g. FIPS_VERSION=7 for a 140-3 validated bundle.
    ifndef FIPS_VERSION
      $(error FIPS_READY=0 requires FIPS_VERSION=<n> to pin the validated wolfCrypt FIPS module version (e.g. FIPS_VERSION=7); see docs/FIPS.md)
    endif
    # Emit the full MAJOR/MINOR/PATCH triplet. wolfSSL builds
    # WOLFSSL_FIPS_VERSION_CODE from all three (settings.h); emitting only
    # HAVE_FIPS_VERSION leaves MINOR/PATCH at 0, so every FIPS_VERSION_GE(major,
    # minor) gate on a real validated bundle (e.g. 5.2.1) evaluates as n.0.0 and
    # silently mis-versions. MINOR/PATCH default to 0 (matches a bundle whose
    # settings.h pins them to 0); override for a minor/patch-versioned bundle.
    FIPS_VERSION_MINOR ?= 0
    FIPS_VERSION_PATCH ?= 0
    CFLAGS+=-DHAVE_FIPS_VERSION=$(FIPS_VERSION)
    CFLAGS+=-DHAVE_FIPS_VERSION_MINOR=$(FIPS_VERSION_MINOR)
    CFLAGS+=-DHAVE_FIPS_VERSION_PATCH=$(FIPS_VERSION_PATCH)
  endif
  # The FIPS module pulls in libc malloc/printf. On a bare-metal newlib target,
  # stub the syscalls with nosys.specs; the HAL provides a bounded _sbrk so the
  # heap cannot grow into the unverified image (rpi_common.c, zynq.c). This is WRONG for
  # a hosted / glibc-cross toolchain, so make it opt-in per target rather than
  # "every non-sim ARCH" - a new bare-metal FIPS target sets FIPS_NOSYS_SPECS=1.
  FIPS_NOSYS_SPECS ?= 0
  # Seed the DRBG from the module's CPU-jitter entropy source (wolfentropy.c)
  # on targets with no hardware TRNG; the HAL's wolfBoot_fips_seed() reads it.
  FIPS_ENTROPY_MEMUSE ?= 0
  ifeq ($(TARGET),zynq)
    FIPS_ENTROPY_MEMUSE = 1
  endif
  ifeq ($(FIPS_ENTROPY_MEMUSE),1)
    CFLAGS+=-DHAVE_ENTROPY_MEMUSE
  endif
  ifneq ($(filter cm4 cm5 zynq,$(TARGET)),)
    FIPS_NOSYS_SPECS = 1
  endif
  ifeq ($(FIPS_NOSYS_SPECS),1)
    LDFLAGS += --specs=nosys.specs
  endif
  # x86 FSP links no libc: snprintf comes from src/string.c
  ifeq ($(ARCH),x86_64)
    CFLAGS+=-DWOLFBOOT_SNPRINTF
  endif
  WCDIR=$(WOLFBOOT_LIB_WOLFSSL)/wolfcrypt/src
  # ARMv8 assembly is part of the module (processor algorithm acceleration);
  # keep it inside the boundary between wolfcrypt_first.o and wolfcrypt_last.o.
  FIPS_ASM_OBJS :=
  ifeq ($(ARCH),AARCH64)
    ifneq ($(NO_ARM_ASM),1)
      FIPS_ASM_OBJS := \
        $(WCDIR)/cpuid.o \
        $(WCDIR)/port/arm/armv8-aes-asm_c.o \
        $(WCDIR)/port/arm/armv8-sha256-asm_c.o \
        $(WCDIR)/port/arm/armv8-sha512-asm_c.o \
        $(WCDIR)/port/arm/armv8-sha3-asm_c.o \
        $(patsubst %.c,%.o,$(wildcard $(WCDIR)/port/arm/armv8-sha1-asm_c.c)) \
        $(WCDIR)/sp_arm64.o
    endif
  endif
  WOLFCRYPT_OBJS := \
    $(WCDIR)/wolfcrypt_first.o \
    $(WCDIR)/hash.o \
    $(WCDIR)/hmac.o \
    $(WCDIR)/kdf.o \
    $(WCDIR)/pwdbased.o \
    $(WCDIR)/random.o \
    $(if $(filter 1,$(FIPS_ENTROPY_MEMUSE)),$(WCDIR)/wolfentropy.o) \
    $(WCDIR)/sha.o \
    $(WCDIR)/sha256.o \
    $(WCDIR)/sha512.o \
    $(WCDIR)/sha3.o \
    $(WCDIR)/aes.o \
    $(WCDIR)/cmac.o \
    $(WCDIR)/ecc.o \
    $(WCDIR)/sp_int.o \
    $(FIPS_ASM_OBJS) \
    $(WCDIR)/wolfmath.o \
    $(WCDIR)/memory.o \
    $(WCDIR)/wc_port.o \
    $(WCDIR)/logging.o \
    $(WCDIR)/error.o \
    $(WCDIR)/coding.o \
    $(WCDIR)/asn.o \
    $(WCDIR)/wc_encrypt.o \
    $(WCDIR)/fips.o \
    $(WCDIR)/fips_test.o \
    $(WCDIR)/wolfcrypt_last.o
endif

# Production build guard: refuse options that disable or weaken verification
# instead of only warning about them.
ifeq ($(WOLFBOOT_PRODUCTION),1)
  CFLAGS+=-DWOLFBOOT_PRODUCTION
  ifeq ($(SIGN),NONE)
    $(error WOLFBOOT_PRODUCTION=1 forbids SIGN=NONE)
  endif
  ifeq ($(WOLFBOOT_SKIP_BOOT_VERIFY),1)
    $(error WOLFBOOT_PRODUCTION=1 forbids WOLFBOOT_SKIP_BOOT_VERIFY=1)
  endif
  ifeq ($(ALLOW_DOWNGRADE),1)
    $(error WOLFBOOT_PRODUCTION=1 forbids ALLOW_DOWNGRADE=1)
  endif
  ifeq ($(DUALBOOT_ROLLBACK_UNCONFIRMED),1)
    $(error WOLFBOOT_PRODUCTION=1 forbids DUALBOOT_ROLLBACK_UNCONFIRMED=1)
  endif
  ifeq ($(WOLFBOOT_UDS_UID_FALLBACK_FORTEST),1)
    $(error WOLFBOOT_PRODUCTION=1 forbids WOLFBOOT_UDS_UID_FALLBACK_FORTEST=1)
  endif
  ifeq ($(TARGET),zynq)
    ifeq ($(ZYNQMP_SEC_POLICY),)
      $(warning WOLFBOOT_PRODUCTION=1 without ZYNQMP_SEC_POLICY: the eFuse security state is not enforced)
    endif
  endif
endif
