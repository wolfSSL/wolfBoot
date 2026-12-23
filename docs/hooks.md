# Hooks

wolfBoot provides a hooks framework that allows users to inject custom logic at
well-defined points in the boot process without modifying wolfBoot source code.
Each hook is independently enabled via its own build-time macro and compiled in
from a single user-provided source file.

Typical use cases include board-specific hardware setup not covered in the
default HAL, debug logging, watchdog management, setting a safe state on boot
failure, etc.

## Available Hooks

| Hook | Macro | Signature | When Called |
|------|-------|-----------|------------|
| Preinit | `WOLFBOOT_HOOK_LOADER_PREINIT` | `void wolfBoot_hook_preinit(void)` | Before `hal_init()` in the loader |
| Postinit | `WOLFBOOT_HOOK_LOADER_POSTINIT` | `void wolfBoot_hook_postinit(void)` | After all loader initialization, just before `wolfBoot_start()` |
| Preboot | `WOLFBOOT_HOOK_PREBOOT` | `void wolfBoot_hook_preboot(struct wolfBoot_image *boot_img)` | After verification, immediately **before** `hal_prepare_boot()` |
| Boot | `WOLFBOOT_HOOK_BOOT` | `void wolfBoot_hook_boot(struct wolfBoot_image *boot_img)` | After `hal_prepare_boot()` but before `do_boot()` |
| Panic | `WOLFBOOT_HOOK_PANIC` | `void wolfBoot_hook_panic(void)` | Inside `wolfBoot_panic()`, before halt |
| Stage 1 pre-memory (x86 FSP) | `WOLFBOOT_HOOK_STAGE1_PREMEM` | `int wolfBoot_hook_stage1_premem(struct wolfBoot_hook_ctx *ctx)` | Stage 1, in cache-as-RAM, before FSP-M |
| Stage 1 post-memory (x86 FSP) | `WOLFBOOT_HOOK_STAGE1_POSTMEM` | `int wolfBoot_hook_stage1_postmem(struct wolfBoot_hook_ctx *ctx)` | Stage 1, right after FSP-M trained DRAM |
| P-BIT (x86 FSP) | `WOLFBOOT_HOOK_PBIT` | `int wolfBoot_hook_pbit(struct wolfBoot_hook_ctx *ctx)` | After postinit (FSP-S and TPM up), before `wolfBoot_start()` |
| Payload unwrap | `WOLFBOOT_HOOK_PAYLOAD_UNWRAP` | `int wolfBoot_hook_payload_unwrap(const uint8_t *img, uint32_t img_sz, uint32_t *off, uint32_t *sz)` | x86 FSP disk boot only: after a slot's image is verified, before it is selected to boot |

## Boot Flow

The following diagram shows where each hook fires in the wolfBoot boot sequence:

```
loader main()
  |
  +-- [HOOK: wolfBoot_hook_preinit()]     <-- WOLFBOOT_HOOK_LOADER_PREINIT
  |
  +-- hal_init()
  +-- other initialization...
  |
  +-- [HOOK: wolfBoot_hook_postinit()]    <-- WOLFBOOT_HOOK_LOADER_POSTINIT
  |
  +-- wolfBoot_start()
        |
        +-- (image verification, update logic)
        |     |
        |     +-- [HOOK: wolfBoot_hook_payload_unwrap()] <-- WOLFBOOT_HOOK_PAYLOAD_UNWRAP (x86 FSP disk boot)
        |
        +-- [HOOK: wolfBoot_hook_preboot()] <-- WOLFBOOT_HOOK_PREBOOT
        |
        +-- hal_prepare_boot()
        |
        +-- [HOOK: wolfBoot_hook_boot()]  <-- WOLFBOOT_HOOK_BOOT
        |
        +-- do_boot()

wolfBoot_panic()  (called on any fatal error)
  |
  +-- [HOOK: wolfBoot_hook_panic()]      <-- WOLFBOOT_HOOK_PANIC
  |
  +-- halt / infinite loop
```

## Build Configuration

First, enable hooks in your `.config`:

```makefile
# Path to a single .c file containing your hook implementations
WOLFBOOT_HOOKS_FILE=path/to/my_hooks.c

# Enable individual hooks (each is independent)
WOLFBOOT_HOOK_LOADER_PREINIT=1
WOLFBOOT_HOOK_LOADER_POSTINIT=1
WOLFBOOT_HOOK_PREBOOT=1
WOLFBOOT_HOOK_BOOT=1
WOLFBOOT_HOOK_PANIC=1
WOLFBOOT_HOOK_PAYLOAD_UNWRAP=1
```

Or pass them on the `make` command line:

```bash
make WOLFBOOT_HOOKS_FILE=my_hooks.c WOLFBOOT_HOOK_LOADER_PREINIT=1
```

## Notes

- `WOLFBOOT_HOOKS_FILE` tells the build system to compile and link your hooks
  source file. The resulting object file is added to the wolfBoot binary.
- Hook prototypes are declared in `include/hooks.h`.
- On targets with a separate first stage loader (x86 FSP stage 1), hooks run
  only in the main wolfBoot image; stage 1 is built without them.
- Each hook is independently enabled. You only need to implement the hooks you
  wish to enable in your build. Additionally, all hooks are optional. If no
  `WOLFBOOT_HOOK_*` macros are defined, the boot flow is unchanged.
- The preinit hook runs before any hardware initialization. Be careful to only
  use functionality that does not depend on `hal_init()` having been called.
- The boot hook receives a pointer to the verified `wolfBoot_image` struct,
  allowing inspection of firmware version, type, and other metadata before boot.
- The preboot hook gets the same struct but fires on the other side of `hal_prepare_boot()`, where a port tears the environment down for handoff: flushing or disabling caches, disabling the MMU (`hal/cm4.c`), leaving 4-byte flash addressing (`hal/zynq.c`). Anything touching DMA, a live MMU mapping or external flash belongs in the preboot hook; use the boot hook only for the last thing before `do_boot()`.
- On `MMU` / `WOLFBOOT_FDT` builds, `wolfBoot_get_dts_address()` returns the device tree wolfBoot is about to pass to the OS, or `NULL`. It is published just before the preboot hook, so it is only meaningful from there on. Parse it with the `fdt_*` API in `include/fdt.h`; `fdt_get_alias()` and `fdt_get_reg()` turn a board label into a peripheral base address.
- The panic hook fires inside `wolfBoot_panic()` just before the system halts.
  Use it to set the system to a safe state, log errors, toggle GPIOs, notify
  external systems, etc.
- **Note (WOLFBOOT_ARMORED):** When armored glitch protection is enabled, the
  panic hook is called on a best-effort basis before the glitch-hardened halt
  loop. The hook itself is not glitch-protected — a fault during the hook call
  could skip it entirely. The halt loop remains hardened regardless.

## P-BIT/POST hooks on x86 FSP

The x86 FSP targets (`nai_68int6`, `kontron_vx3060_s2`, `x86_fsp_qemu`) have three more hooks for a power-on built-in test suite. Each receives a `struct wolfBoot_hook_ctx` and returns `WOLFBOOT_HOOK_CONTINUE`, `WOLFBOOT_HOOK_HALT` (wolfBoot runs the panic hook, if enabled, and stops without booting) or `WOLFBOOT_HOOK_RESET` (cold reset). A reset or halt from the post-memory or P-BIT hook after FSP-M used cached training data (`FSP_NVS_CACHE=1`) discards that data, so the next boot trains from scratch.

```
stage 1 start()
  +-- post_temp_ram_init_cb()             (cache-as-RAM, UART, TCO halted)
  +-- reset reason read
  +-- [HOOK: wolfBoot_hook_stage1_premem()]   <-- WOLFBOOT_HOOK_STAGE1_PREMEM
  +-- FSP-M (DRAM training), then the reset status is cleared
  +-- [HOOK: wolfBoot_hook_stage1_postmem()]  <-- WOLFBOOT_HOOK_STAGE1_POSTMEM
  +-- stage 2 copied to DRAM, verified, started
stage 2 main()
  +-- hal_init() (FSP-S, PCI), TPM
  +-- [HOOK: wolfBoot_hook_postinit()]
  +-- [HOOK: wolfBoot_hook_pbit()]             <-- WOLFBOOT_HOOK_PBIT
  +-- wolfBoot_start() (load, verify, boot)
```

The context carries:

- `reset`: the reset cause, read in stage 1 before FSP-M when any of these three hooks is enabled (without them the reset status is not touched). The status bits are cleared only after FSP-M succeeds, so when FSP-M asks for a reset during training the cause is still there on the next pass, together with the host or global reset FSP-M caused. `flags` holds the decoded `WOLFBOOT_RESET_*` bits (power failure, watchdog, global, host, thermal, RTC power lost); `raw[]` holds the status registers as read. On Tiger Lake these are PMC `GEN_PMCON_A`, `GEN_PMCON_B`, `GBLRST_CAUSE0`, `GBLRST_CAUSE1`, then `TCO1_STS | TCO2_STS << 16`, then `HPR_CAUSE0`. `WOLFBOOT_RESET_WATCHDOG` is a TCO watchdog expiry: `HPR_CAUSE0` bit 6 (what the 68INT6H latches; its TCO status registers read 0 after the reset) or `TCO2_STS` SECOND_TO. The TCO timer only runs when the target is built with `FSP_TCO_TIMER=1`. `HPR_CAUSE0` holds the cause of the last host reset only, so a reset FSP-M requests in the same boot replaces it. `GBLRST_CAUSE0/1` and `HPR_CAUSE0` are read but not written. A board adds its own source (a CPLD or external watchdog) by defining `hal_reset_reason_board()`, which runs in stage 1 after the SoC registers are read and may set bits 16-31 of `flags` and `raw[6]`, and `hal_reset_reason_board_clear()`, which runs once FSP-M succeeds. Both run in stage 1, which links a stub HAL instead of the board HAL, so define them in `WOLFBOOT_HOOKS_FILE` with a stage 1 hook (or the panic hook) enabled.
- `boot_flags`: `WOLFBOOT_BOOT_FAST_MEMINIT` when FSP-M reused cached training data (`FSP_NVS_CACHE=1`) instead of training.
- `bit_status`: free for the hooks. It is carried from the stage 1 hooks to the P-BIT hook.
- `hob_list`: the FSP HOB list, `NULL` in the pre-memory hook.

`wolfBoot_mem_test_ranges(ctx, cb, arg)` calls `cb` for each range of system memory the hook may overwrite at the point it runs: the HOB system memory between 1 MB and 4 GB, less the HOB list and every memory allocation HOB, and in stage 2 less the wolfBoot image, FSP-S and everything from TOLUM up (stack, stage 2 parameters, page tables). Memory above 4 GB is not mapped in either stage and is not offered.

Things to know when writing the hooks:

- `WOLFBOOT_HOOKS_FILE` is built twice when a stage 1 hook is enabled: 32-bit for stage 1 and 64-bit for stage 2 on `64BIT=1` targets. Stage 1 code can only call what stage 1 links (`wolfBoot_printf`, `pci_config_*`, `mmio_*`, `io_*`, the HOB helpers).
- The stage 1 hooks run on the cache-as-RAM stack, which is small (`FSP_M_CAR_MEM_SIZE`), and before stage 1 sets up its `.data` and `.bss` (placed in DRAM from 1 MB): keep buffers small and do not use writable static or global variables. Pass results on in `bit_status`.
- In the stage 1 post-memory hook DRAM is not yet cached, so a full pattern test is slow; test a subset there and the rest from the P-BIT hook or from the OS.

```c
#include "hooks.h"
#include "printf.h"

static int ram_test(uint64_t start, uint64_t len, void *arg)
{
    /* write patterns, read back, record failures in *arg */
    return 0;
}

int wolfBoot_hook_stage1_postmem(struct wolfBoot_hook_ctx *ctx)
{
    uint32_t fail = 0;

    if (ctx->reset.flags & WOLFBOOT_RESET_WATCHDOG)
        wolfBoot_printf("last reset was the watchdog\r\n");
    wolfBoot_mem_test_ranges(ctx, ram_test, &fail);
    ctx->bit_status |= fail;
    return fail ? WOLFBOOT_HOOK_HALT : WOLFBOOT_HOOK_CONTINUE;
}
```

## Payload Unwrap: Booting a Custom Image Format (x86 FSP)

Some products ship the OS as an ELF (or Linux bzImage) wrapped in their own container: a vendor header with a magic, a version and metadata, followed by the image and sometimes a trailer. The payload unwrap hook boots such a container without changing the wolfBoot signing tools or the image format.

How it works:

- The whole container is signed as-is with `tools/keytools/sign`, like any other payload, and written to the boot partition.
- wolfBoot verifies the integrity and signature of the container as usual. With measured boot, the OS PCR covers the whole signed container.
- Once a slot's container passes the integrity and signature checks, wolfBoot calls `wolfBoot_hook_payload_unwrap()` with the verified container and its size.
- The hook parses the vendor header and returns 0 with the offset and size of the bootable image inside the container, or non-zero to refuse it.
- wolfBoot checks that the reported range is non-empty and lies entirely inside the verified payload. A refused container, or a range outside it, fails the slot like a bad signature (`Payload unwrap failed for P:A`): the other slot is tried, under the same downgrade rule, and the anti-rollback floor never records the refused image.
- At handoff wolfBoot moves the inner image to the start of the load buffer and boots it through the normal ELF / Multiboot2 or Linux path. The payload loaders are enabled as for an unwrapped image: `ELF=1` for an ELF, as in the example config, and `LINUX_PAYLOAD=1` for a bzImage.

The hook only ever sees authenticated bytes, and it cannot point the loader outside them: it reports an offset and a size, never a pointer. The root of trust stays the wolfBoot signature.

Notes:

- Only the x86 FSP disk boot (`src/update_disk.c`) calls this hook; enabling it on another target is a build error, and so is enabling it with `SIGN=NONE` or `WOLFBOOT_SKIP_BOOT_VERIFY=1`, since the hook must only see authenticated bytes.
- The hook runs in stage 2, after FSP-S and the disk unlock. It may be called for more than one slot in a boot.
- The preboot and boot hooks run before the move: their `wolfBoot_image` still describes the whole container, vendor header included.
- To boot both wrapped and plain images, return 0 with `*off = 0` and `*sz = img_sz` when the magic does not match.

### Worked example

`tools/x86_fsp/payload_container/` holds a complete example to adapt:

- `payload_unwrap_hook.c`: a hook for a simple container (`WPCT` magic, version, header size, payload size and type, vendor metadata up to the header size, optional trailer).
- `wrap_payload.py`: builds that container from an ELF or bzImage.

Wrap, sign and build:

```bash
python3 tools/x86_fsp/payload_container/wrap_payload.py \
    --header-size 64 image.elf image_wrapped.bin
tools/keytools/sign --ecc256 --sha256 image_wrapped.bin \
    wolfboot_signing_private_key.der 1
make WOLFBOOT_HOOKS_FILE=tools/x86_fsp/payload_container/payload_unwrap_hook.c \
    WOLFBOOT_HOOK_PAYLOAD_UNWRAP=1
```

To support your own format, replace the parser in `payload_unwrap_hook.c`: check your magic and version, bound every length field against `img_sz` without overflow, and return the offset and size of the inner image. The vendor header can carry anything; if it holds its own hash or version, the hook may check those too, but they are not needed for secure boot.

`config/examples/x86_fsp_qemu_unwrap.config` and `tools/scripts/x86_fsp/qemu/test_qemu.sh -u` boot a wrapped test application in QEMU and check that a validly signed container with a wrong magic is refused and the other slot boots. The `unit-update-disk-fsp-unwrap` unit test (`tools/unit-tests/unit-update-disk-fsp.c`) covers the bounds check, the slot fallback and the example parser.
