/*
 * Linker script for wolfBoot test application on NXP MCXE31B
 *
 * Application runs from boot partition after wolfBoot header
 *
 * RAM: the 64 KB CM7_0 DTCM (0x20000000), which wolfBoot has already
 * ECC-initialized. It also holds the RAM_CODE flash routines.
 */

MEMORY
{
    FLASH (rx)  : ORIGIN = @WOLFBOOT_TEST_APP_ADDRESS@, LENGTH = @WOLFBOOT_TEST_APP_SIZE@
    RAM (rwx)   : ORIGIN = 0x20000000, LENGTH = 0x10000  /* 64 KB DTCM */
}

SECTIONS
{
    .text :
    {
        _start_text = .;
        KEEP(*(.isr_vector))
        *(.text*)
        *(.rodata*)
        *(.init*)
        *(.fini*)
        . = ALIGN(4);
        _end_text = .;
    } > FLASH
    /* The vector table is used in place, and with up to 163 entries VTOR
     * needs it 1 KB aligned: IMAGE_HEADER_SIZE=1024 (mcxe31b.config) */
    ASSERT(_start_text % 1024 == 0,
        "vector table not 1 KB aligned: set IMAGE_HEADER_SIZE=1024")

    /* Placed explicitly so it cannot land after _stored_data as an orphan */
    .keystore :
    {
        . = ALIGN(4);
        KEEP(*(.keystore*))
    } > FLASH

    .edidx :
    {
        . = ALIGN(4);
        *(.ARM.exidx*)
    } > FLASH

    _stored_data = .;

    .data : AT (_stored_data)
    {
        _start_data = .;
        KEEP(*(.data*))
        . = ALIGN(4);
        KEEP(*(.ramcode))
        . = ALIGN(4);
        _end_data = .;
    } > RAM

    .bss (NOLOAD) :
    {
        _start_bss = .;
        __bss_start__ = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _end_bss = .;
        __bss_end__ = .;
        _end = .;
    } > RAM
    . = ALIGN(4);
}

/* Partition info for libwolfboot */
_wolfboot_partition_boot_address = @WOLFBOOT_PARTITION_BOOT_ADDRESS@;
_wolfboot_partition_size = @WOLFBOOT_PARTITION_SIZE@;
_wolfboot_partition_update_address = @WOLFBOOT_PARTITION_UPDATE_ADDRESS@;
_wolfboot_partition_swap_address = @WOLFBOOT_PARTITION_SWAP_ADDRESS@;

/* Stack and heap: the stack grows down from the top of the DTCM into a
 * reserved 16 KB region; the heap (printf) grows up from .bss to the
 * bottom of that region, which _sbrk() does not cross */
_stack_size = 0x4000;
_start_heap = _end;
_end_stack = ORIGIN(RAM) + LENGTH(RAM);
_end_heap = _end_stack - _stack_size;
ASSERT(_end <= _end_heap, "not enough RAM left for the stack")

/* The .data load image is placed by address, so ld does not count it
 * against FLASH */
ASSERT(_stored_data + SIZEOF(.data) <= ORIGIN(FLASH) + LENGTH(FLASH),
    "the .data load image overflows FLASH")
