/* boot_arm.c
 *
 * Copyright (C) 2026 wolfSSL Inc.
 *
 * This file is part of wolfBoot.
 *
 * wolfBoot is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * wolfBoot is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
 */

#include <stdint.h>

#include "image.h"
#include "loader.h"
#include "printf.h"
#include "wolfboot/wolfboot.h"
#include "hal.h"

extern unsigned int _start_text;
extern unsigned int _stored_data;
extern unsigned int _start_data;
extern unsigned int _end_data;
extern unsigned int _start_bss;
extern unsigned int _end_bss;

extern uint32_t *END_STACK;

#ifndef WOLFBOOT_UNIT_TEST_MPU
extern void main(void);
#endif
#ifdef TARGET_va416x0
extern void SysTick_Handler(void);
#endif

#ifndef WOLFBOOT_NO_MPU

#ifndef MPU_BASE
#define MPU_BASE (0xE000ED90)
#endif
#define MPU_TYPE            *((volatile uint32_t *)(MPU_BASE + 0x00))
#define MPU_CTRL            *((volatile uint32_t *)(MPU_BASE + 0x04))
#define MPU_RNR             *((volatile uint32_t *)(MPU_BASE + 0x08))
#define MPU_RBAR            *((volatile uint32_t *)(MPU_BASE + 0x0C))
#define MPU_RASR            *((volatile uint32_t *)(MPU_BASE + 0x10))

#define MPU_RASR_ENABLE             (1 << 0)
#define MPU_RASR_ATTR_XN            (1 << 28)
#define MPU_RASR_ATTR_AP            (7 << 24)
#define MPU_RASR_ATTR_AP_PNO_UNO    (0 << 24)
#define MPU_RASR_ATTR_AP_PRW_UNO    (1 << 24)
#define MPU_RASR_ATTR_AP_PRW_URO    (2 << 24)
#define MPU_RASR_ATTR_AP_PRW_URW    (3 << 24)
#define MPU_RASR_ATTR_AP_PRO_UNO    (5 << 24)
#define MPU_RASR_ATTR_AP_PRO_URO    (6 << 24)
#define MPU_RASR_ATTR_TEX           (7 << 19)
#define MPU_RASR_ATTR_S             (1 << 18)
#define MPU_RASR_ATTR_C             (1 << 17)
#define MPU_RASR_ATTR_B             (1 << 16)
#define MPU_RASR_ATTR_SCB           (7 << 16)

static int mpu_is_on = 0;

static void mpu_setaddr(int region, uint32_t addr)
{
    MPU_RNR = region;
    MPU_RBAR = addr;
}

static void mpu_setattr(int region, uint32_t attr)
{
    MPU_RNR = region;
    MPU_RASR = attr;
}

static void mpu_on(void)
{
    if (mpu_is_on)
        return;
    if (MPU_TYPE == 0)
        return;
    MPU_CTRL = 1;
    mpu_is_on = 1;
}

#define MPUSIZE_8K      (0x0c << 1)
#define MPUSIZE_16K     (0x0d << 1)
#define MPUSIZE_32K     (0x0e << 1)
#define MPUSIZE_64K     (0x0f << 1)
#define MPUSIZE_128K    (0x10 << 1)
#define MPUSIZE_256K    (0x11 << 1)
#define MPUSIZE_512K    (0x12 << 1)
#define MPUSIZE_1M      (0x13 << 1)
#define MPUSIZE_2M      (0x14 << 1)
#define MPUSIZE_4M      (0x15 << 1)
#define MPUSIZE_8M      (0x16 << 1)
#define MPUSIZE_16M     (0x17 << 1)
#define MPUSIZE_32M     (0x18 << 1)
#define MPUSIZE_64M     (0x19 << 1)
#define MPUSIZE_128M    (0x1a << 1)
#define MPUSIZE_256M    (0x1b << 1)
#define MPUSIZE_512M    (0x1c << 1)
#define MPUSIZE_1G      (0x1d << 1)
#define MPUSIZE_4G      (0x1f << 1)
#define MPUSIZE_ERR     (0xff << 1)

static uint32_t mpusize(uint32_t size)
{
    uint32_t rasr = MPUSIZE_8K;
    uint32_t limit = (8 * 1024);

    while ((size > limit) && (limit < (128 * 1024 * 1024))) {
        limit <<= 1;
        rasr += 2;
    }

    if (size <= limit)
        return rasr;

    return MPUSIZE_ERR;
}

static void mpu_init(void)
{
    uint32_t wolfboot_flash_size = (uint32_t)&_stored_data -
                                   (uint32_t)&_start_text;
    uint32_t wolfboot_mpusize;
    uint32_t ram_base = (uint32_t)(&_start_data);
    uint32_t flash_base = (uint32_t)(&_start_text);
    if (MPU_TYPE == 0)
        return;

    /* Read access to address space with XN */
    mpu_setaddr(0, 0);
    mpu_setattr(0, MPUSIZE_4G | MPU_RASR_ENABLE | MPU_RASR_ATTR_SCB |
        MPU_RASR_ATTR_AP_PRW_UNO | MPU_RASR_ATTR_XN);

    wolfboot_mpusize = mpusize(wolfboot_flash_size);
    if (wolfboot_mpusize == MPUSIZE_ERR)
        return;

    /* wolfBoot .text section in flash memory (exec OK) */
    mpu_setaddr(1, flash_base);
    mpu_setattr(1, wolfboot_mpusize | MPU_RASR_ENABLE | MPU_RASR_ATTR_SCB |
        MPU_RASR_ATTR_AP_PRW_UNO);

    /* Data in RAM */
    mpu_setaddr(2, ram_base);

    mpu_setattr(2, MPUSIZE_64K | MPU_RASR_ENABLE | MPU_RASR_ATTR_SCB |
        MPU_RASR_ATTR_AP_PRW_UNO
    #ifndef RAM_CODE
        | MPU_RASR_ATTR_XN
    #endif
    );

    /* Peripherals 0x40000000:0x5FFFFFFF (512MB)*/
    mpu_setaddr(5, 0x40000000);
    mpu_setattr(5, MPUSIZE_512M | MPU_RASR_ENABLE | MPU_RASR_ATTR_S |
        MPU_RASR_ATTR_B | MPU_RASR_ATTR_AP_PRW_UNO | MPU_RASR_ATTR_XN);

    /* External peripherals 0xA0000000:0xCFFFFFFF (1GB)*/
    mpu_setaddr(6, 0xA0000000);
    mpu_setattr(6, MPUSIZE_1G | MPU_RASR_ENABLE | MPU_RASR_ATTR_S |
        MPU_RASR_ATTR_B | MPU_RASR_ATTR_AP_PRW_UNO | MPU_RASR_ATTR_XN);

    /* System control 0xE0000000:0xEFFFFFFF (256M) */
    mpu_setaddr(7, 0xE0000000);
    mpu_setattr(7, MPUSIZE_256M | MPU_RASR_ENABLE | MPU_RASR_ATTR_S |
        MPU_RASR_ATTR_B | MPU_RASR_ATTR_AP_PRW_UNO | MPU_RASR_ATTR_XN);
    mpu_on();
}

static void RAMFUNCTION mpu_off(void)
{
    mpu_is_on = 0;
    MPU_CTRL = 0;
}
#else
#define mpu_init() do{}while(0)
#define mpu_off() do{}while(0)
#endif /* !WOLFBOOT_NO_MPU */

#ifndef WOLFBOOT_UNIT_TEST_MPU
/* The remainder of this file is Cortex-M/-R reset/boot code that relies on
 * ARM inline assembly and therefore cannot be compiled for the host. The MPU
 * size helpers above are pure arithmetic and are exercised by the host unit
 * test tools/unit-tests/unit-mpusize.c, which defines WOLFBOOT_UNIT_TEST_MPU. */

#ifdef CORTEX_R5
#define MINITGCR   ((volatile uint32_t *)0xFFFFFF5C)
#define MSINENA    ((volatile uint32_t *)0xFFFFFF60)
#define MSTCGSTAT  ((volatile uint32_t *)0xFFFFFF68)

#define MINIDONE_FLAG  0x0100

asm(
        " .global __STACK_END\n"
        "_c_int00:\n"
        "  movw sp, __STACK_END\n"
        "  movt sp, __STACK_END\n"
        "  b isr_reset\n"
        );
#endif

#if defined(TARGET_stm32h7) && defined(PWR_SUPPLY_CONFIG) && \
    defined(WOLFBOOT_RAM_ECC_INIT)
#error "PWR_SUPPLY_CONFIG and WOLFBOOT_RAM_ECC_INIT both replace isr_reset"
#endif

#if defined(TARGET_stm32n6)
/* Naked Reset entry: STM32N6 Boot ROM jumps to FSBL without re-loading MSP
 * from the FSBL vector table. We'd run on Boot ROM's tiny stack (around
 * 0x34103000) instead of our own (END_STACK ~ 0x341c0400). Set VTOR to
 * our vector base, reload MSP from word 0 of that table, then tail-call
 * into isr_reset_c. Must be naked so no `push` runs on Boot ROM's stack. */
extern void isr_reset_c(void);
#define WB_STR2(x) #x
#define WB_STR(x) WB_STR2(x)
__attribute__((naked, used, noreturn))
void isr_reset(void)
{
    __asm__ volatile(
        "ldr r0, =" WB_STR(WOLFBOOT_ORIGIN) "\n\t" /* wolfBoot vector base */
        "ldr r1, =0xE000ED08\n\t"               /* SCB->VTOR */
        "str r0, [r1]\n\t"                      /* SCB->VTOR = base */
        "dsb sy\n\t"
        "isb sy\n\t"
        "ldr r0, [r0]\n\t"                      /* r0 = *base = initial MSP */
        "msr msp, r0\n\t"
        "isb sy\n\t"
        "b isr_reset_c\n\t"                     /* continue with normal init */
        );
}
void isr_reset_c(void)
#elif defined(WOLFBOOT_RAM_ECC_INIT)
/* ECC SRAM words not written since power-on hold no valid ECC. Depending on
 * the part, accessing them faults or records an ECC error event. Clear
 * [_start_ecc_ram, _end_ecc_ram) with word stores before the stack is used so
 * the ECC is valid. Must be naked: nothing may touch RAM before the loop. */
extern void isr_reset_c(void);
__attribute__((naked, used, noreturn))
void isr_reset(void)
{
    __asm__ volatile(
        "ldr r0, =_start_ecc_ram\n\t"
        "ldr r1, =_end_ecc_ram\n\t"
        "movs r2, #0\n\t"
        "1:\n\t"
        "cmp r0, r1\n\t"
        "bhs 2f\n\t"
        "str r2, [r0], #4\n\t"
        "b 1b\n\t"
        "2:\n\t"
        "b isr_reset_c\n\t"
        );
}
void isr_reset_c(void)
#elif defined(TARGET_xmc5200)
/* isr_reset in hal/xmc5200.c initializes the SRAM ECC, then branches here */
void isr_reset(void);
void isr_reset_c(void)
#elif defined(TARGET_stm32h7) && defined(PWR_SUPPLY_CONFIG)
/* isr_reset in hal/stm32h7.c selects the supply, then branches here */
void isr_reset(void);
void isr_reset_c(void)
#else
void isr_reset(void)
#endif
{
    register unsigned int *src, *dst;
#if defined(TARGET_kinetis)
    /* Immediately disable Watchdog after boot */
    /*  Write Keys to unlock register */
    *((volatile unsigned short *)0x4005200E) = 0xC520;
    *((volatile unsigned short *)0x4005200E) = 0xD928;
    /* disable watchdog via STCTRLH register */
    *((volatile unsigned short *)0x40052000) = 0x01D2u;
#endif

    /* init stack pointers and SRAM */
#ifdef CORTEX_R5
    /* 2.2.4.2 Auto-Initialization of On-Chip SRAM Modules */
    /* 1. Set memory self-init */
    *MINITGCR = 0xA;
    *MSTCGSTAT = 0;
    /* 2. enable self-init for L2 SRAM (see Table 2-7 of TRM) */
    *MSINENA = 0x1;
    /* 3-5. wait to complete */
    while ( (*MSTCGSTAT & MINIDONE_FLAG) != MINIDONE_FLAG)
        ;
    /* set opposite bit pattern to maximize not setting incorrectly (2.5.1.21 note) */
    *MINITGCR = 0x5;
    /* Clear global stat */
    *MSTCGSTAT = 0;

    /* init stack pointers */

    asm(
            " cps   #0x1f\n"
            "  movw sp, __STACK_END\n"
            "  movt sp, __STACK_END\n"
            );
#endif

    /* Copy the .data section from flash to RAM. */
    src = (unsigned int *) &_stored_data;
    dst = (unsigned int *) &_start_data;
    while (dst < (unsigned int *)&_end_data) {
        *dst = *src;
        dst++;
        src++;
    }

    /* Initialize the BSS section to 0 */
    dst = &_start_bss;
    while (dst < (unsigned int *)&_end_bss) {
        *dst = 0U;
        dst++;
    }

#if defined(TARGET_stm32n6) || defined(TARGET_lpc55s69)
    /* Set MSPLIM so a stack overflow generates a clean UsageFault.STKOF
     * instead of silently overwriting BSS/.data/.text. The N6 Boot ROM
     * leaves MSPLIM at a low value that doesn't protect us, and the LPC55S69
     * port wants the same guard. Place the limit at _end_bss, 8-byte
     * aligned. `msr msplim, %0` from Secure state writes MSPLIM_S
     * (SYSm=0x0A, no NS bit); other M33/M55 ports either don't need this
     * (their boot ROM sets it) or have their own limit logic, so the
     * protection is scoped to these targets. */
    {
        uint32_t lim = ((uint32_t)&_end_bss + 7u) & ~7u;
        __asm__ volatile("msr msplim, %0" : : "r"(lim));
        __asm__ volatile("isb");
    }
#endif

    mpu_init();

    /* Run the program! */
    main();
}

#ifdef CORTEX_R5

/* forward to app handler */

/* jump to address in only parameter */
__attribute__ ((section(".text")))
const void* isr_table2[] = {
    (void*)(WOLFBOOT_PARTITION_BOOT_ADDRESS + IMAGE_HEADER_SIZE + 0x08),
    (void*)(WOLFBOOT_PARTITION_BOOT_ADDRESS + IMAGE_HEADER_SIZE + 0x08),
    (void*)(WOLFBOOT_PARTITION_BOOT_ADDRESS + IMAGE_HEADER_SIZE + 0x08),
    (void*)(WOLFBOOT_PARTITION_BOOT_ADDRESS + IMAGE_HEADER_SIZE + 0x08),
};

void isr_swi(void);
void isr_abort_prefetch(void);
void isr_abort_data(void);
void isr_reserved(void);

asm(
        "isr_table:\n"
        " .word    isr_table2"
);

asm(
        "isr_swi:"
        "  mov r1, #0x00\n"
        "  ldr r0, isr_table\n"
        "  ldr r0, [r0, r1]\n"
        "  bx r0\n");
asm(
        "isr_abort_prefetch:"
        "  mov r1, #0x04\n"
        "  ldr r0, isr_table\n"
        "  ldr r0, [r0, r1]\n"
        "  bx r0\n");
asm(
        "isr_abort_data:"
        "  mov r1, #0x08\n"
        "  ldr r0, isr_table\n"
        "  ldr r0, [r0, r1]\n"
        "  bx r0\n");
asm(
        "isr_reserved:"
        "  mov r1, #0x0c\n"
        "  ldr r0, isr_table\n"
        "  ldr r0, [r0, r1]\n"
        "  bx r0\n");



#endif /* CORTEX_R5 */

#ifdef DEBUG_HARDFAULT
__attribute__((section(".boot"))) __attribute__((used))
void HardFault_HandlerC( uint32_t *hardfault_args )
{
    /* Using volatile to prevent the compiler/linker optimizing them out */
    volatile uint32_t stacked_r0;
    volatile uint32_t stacked_r1;
    volatile uint32_t stacked_r2;
    volatile uint32_t stacked_r3;
    volatile uint32_t stacked_r12;
    volatile uint32_t stacked_lr;
    volatile uint32_t stacked_pc;
    volatile uint32_t stacked_psr;
    volatile uint32_t _CFSR;
    volatile uint32_t _HFSR;
    volatile uint32_t _DFSR;
    volatile uint32_t _AFSR;
    volatile uint32_t _BFAR;
    volatile uint32_t _MMAR;

    stacked_r0 =  ((uint32_t)hardfault_args[0]);
    stacked_r1 =  ((uint32_t)hardfault_args[1]);
    stacked_r2 =  ((uint32_t)hardfault_args[2]);
    stacked_r3 =  ((uint32_t)hardfault_args[3]);
    stacked_r12 = ((uint32_t)hardfault_args[4]);
    stacked_lr =  ((uint32_t)hardfault_args[5]);
    stacked_pc =  ((uint32_t)hardfault_args[6]);
    stacked_psr = ((uint32_t)hardfault_args[7]);

    /* Configurable Fault Status Register */
    /* Consists of MMSR, BFSR and UFSR */
    _CFSR = (*((volatile uint32_t *)(0xE000ED28)));
    /* Hard Fault Status Register */
    _HFSR = (*((volatile uint32_t *)(0xE000ED2C)));
    /* Debug Fault Status Register */
    _DFSR = (*((volatile uint32_t *)(0xE000ED30)));
    /* Auxiliary Fault Status Register */
    _AFSR = (*((volatile uint32_t *)(0xE000ED3C)));
    /* MemManage Fault Address Register */
    _MMAR = (*((volatile uint32_t *)(0xE000ED34)));
    /* Bus Fault Address Register */
    _BFAR = (*((volatile uint32_t *)(0xE000ED38)));

    wolfBoot_printf("\n\nHard fault handler (all numbers in hex):\n");
    wolfBoot_printf("R0 = %lx\n", stacked_r0);
    wolfBoot_printf("R1 = %lx\n", stacked_r1);
    wolfBoot_printf("R2 = %lx\n", stacked_r2);
    wolfBoot_printf("R3 = %lx\n", stacked_r3);
    wolfBoot_printf("R12 = %lx\n", stacked_r12);
    wolfBoot_printf("LR [R14] = %lx  subroutine call return address\n",
        stacked_lr);
    wolfBoot_printf("PC [R15] = %lx  program counter\n", stacked_pc);
    wolfBoot_printf("PSR = %lx\n", stacked_psr);
    wolfBoot_printf("CFSR = %lx\n", _CFSR);
    wolfBoot_printf("HFSR = %lx\n", _HFSR);
    wolfBoot_printf("DFSR = %lx\n", _DFSR);
    wolfBoot_printf("AFSR = %lx\n", _AFSR);
    wolfBoot_printf("MMAR = %lx\n", _MMAR);
    wolfBoot_printf("BFAR = %lx\n", _BFAR);

    /* Break into the debugger */
    __asm("BKPT #0\n");
}

__attribute__((section(".boot")))  __attribute__((naked))
void isr_fault(void)
{
    __asm volatile
    (
        " movs r0,#4      \n"  /* load bit mask into R0 */
        " mov  r1, lr     \n"  /* load link register into R1 */
        " tst r0, r1      \n"  /* compare with bitmask */
        " beq _MSP        \n"  /* if bitmask is set: stack pointer is in PSP. Otherwise in MSP */
        " mrs r0, psp     \n"  /* otherwise: stack pointer is in PSP */
        " b _GetPC        \n"  /* go to part which loads the PC */
        "_MSP:            \n"  /* stack pointer is in MSP register */
        " mrs r0, msp     \n"  /* load stack pointer into R0 */
        "_GetPC:          \n"  /* find out where the hard fault happened */
        " ldr r1,[r0,#20] \n"  /* load program counter into R1. R1 contains address of the next instruction where the hard fault happened */
        " ldr r2, =HardFault_HandlerC \n"
        " bx r2           \n"
        " bx lr           \n"  /* decode more information. R0 contains pointer to stack frame */
    );
}
#else
void isr_fault(void)
{
    /* Panic. */
    wolfBoot_panic();
}
#endif /* DEBUG_HARDFAULT */

void isr_empty(void)
{
    /* Ignore unmapped event and continue */
}

#ifdef TARGET_m2354
/* Overridden by the M2354 HAL when CRPT offload is built. */
void isr_crpt(void) __attribute__((weak, alias("isr_empty")));
#endif




/* ARMv8-M baseline (Cortex-M23) has no SecureFault: slot 7 is reserved and
 * secure faults escalate to HardFault. */
#if defined (__ARM_FEATURE_CMSE) && (__ARM_FEATURE_CMSE == 3U) && \
    defined(TZEN) && !defined(CORTEX_M23)
#   define isr_securefault isr_fault
#else
#   define isr_securefault 0
#endif

/* This is the main loop for the bootloader.
 *
 * It performs the following actions:
 *  - globally disable interrupts
 *  - update the Interrupt Vector using the address of the app
 *  - Set the initial stack pointer and the offset of the app
 *  - Change the stack pointer
 *  - Call the application entry point
 *
 */

#if defined(__ARM_FEATURE_CMSE) && (__ARM_FEATURE_CMSE == 3U) && \
    defined(TZEN) && !defined(WOLFBOOT_SECURE_APP)
#include "hal.h"
#define VTOR (*(volatile uint32_t *)(0xE002ED08)) /* Non-secure VTOR */
#else
#define VTOR (*(volatile uint32_t *)(0xE000ED08))
#endif


static void  *app_entry;
static uint32_t app_end_stack;
#if defined(__ARM_FEATURE_CMSE) && (__ARM_FEATURE_CMSE == 3U) && defined(TZEN) && \
    !defined(WOLFBOOT_SECURE_APP)
static uint32_t ns_entry;
#endif


void RAMFUNCTION do_boot(const uint32_t *app_offset)
{
#ifdef WOLFBOOT_BOOT_REMOTE_CORE
    hal_boot_remote_core(app_offset);
#endif
#if defined(CORTEX_R5)
    (void)app_entry;
    (void)app_end_stack;
  /* limitations with TI arm compiler requires assembly */
    asm volatile("do_boot_r5:\n"
                 "  mov     pc, r0\n");

#elif defined(CORTEX_M33) || defined(CORTEX_M55) || defined(CORTEX_M23)
      /* Armv8 boot procedure. CORTEX_M23 is ARMv8-M baseline: same sequence,
       * different instruction encodings where noted. */

    /* Get stack pointer, entry point */
    app_end_stack = (*((uint32_t *)(app_offset)));
    app_entry = (void *)(*((uint32_t *)(app_offset + 1)));
#if defined(TARGET_stm32n6) && defined(TZEN)
    {
        /* Defined in hal/stm32n6.c. Drops the secure RISAF12 region
         * the verify path used and installs the RISAF2 NS region the
         * NS application needs for stack pushes in AXISRAM1. Must
         * run AFTER the vector-table reads above and BEFORE BLXNS. */
        extern void stm32n6_tz_handoff(void);
        stm32n6_tz_handoff();
    }
#endif
    /* Disable interrupts */
    asm volatile("cpsid i");

    /* Update IV. On N6 the NS app and its vector table live at the
     * secure-alias address (e.g. 0x70020400). SAU classifies that
     * range as NS (see hal_init in hal/stm32n6.c), so the NS CPU's
     * exception fetches resolve correctly through the same address
     * the secure CPU used to verify the image. This mirrors ST's
     * Template_Isolation_XIP reference: NS app links at 0x70180400
     * and VTOR_NS points there directly. */
    VTOR = ((uint32_t)app_offset);
    asm volatile("msr msplim, %0" ::"r"(0));
#   if defined(WOLFBOOT_SECURE_APP)
    /* A secure application is a signed Secure runtime, not a Non-secure guest:
     * stay in Secure state and branch through its own reset vector. wolfBoot's
     * MPU stays off across the jump; the runtime installs its own map. */
    mpu_off();
    asm volatile("msr msp, %0" :: "r"(app_end_stack));
    asm volatile("cpsie i");
    asm volatile("mov pc, %0" :: "r"(app_entry));
#   elif defined (__ARM_FEATURE_CMSE) && (__ARM_FEATURE_CMSE == 3U) && \
       defined(TZEN)
    asm volatile("msr msp_ns, %0" ::"r"(app_end_stack));
#if defined(TARGET_stm32n6)
    /* Disable any active FP context before BLXNS. If CONTROL.FPCA is
     * still set from a prior wolfCrypt call, BLXNS would try to
     * preserve FP state across the S->NS hand-off and may take an
     * unexpected fault if FPU is not enabled on the NS side. */
    {
        uint32_t ctrl;
        asm volatile("mrs %0, control" : "=r"(ctrl));
        ctrl &= ~(1u << 2); /* FPCA */
        asm volatile("msr control, %0" :: "r"(ctrl));
        asm volatile("isb");
    }
#endif
    /* BLXNS requires bit 0 clear. Masked in C rather than with "bic.w",
     * which does not exist on ARMv8-M baseline, and into a local so
     * app_entry is left unmodified. */
    ns_entry = ((uint32_t)app_entry) & ~1UL;
#if !defined(TARGET_stm32n6)
    /* Re-enable interrupts to allow non-secure OS handlers. Skipped
     * for N6: cpsie here can dispatch a pending NS exception before
     * BLXNS completes, and the implied NS exception stack push +
     * vector fetch then trip SecureFault.INVEP. The NS application's
     * Reset_Handler will re-enable interrupts itself. */
    asm volatile("cpsie i");
#endif
    /* One asm holding the branch register, so the compiler cannot place a
     * live value in it between the load and BLXNS. */
    asm volatile("blxns %0" :: "r"(ns_entry) : "memory");
#   else
    asm volatile("msr msp, %0" ::"r"(app_end_stack));
    asm volatile("mov pc, %0":: "r"(app_entry));
#   endif

#else /* Armv6/v7 boot procedure */

    mpu_off();
#   ifndef NO_VTOR
    /* Disable interrupts */
    asm volatile("cpsid i");
    /* Update IV */
    VTOR = ((uint32_t)app_offset);
#   endif
    /* Get stack pointer, entry point */
    app_end_stack = (*((uint32_t *)(app_offset)));
    app_entry = (void *)(*((uint32_t *)(app_offset + 1)));

    /* Update stack pointer */
    asm volatile("msr msp, %0" ::"r"(app_end_stack));
#   ifndef NO_VTOR
    asm volatile("cpsie i");
#   endif

    /* Unconditionally jump to app_entry */
    asm volatile("mov pc, %0" ::"r"(app_entry));
#endif
}

#ifdef TARGET_psoc6
typedef void(*NMIHANDLER)(void);
#   define isr_NMI (NMIHANDLER)(0x0000000D)
#else
#   define isr_NMI isr_empty
#endif

#ifdef WOLFBOOT_ROM_IMAGE_HEADER
/* Boot ROMs such as the RW612's read the image length at 0x20 and the load
 * address at 0x34 of the vector table */
extern uint32_t _rom_image_size;
extern uint32_t _rom_image_start;
#   define IV_IMAGE_LENGTH  ((void (*)(void))(&_rom_image_size))
#   define IV_IMAGE_ADDRESS ((void (*)(void))(&_rom_image_start))
#else
#   define IV_IMAGE_LENGTH  0
#   define IV_IMAGE_ADDRESS 0
#endif

#ifdef CORTEX_R5
asm volatile (
"  .sect \".isr_vector\"\n"
"resetEntry:\n"
"  b   _c_int00\n"           // Reset
"  b   isr_fault\n"           // Undefined
"  b   isr_swi  \n"           // Software interrupt
"  b   isr_abort_prefetch\n"  // Abort (Prefetch)
"  b   isr_abort_data\n"      // Abort (Data)
"  b   isr_reserved\n"        // Reserved
"  ldr pc,[pc,#-0x1b0]\n"             // IRQ                                                                                           |
"  ldr pc,[pc,#-0x1b0]\n"             // FIQ
              );

#else
__attribute__ ((section(".isr_vector")))
void (* const IV[])(void) =
{
    (void (*)(void))(&END_STACK),
    isr_reset,                   // Reset
    isr_NMI,                     // NMI
    isr_fault,                   // HardFault
    isr_fault,                   // MemFault
    isr_fault,                   // BusFault
    isr_fault,                   // UsageFault
    isr_securefault,             // SecureFault on M23/33, reserved otherwise (0)
    IV_IMAGE_LENGTH,             // reserved (ROM image header: length)
    0,                           // reserved
    0,                           // reserved
    isr_empty,                   // SVC
    isr_empty,                   // DebugMonitor
    IV_IMAGE_ADDRESS,            // reserved (ROM image header: load address)
    isr_empty,                   // PendSV

#ifdef TARGET_va416x0
    SysTick_Handler,             // SysTick
#else
    isr_empty,                   // SysTick
#endif

    /* Fill with extra unused handlers */
#if defined(TARGET_stm32l5) || defined(TARGET_stm32u5) || \
    defined(TARGET_stm32h7) || defined(TARGET_rp2350)
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
#elif defined(TARGET_m2354)
    /* Nuvoton M2354 external interrupts, IRQ 0 through TMR5_IRQn (115).
     * Slot 71 is CRPT_IRQn, which crypto offload needs a real handler for. */
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_crpt,                    /* 71 CRPT */
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
#elif defined(TARGET_va416x0)
    /* IRQ 0 through TXEV_IRQn (195), for 212 entries. wolfBoot enables the
     * EDAC error IRQs (76, 77), so those slots must exist. */
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
    isr_empty,
#endif
};

#ifdef TARGET_va416x0
/* 16 system exceptions + 196 external IRQs. A short table sends the EDAC
 * error IRQs (76, 77) into .text; fail the build instead. */
typedef char va416x0_iv_len_check[
    (sizeof(IV) / sizeof(IV[0]) == 212) ? 1 : -1];
#endif
#endif

#ifdef RAM_CODE

#ifdef CORTEX_R5
  // Section 2.5.1.45 of spnu563A
#  define SYSECR    *((volatile uint32_t *)0xFFFFFFE0)
#  define ECR_RESET (1 << 15)
#else
#  define AIRCR *(volatile uint32_t *)(0xE000ED0C)
#  define AIRCR_VKEY (0x05FA << 16)
#  define AIRCR_SYSRESETREQ (1 << 2)
#endif

void RAMFUNCTION arch_reboot(void)
{
#ifdef CORTEX_R5
    SYSECR = ECR_RESET;
#else
    AIRCR = AIRCR_SYSRESETREQ | AIRCR_VKEY;
#endif
    while(1)
        ;
    wolfBoot_panic();
}
#endif /* RAM_CODE */

#endif /* !WOLFBOOT_UNIT_TEST_MPU */
