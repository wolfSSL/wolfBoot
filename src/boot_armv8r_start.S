/* boot_armv8r_start.S
 *
 * Startup and application hand-off for ARMv8-R AArch32 (Cortex-R52).
 *
 * The core enters in Thumb state at EL2 (Hyp) and stays there: the
 * application is entered at EL2 too, as it would be from reset.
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

    .syntax unified
    .thumb

/* HSCTLR: RES1 bits and CP15BEN, exceptions taken in Thumb state (TE).
 * MPU, alignment check and caches are off. */
#define HSCTLR_INIT     0x70C50838
#define HSCTLR_M        (1 << 0)
#define HSCTLR_C        (1 << 2)
#define HSCTLR_I        (1 << 12)

    .section start, "ax"

    /* HVBAR ignores address bits 4:0 */
    .balign 32
    .globl reset_vector_entry
    .thumb_func
    .type reset_vector_entry, %function
reset_vector_entry:
    b.w     isr_reset           /* 0x00 reset */
    b.w     isr_undef           /* 0x04 undefined instruction */
    b.w     isr_hvc             /* 0x08 HVC from EL2 */
    b.w     isr_pabt            /* 0x0C prefetch abort */
    b.w     isr_dabt            /* 0x10 data abort */
    b.w     isr_hyp             /* 0x14 trap from EL1 or EL0 */
    b.w     isr_irq             /* 0x18 IRQ */
    b.w     isr_fiq             /* 0x1C FIQ */

    /* One loop each, so a debugger shows which exception was taken */
isr_undef:  b isr_undef
isr_hvc:    b isr_hvc
isr_pabt:   b isr_pabt
isr_hyp:    b isr_hyp
isr_irq:    b isr_irq
isr_fiq:    b isr_fiq

    /* Returns to the aborted instruction when the HAL has fixed the cause */
isr_dabt:
    push    {r0-r3, r12, lr}
    mrc     p15, 4, r0, c5, c2, 0   /* HSR */
    mrc     p15, 4, r1, c6, c0, 0   /* HDFAR */
    /* The abort can hit with SP aligned to 4 bytes only, C needs 8 */
    mov     r2, sp
    and     r2, r2, #4
    sub     sp, sp, r2
    push    {r2, r3}
    bl      hal_data_abort
    pop     {r2, r3}
    add     sp, sp, r2
    cbz     r0, 1f
isr_dabt_loop:
    b       isr_dabt_loop
1:  pop     {r0-r3, r12, lr}
    eret

    .thumb_func
    .type isr_reset, %function
isr_reset:
    cpsid   aif

    /* Only the first core of the first cluster boots */
    mrc     p15, 0, r0, c0, c0, 5   /* MPIDR */
    lsls    r0, r0, #8
    beq     2f
1:  wfi
    b       1b
2:
    ldr     r0, =HSCTLR_INIT
    mcr     p15, 4, r0, c1, c0, 0   /* HSCTLR */
    isb
    ldr     r0, =reset_vector_entry
    bic     r0, r0, #1
    mcr     p15, 4, r0, c12, c0, 0  /* HVBAR */
    movs    r0, #0
    mcr     p15, 0, r0, c7, c5, 0   /* ICIALLU */
    mcr     p15, 0, r0, c7, c5, 6   /* BPIALL */
    dsb
    isb

    bl      hal_early_init

    ldr     r0, =_stack_top
    mov     sp, r0

    ldr     r0, =_stored_data
    ldr     r1, =_start_data
    ldr     r2, =_end_data
1:  cmp     r1, r2
    bhs     2f
    ldr     r3, [r0], #4
    str     r3, [r1], #4
    b       1b
2:
    ldr     r1, =_start_bss
    ldr     r2, =_end_bss
    movs    r3, #0
1:  cmp     r1, r2
    bhs     2f
    str     r3, [r1], #4
    b       1b
2:
    dsb
    isb
    bl      main
1:  b       1b

    .ltorg

    /* Runs before the stack exists. A HAL overrides it when RAM needs setup,
     * such as writing ECC RAM once. It returns with bx lr and must not touch
     * the stack. */
    .weak   hal_early_init
    .thumb_func
    .type hal_early_init, %function
hal_early_init:
    bx      lr

    /* int hal_data_abort(uint32_t hsr, uint32_t hdfar)
     *
     * A HAL overrides it when a flash read can fault, such as after a write
     * cut short by a power loss. Returns 0 to retry the access. A second
     * abort inside it is not recoverable: it must return non-zero then. */
    .weak   hal_data_abort
    .thumb_func
    .type hal_data_abort, %function
hal_data_abort:
    movs    r0, #1
    bx      lr

    /* void armv8r_handoff(uint32_t entry)
     *
     * Turns the MPU and caches off and enters a Thumb image at EL2. Uses
     * registers only: a stack write between disabling and cleaning the data
     * cache could be lost. */
    .section .text.armv8r_handoff, "ax"
    .globl armv8r_handoff
    .thumb_func
    .type armv8r_handoff, %function
armv8r_handoff:
    cpsid   aif
    orr     r12, r0, #1
    dsb
    mrc     p15, 4, r1, c1, c0, 0   /* HSCTLR */
    bic     r1, r1, #HSCTLR_C
    mcr     p15, 4, r1, c1, c0, 0
    isb

    /* Clean and invalidate the L1 data cache by set and way. The core can be
     * built without one: CLIDR.Ctype1 is then 0 or 1. */
    mrc     p15, 1, r1, c0, c0, 1   /* CLIDR */
    and     r1, r1, #7
    cmp     r1, #2
    blo     3f
    movs    r0, #0
    mcr     p15, 2, r0, c0, c0, 0   /* CSSELR: L1 data */
    isb
    mrc     p15, 1, r1, c0, c0, 0   /* CCSIDR */
    and     r2, r1, #7
    adds    r2, r2, #4              /* log2(line size in bytes) */
    ubfx    r3, r1, #3, #10         /* ways - 1 */
    ubfx    r4, r1, #13, #15        /* sets - 1 */
    clz     r5, r3                  /* way field position */
1:  mov     r6, r3
2:  lsl     r7, r6, r5
    lsl     r8, r4, r2
    orr     r7, r7, r8
    mcr     p15, 0, r7, c7, c14, 2  /* DCCISW */
    subs    r6, r6, #1
    bge     2b
    subs    r4, r4, #1
    bge     1b
3:  dsb

    mrc     p15, 4, r1, c1, c0, 0
    bic     r1, r1, #HSCTLR_M
    bic     r1, r1, #HSCTLR_I
    mcr     p15, 4, r1, c1, c0, 0
    isb
    movs    r0, #0
    mcr     p15, 0, r0, c7, c5, 0   /* ICIALLU */
    mcr     p15, 0, r0, c7, c5, 6   /* BPIALL */
    dsb
    isb

    movs    r1, #0
    movs    r2, #0
    movs    r3, #0
    bx      r12
