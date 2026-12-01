/* RAM image for the RP2040 boot ROM USB loader: it starts at its first
 * address, so the entry code goes first. */
MEMORY
{
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 0x10000
}

SECTIONS
{
    .text :
    {
        KEEP(*(.entry))
        *(.text*)
        *(.rodata*)
    } > RAM

    .bss :
    {
        *(.bss*)
        *(COMMON)
    } > RAM
}
