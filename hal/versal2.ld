/* versal2.ld
 *
 * Linker script for wolfBoot on AMD Versal AI Edge / Prime Gen 2 (VEK385)
 * - DDR boot, Cortex-A78AE
 *
 * The PLM initializes DDR. By default BL31 starts wolfBoot at EL2.
 * With VERSAL2_EL3=1 the PLM starts wolfBoot at EL3. wolfBoot loads BL31,
 * which starts either wolfBoot or the application at EL2.
 *
 * Selected VEK385 example addresses. Check the board's reserved-memory
 * nodes and firmware configuration for the complete map.
 *   0x00000000 - 0x00FFFFFF : PLM (do not use)
 *   0x01000000 - 0x015FFFFF : TF-A reservation including system.dtb
 *   0x01600000 - 0x017FFFFF : BL31 runtime region (MEM_BASE, MEM_SIZE)
 *   0x01800000 - 0x097FFFFF : OP-TEE, if used (do not use)
 *   0x0C000000              : start of RPU6 DDR in the Rev B device tree
 *   0x1F000000              : DTB staging
 *   0x20000000              : staged FIT (wolfBoot header immediately below)
 *   0x24000000              : Linux kernel
 *   0x30000000              : Linux initramfs or bare-metal FIT application
 *   0x40000000 - 0x401FFFFF : wolfBoot (2 MB)
 *
 * OSPI flash layout (MT35XU02GCBA, 256 MB):
 *   0x00000000 - 0x015BFFFF : AMD Image Selector / Recovery / metadata
 *   0x015C0000 - 0x087BFFFF : Bank A (114 MB)
 *     0x015C0000 - 0x01DBFFFF : BOOT.BIN (8 MB reserved; AMD's
 *                               multidomain BOOT.BIN is 5.31 MiB)
 *     0x01DC0000              : wolfBoot BOOT partition (44 MB)
 *     0x049C0000              : wolfBoot UPDATE partition (44 MB)
 *     0x07600000 / 0x07E00000 : DTS boot / update slots
 *   0x08800000 - 0x0F9FFFFF : Bank B (114 MB, AMD)
 *   0x0FA40000               : user scratchpad -> wolfBoot SWAP partition
 *
 * Copyright (C) 2026 wolfSSL Inc.
 */

OUTPUT_FORMAT("elf64-littleaarch64")
OUTPUT_ARCH(aarch64)
ENTRY(_vector_table)

/* Stack and heap sizes - larger for DDR boot */
_HEAP_SIZE = DEFINED(_HEAP_SIZE) ? _HEAP_SIZE : 0x20000;     /* 128KB heap */

_EL0_STACK_SIZE = DEFINED(_EL0_STACK_SIZE) ? _EL0_STACK_SIZE : 0x1000;
_EL1_STACK_SIZE = DEFINED(_EL1_STACK_SIZE) ? _EL1_STACK_SIZE : 0x2000;
/* Primary stack at EL2 */
_EL2_STACK_SIZE = DEFINED(_EL2_STACK_SIZE) ? _EL2_STACK_SIZE : 0x8000;
/* arch.mk reserves 64 KiB when wolfBoot starts at EL3. */
_EL3_STACK_SIZE = DEFINED(_EL3_STACK_SIZE) ? _EL3_STACK_SIZE : 0x1000;

/* Memory region: wolfBoot at WOLFBOOT_ORIGIN with 2 MB allocated. */
MEMORY
{
    DDR (rwx) : ORIGIN = @WOLFBOOT_ORIGIN@, LENGTH = 0x200000
}

/* Sections */
SECTIONS
{
    /* Code section - must start at entry point */
    .text : {
        _start_text = .;

        /* Vector table and startup code MUST be first */
        KEEP (*(.vectors))
        *(.boot)
        *(.text)
        *(.text.*)
        *(.gnu.linkonce.t.*)
        *(.plt)
        *(.gnu_warning)
        *(.gcc_except_table)
        *(.glue_7)
        *(.glue_7t)
        *(.ARM.extab)
        *(.gnu.linkonce.armextab.*)

        . = ALIGN(8);
        _end_text = .;
    } > DDR

    .init (ALIGN(64)) : {
        KEEP (*(.init))
    } > DDR

    .fini (ALIGN(64)) : {
        KEEP (*(.fini))
    } > DDR

    /* Read-only data */
    .rodata : {
        . = ALIGN(64);
        __rodata_start = .;
        *(.rodata)
        *(.rodata.*)
        *(.gnu.linkonce.r.*)
        __rodata_end = .;
    } > DDR

    /* Keystore - public keys for image verification */
    .keystore : {
        . = ALIGN(8);
        *(.keystore)
        . = ALIGN(8);
    } > DDR

    /* Initialized data */
    .data : {
        . = ALIGN(64);
        _start_data = .;
        __data_start = .;
        *(.data)
        *(.data.*)
        *(.gnu.linkonce.d.*)
        *(.jcr)
        *(.got)
        *(.got.plt)
        _end_data = .;
        __data_end = .;
    } > DDR

    .got : {
        *(.got)
    } > DDR

    .got1 : {
        *(.got1)
    } > DDR

    .got2 : {
        *(.got2)
    } > DDR

    /* MMU tables - 4KB aligned for AArch64 */
    .mmu_tbl0 (ALIGN(4096)) : {
        __mmu_tbl0_start = .;
        *(.mmu_tbl0)
        __mmu_tbl0_end = .;
    } > DDR

    .mmu_tbl1 (ALIGN(4096)) : {
        __mmu_tbl1_start = .;
        *(.mmu_tbl1)
        __mmu_tbl1_end = .;
    } > DDR

    .mmu_tbl2 (ALIGN(4096)) : {
        __mmu_tbl2_start = .;
        *(.mmu_tbl2)
        __mmu_tbl2_end = .;
    } > DDR

    .ARM.exidx : {
        __exidx_start = .;
        *(.ARM.exidx*)
        *(.gnu.linkonce.armexidix.*.*)
        __exidx_end = .;
    } > DDR

    /* Small data */
    .sdata : {
        . = ALIGN(64);
        __sdata_start = .;
        *(.sdata)
        *(.sdata.*)
        *(.gnu.linkonce.s.*)
        __sdata_end = .;
    } > DDR

    /* RAM functions section */
    .ramcode : {
        . = ALIGN(8);
        _start_ramcode = .;
        *(.ramcode)
        *(.ramcode.*)
        . = ALIGN(8);
        _end_ramcode = .;
    } > DDR

    /* Small BSS */
    .sbss (NOLOAD) : {
        . = ALIGN(64);
        __sbss_start = .;
        *(.sbss)
        *(.sbss.*)
        *(.gnu.linkonce.sb.*)
        . = ALIGN(64);
        __sbss_end = .;
    } > DDR

    /* Uninitialized data (BSS) */
    .bss (NOLOAD) : {
        . = ALIGN(64);
        __bss_start__ = .;
        _start_bss = .;
        *(.bss)
        *(.bss.*)
        *(.gnu.linkonce.b.*)
        *(COMMON)
        . = ALIGN(64);
        __bss_end__ = .;
        _end_bss = .;
    } > DDR

    /* Heap */
    .heap (NOLOAD) : {
        . = ALIGN(64);
        _heap = .;
        __heap_start = .;
        . += _HEAP_SIZE;
        __heap_end = .;
    } > DDR

    /* Stack - EL2 is primary when booting from BL31 */
    .stack (NOLOAD) : {
        . = ALIGN(64);
        /* Primary stack when wolfBoot starts at EL3. */
        _el3_stack_end = .;
        . += _EL3_STACK_SIZE;
        . = ALIGN(64);
        __el3_stack = .;

        /* EL2 stack - primary execution level */
        _el2_stack_end = .;
        . += _EL2_STACK_SIZE;
        . = ALIGN(64);
        __el2_stack = .;

        /* EL1 stack */
        _el1_stack_end = .;
        . += _EL1_STACK_SIZE;
        . = ALIGN(64);
        __el1_stack = .;

        /* EL0 stack */
        _el0_stack_end = .;
        . += _EL0_STACK_SIZE;
        . = ALIGN(64);
        __el0_stack = .;
    } > DDR

    _end = .;
}

/* Provide symbols for startup code */
PROVIDE(_start_vector = _start_text);
/* Use the EL2 stack as default when entering from BL31 */
PROVIDE(__stack = __el2_stack);
PROVIDE(_stack_base = .);
