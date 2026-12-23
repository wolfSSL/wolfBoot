OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)

MEMORY
{
    FLASH (rx) : ORIGIN = @WOLFBOOT_TEST_APP_ADDRESS@, LENGTH = @WOLFBOOT_TEST_APP_SIZE@
    RAM (rwx)  : ORIGIN = 0x10000000, LENGTH = 512K
}

ENTRY(reset_vector_entry)
SECTIONS
{
    .text :
    {
        _start_text = .;
        KEEP(*(start))
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
        _end_text = .;
    } > FLASH

    .edidx :
    {
        . = ALIGN(4);
        *(.ARM.exidx*)
    } > FLASH

    .data :
    {
        _start_data = .;
        KEEP(*(.data*))
        . = ALIGN(4);
        KEEP(*(.ramcode))
        . = ALIGN(4);
        _end_data = .;
    } > RAM AT> FLASH
    _stored_data = LOADADDR(.data);

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _start_bss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _end_bss = .;
        _end = .;
    } > RAM
}

_stack_top = ORIGIN(RAM) + LENGTH(RAM);

/* The vectors need 32-byte alignment, so the header size must allow it */
ASSERT(_start_text == ORIGIN(FLASH), "image does not start at the payload address")
