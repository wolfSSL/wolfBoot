# Flash partitions

## Flash memory partitions

To integrate wolfBoot you need to partition the flash into
separate areas (partitions), taking into account the geometry of the flash memory.

Images boundaries **must** be aligned to physical sectors, because the
bootloader erases all the flash sectors before storing a new firmware image, and
swaps the content of the two partitions, one sector at a time.

For this reason, before proceeding with partitioning on a target system, the
following aspects must be considered:

  - BOOT partition and UPDATE partition must have the same size, and be able to contain the running system
    - exception: in monolithic self-update mode the UPDATE partition may be larger than BOOT, see
      `WOLFBOOT_PARTITION_UPDATE_SIZE` in [firmware_update.md](firmware_update.md#independent-partition-sizing)
  - SWAP partition must be as big as the largest sector in both BOOT and UPDATE partition.

The flash memory of the target is partitioned into the following areas:

  - Bootloader partition, at the beginning of the flash, generally very small (16-32KB)
  - Primary slot (BOOT partition) starting at address `WOLFBOOT_PARTITION_BOOT_ADDRESS`
  - Secondary slot (UPDATE partition) starting at address `WOLFBOOT_PARTITION_UPDATE_ADDRESS`
    - both partitions share the same size, defined as `WOLFBOOT_PARTITION_SIZE` (unless
      `WOLFBOOT_PARTITION_UPDATE_SIZE` is set, only allowed in monolithic self-update mode)
  - Swapping space (SWAP partition) starting at address `WOLFBOOT_PARTITION_SWAP_ADDRESS`
    - the swap space size is defined as `WOLFBOOT_SECTOR_SIZE` and must be as big as the
      largest sector used in either BOOT/UPDATE partitions.
  - (Optional) Self-header partition starting at address `WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS`,
    used when `WOLFBOOT_SELF_HEADER=1` is enabled. See [Self-header partition](#self-header-partition) below.

A proper partitioning configuration must be set up for the specific use, by setting
the values for offsets and sizes in [include/target.h](../include/target.h).

### Bootloader partition

This partition is usually very small, and only contains the bootloader code and data.
Public keys pre-authorized during factory image creations are automatically stored
as part of the firmware image.

### Self-header partition

When `WOLFBOOT_SELF_HEADER=1` is enabled, an additional flash region is
reserved for the bootloader's own signed manifest header. This allows
external components (e.g. wolfHSM server, a secure co-processor, etc.) to read
and cryptographically verify the bootloader.

Configuration:

- `WOLFBOOT_PARTITION_SELF_HEADER_ADDRESS` — the flash address for the
  header. **Must be aligned to `WOLFBOOT_SECTOR_SIZE`.**
- `WOLFBOOT_SELF_HEADER_SIZE` — (optional) the erase span at the header
  address. Defaults to `IMAGE_HEADER_SIZE` and must be at least
  `IMAGE_HEADER_SIZE`.
- `SELF_HEADER_EXT=1` — store the self-header in external flash instead
  of internal flash. Requires `EXT_FLASH=1`.

The self-header partition sits alongside the other partitions in the
flash map:

```
  ┌─────────────────────┐
  │  wolfBoot           │
  ├─────────────────────┤  BOOT_ADDRESS
  │  BOOT partition     │
  ├─────────────────────┤  UPDATE_ADDRESS
  │  UPDATE partition   │
  ├─────────────────────┤  SWAP_ADDRESS
  │  SWAP partition     │
  ├─────────────────────┤  SELF_HEADER_ADDRESS
  │  Self-header        │
  └─────────────────────┘
```

The actual placement is flexible — the self-header can be located
anywhere in the flash map as long as it does not overlap with any other
partition and is sector-aligned.

For full details on the self-header feature — including the update flow,
runtime verification API, and factory programming — see
[firmware_update.md](firmware_update.md#self-header-persisting-the-bootloader-manifest).

### BOOT partition

This is the only partition from where it is possible to chain-load and execute a
firmware image. The firmware image must be linked so that its entry-point is at address
`WOLFBOOT_PARTITION_BOOT_ADDRESS + 256`.

### UPDATE partition

The running firmware is responsible for transferring a new firmware image through a secure channel,
and store it in the secondary slot. If an update is initiated, the bootloader will replace or swap
the firmware in the boot partition at the next reboot.


## Partition status and sector flags

Each partition has a one-byte state field and a four-byte trailer magic.
By default each partition holds its own records. `FLAGS_HOME=1` moves the
UPDATE state, magic and sector flags to BOOT. `PARTITION_FLAGS_HOME=1`
moves the UPDATE state and magic to internal BOOT and keeps the sector
flags in external UPDATE.

The following values apply to a swap with the default erase value of `0xFF`.

  - `IMG_STATE_NEW` (0xFF) means no update is pending.
  - `IMG_STATE_UPDATING` (0x70) marks UPDATE for installation in BOOT.
  - `IMG_STATE_FINAL_FLAGS` (0x30) marks the final swap cleanup so wolfBoot can resume it after a reset.
  - `IMG_STATE_TESTING` (0x10) marks the new BOOT image as unconfirmed. A reboot in this state triggers rollback.
  - `IMG_STATE_SUCCESS` (0x00) marks the BOOT image as confirmed.

During a swap, wolfBoot records progress in four bits per sector. Sector 0
uses the low nibble of the first flag byte and sector 1 uses the high nibble.
Further pairs occupy successive bytes at decreasing addresses.

The offsets below are in bytes from the end of the indicated trailer,
before any reserved key, nonce or `TRAILER_SKIP` bytes. Each magic is
the four bytes `BOOT`.

| Field | Default | `FLAGS_HOME=1` | `PARTITION_FLAGS_HOME=1` |
| --- | --- | --- | --- |
| BOOT state | BOOT −5 | BOOT −5 | BOOT −5 |
| BOOT magic | BOOT −4 | BOOT −4 | BOOT −4 |
| UPDATE state | UPDATE −5 | BOOT −13 | BOOT −13 |
| UPDATE magic | UPDATE −4 | BOOT −12 | BOOT −12 |
| Flags for sectors 0 and 1 | UPDATE −6 | BOOT −14 | UPDATE −6 |

With split flags, the five bytes normally used for UPDATE state and magic
remain reserved in UPDATE. Moving the state to BOOT does not increase the
space available for the image.

See [flag placement and power loss](compile.md#store-update-partition-flags-in-a-sector-in-the-boot-partition)
for configuration requirements and rollback limitations.

The trailer sector is erased independently from the image, so it can never hold any part of it,
and the final step of the swap needs one more sector to stage the image tail. For this reason each
partition must be at least two sectors long (three with `NVM_FLASH_WRITEONCE`, which keeps two
copies of the trailer), and the image can use the partition up to the trailer sector(s). The build
fails if `WOLFBOOT_PARTITION_SIZE` is smaller, unless `CUSTOM_PARTITION_TRAILER` is used.

### Custom partition trailer

You can use the `CUSTOM_PARTITION_TRAILER` option to implement your own functions for: `get_trailer_at`, `set_trailer_at` and `set_partition_magic`.
The trailers are then stored outside of the BOOT and UPDATE partitions, so:

 - the image can use the whole partition, which may be a single sector long;
 - triggering an update does not erase anything in the UPDATE partition;
 - at the end of the swap, the bootloader resets the sector flags and the UPDATE state itself.

`set_trailer_at` may be asked to set bits back to 1 (e.g. resetting the flags to `SECT_FLAG_NEW`),
so on flash it has to erase and rewrite the storage where needed. The flash is unlocked when it is called.

To enable:
1) Add `CUSTOM_PARTITION_TRAILER=1` to your `.config` (or `CFLAGS_EXTRA+=-DCUSTOM_PARTITION_TRAILER`,
   in which case also export `CUSTOM_PARTITION_TRAILER=1` when running the `sign` tool, so it allows images as
   large as the partition)
2) Add your own .c file using `OBJS_EXTRA`. For example for your own `src/custom_trailer.c` add this to your `.config`: `OBJS_EXTRA=src/custom_trailer.o`.

STM32F4 provides its own implementation in `hal/stm32f4.c`: the boot and update trailers are stored in
the 16KB flash sectors 1 and 2 (0x08004000 and 0x08008000, overridable with
`STM32F4_TRAILER_BOOT_ADDRESS` / `STM32F4_TRAILER_UPDATE_ADDRESS`), and wolfBoot is linked around them
(`hal/stm32f4-trailer.ld`: vector table in sector 0, code from sector 3). This allows the BOOT and UPDATE
partitions to use the 128KB sectors without wasting one of them for each trailer, see
`config/examples/stm32f407-discovery.config` and `config/examples/stm32f411-blackpill.config`.

## Overview of the content of the FLASH partitions

![wolfBoot partition](png/wolfboot_partition.png)
