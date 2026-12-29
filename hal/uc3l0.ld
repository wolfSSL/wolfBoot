OUTPUT_FORMAT("elf32-avr32", "elf32-avr32", "elf32-avr32")
OUTPUT_ARCH(avr32:uc)
ENTRY(_start)

MEMORY
{
    FLASH (rx) : ORIGIN = @WOLFBOOT_ORIGIN@, LENGTH = @BOOTLOADER_PARTITION_SIZE@
    /* Do not use 0x0 RAM base, as it will fail NULL checks */
    RAM (rwx)  : ORIGIN = 0x00000008, LENGTH = 16K - 8
}

SECTIONS
{
    .text :
    {
        _start_text = .;
        KEEP(*(.reset))
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH

    /* EVBA must be 512-byte aligned. A separate output section keeps that
     * alignment off .text, which has to start at ORIGIN. */
    .exception : ALIGN(0x200)
    {
        KEEP(*(.exception))
        . = ALIGN(4);
        _end_text = .;
    } > FLASH

    .keystore :
    {
        . = ALIGN(4);
        KEEP(*(.keystore))
        . = ALIGN(4);
    } > FLASH

    _data_lma = .;
    .data : AT (_data_lma)
    {
        _data = .;
        *(.data*)
        *(.ramcode*)
        . = ALIGN(4);
        _edata = .;
    } > RAM

    .bss (NOLOAD) :
    {
        _bss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
        _end = .;
    } > RAM

    _estack = ORIGIN(RAM) + LENGTH(RAM);
    _stack_size = _estack - _ebss;
    ASSERT(_stack_size >= 0x1000, "less than 4 KB of SRAM left for the stack")
    ASSERT(_data_lma + SIZEOF(.data) <= ORIGIN(FLASH) + LENGTH(FLASH),
           "wolfBoot does not fit in BOOTLOADER_PARTITION_SIZE")
}

PROVIDE(_start_heap = _end);
PROVIDE(_end_stack = _estack);
