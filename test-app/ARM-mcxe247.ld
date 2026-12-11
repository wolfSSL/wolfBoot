/*
 * Linker script for the wolfBoot test application on NXP MCXE247 with the
 * wolfCrypt test and benchmark
 *
 * The application runs from the boot partition after the wolfBoot header.
 * RAM is all of SRAM_U (124 KB): the wolfCrypt test and benchmark need more
 * than the 12 KB of ARM-s32k1xx.ld.
 *
 * SRAM is ECC protected and holds no valid ECC after power-on, and wolfBoot
 * clears only the SRAM it uses itself. The reset handler (APP_RAM_ECC_INIT)
 * clears [_start_ecc_ram, _end_ecc_ram) with word stores before the stack is
 * used, so byte stores and reads of the heap and stack keep the ECC valid.
 */

MEMORY
{
    FLASH (rx)  : ORIGIN = @WOLFBOOT_TEST_APP_ADDRESS@, LENGTH = @WOLFBOOT_TEST_APP_SIZE@
    RAM (rwx)   : ORIGIN = 0x20000000, LENGTH = 0x1F000  /* 124KB SRAM_U */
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
    /* The vector table is used in place, and with 163 interrupts VTOR needs
     * it 1 KB aligned: IMAGE_HEADER_SIZE=1024 */
    ASSERT(_start_text % 1024 == 0,
        "vector table not 1 KB aligned: set IMAGE_HEADER_SIZE=1024")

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
        _end = .;
        _end_bss = .;
        __bss_end__ = .;
    } > RAM
}

/* Partition info for libwolfboot */
_wolfboot_partition_boot_address = @WOLFBOOT_PARTITION_BOOT_ADDRESS@;
_wolfboot_partition_size = @WOLFBOOT_PARTITION_SIZE@;
_wolfboot_partition_update_address = @WOLFBOOT_PARTITION_UPDATE_ADDRESS@;
_wolfboot_partition_swap_address = @WOLFBOOT_PARTITION_SWAP_ADDRESS@;

/* Stack and heap indicators */
_start_heap = _end;
_end_stack = ORIGIN(RAM) + LENGTH(RAM);

/* RAM cleared at reset with APP_RAM_ECC_INIT */
_start_ecc_ram = ORIGIN(RAM);
_end_ecc_ram = ORIGIN(RAM) + LENGTH(RAM);

/* The .data load image is placed by address, so ld does not count it
 * against FLASH */
ASSERT(_stored_data + SIZEOF(.data) <= ORIGIN(FLASH) + LENGTH(FLASH),
    "the .data load image overflows FLASH")

/* Room above .bss for the heap used by printf and for the stack, whose
 * deepest wolfCrypt frames (SP math, benchmark) need about 16 KB */
ASSERT(_end_stack - _end >= 0x8000, "not enough RAM left for heap and stack")
