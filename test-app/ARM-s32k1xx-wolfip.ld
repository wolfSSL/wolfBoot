/*
 * Linker script for the wolfBoot test application on NXP S32K148/MCXE247 with wolfIP
 *
 * The application runs from the boot partition after the wolfBoot header.
 * RAM is SRAM_U. The wolfIP stack state (wolfip.o .bss: sockets and their
 * buffers) goes in SRAM_L, which the ENET DMA reaches through its
 * backdoor port. Neither is cached, even with the LMEM code cache on: it
 * caches only Program Flash (region 0), so the DMA stays coherent.
 * The hottest code (memcpy and wolfIP's checksum loop) runs from SRAM_L too
 * (.ramcode_l), so the core fetches it over the code bus while its data
 * accesses use the system bus.
 * RAM_L and RAM stay separate regions, so no object spans 0x20000000:
 * FAST_MEMCPY_UNALIGNED (src/string.c) relies on it.
 *
 * SRAM is ECC protected and holds no valid ECC after power-on. With
 * APP_RAM_ECC_INIT the reset handler clears [_start_ecc_ram, _end_ecc_ram),
 * SRAM_L and SRAM_U including the heap and stack, with word stores before the
 * stack is used. This keeps the ECC valid and the ERM free of error events,
 * and zeroes the SRAM_L section, which is not part of .bss; without it the
 * reset handler zeroes that section itself.
 */

MEMORY
{
    FLASH (rx)  : ORIGIN = @WOLFBOOT_TEST_APP_ADDRESS@, LENGTH = @WOLFBOOT_TEST_APP_SIZE@
    RAM_L (rwx) : ORIGIN = 0x1FFE0000, LENGTH = 0x20000  /* 128KB SRAM_L */
    RAM (rwx)   : ORIGIN = 0x20000000, LENGTH = 0x1F000  /* 124KB SRAM_U */
}

SECTIONS
{
    /* Hot code run from SRAM_L, which the core fetches over its code bus in
     * parallel with its data accesses (code in SRAM_U shares the system bus
     * with the data). It comes first so that these input sections are taken
     * before the .text* rule below; its load image follows .edidx in flash
     * and is copied at reset (APP_RAMCODE_L). */
    .ramcode_l : AT (_stored_ramcode_l)
    {
        . = ALIGN(4);
        _start_ramcode_l = .;
        KEEP(*string.o(.ramcode))
        _start_ramcode_l_csum = .;
        *wolfip.o(.text.csum_add)
        _end_ramcode_l_csum = .;
        . = ALIGN(4);
        _end_ramcode_l = .;
    } > RAM_L
    /* Both rules can match nothing without an error: memcpy needs string.o
     * built with RAM_CODE and __WOLFBOOT, and csum_add (static) could be
     * inlined */
    ASSERT(memcpy >= _start_ramcode_l && memcpy < _start_ramcode_l_csum,
        "memcpy is not in .ramcode_l")
    ASSERT(_end_ramcode_l_csum > _start_ramcode_l_csum,
        "wolfIP csum_add is not in .ramcode_l")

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
     * it 1 KB aligned: IMAGE_HEADER_SIZE=1024 (mcxe247.config) */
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

    _stored_ramcode_l = ALIGN(4);

    _stored_data = _stored_ramcode_l + SIZEOF(.ramcode_l);

    .data : AT (_stored_data)
    {
        _start_data = .;
        KEEP(*(.data*))
        . = ALIGN(4);
        KEEP(*(.ramcode))
        . = ALIGN(4);
        _end_data = .;
    } > RAM

    /* wolfIP stack state: zeroed at reset (startup_arm.c) */
    .bss_sram_l (NOLOAD) :
    {
        . = ALIGN(16);
        _start_bss_sram_l = .;
        *wolfip.o(.bss .bss.* COMMON)
        . = ALIGN(4);
        _end_bss_sram_l = .;
    } > RAM_L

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
_start_ecc_ram = ORIGIN(RAM_L);
_end_ecc_ram = ORIGIN(RAM) + LENGTH(RAM);

/* The load images after .text are placed by address, so ld does not count
 * them against FLASH */
ASSERT(_stored_data + SIZEOF(.data) <= ORIGIN(FLASH) + LENGTH(FLASH),
    "the .ramcode_l and .data load images overflow FLASH")

/* Keep room above .bss for the stack and the heap used by printf */
ASSERT(_end_stack - _end >= 0x2000, "not enough RAM left for the stack")
