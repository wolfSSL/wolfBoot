/* boot_riscv.c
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

/* RISC-V boot code (32-bit and 64-bit unified) */

#include <stdint.h>

#include "image.h"
#include "loader.h"
#include "printf.h"

/* Include platform-specific headers (may define PLIC_BASE) */
#ifdef TARGET_mpfs250
#include "hal/mpfs250.h"
#endif

#include "hal/riscv.h"
#ifdef WOLFBOOT_RISCV_MMODE
#include "riscv_pmp.h"
#endif

/* Generic PLIC support is enabled when platform defines PLIC_BASE.
 * The PLIC header is included by the platform header after defining PLIC_BASE. */

extern void trap_entry(void);
extern void trap_exit(void);

/* Linker symbols */
#if __riscv_xlen == 64
extern uint64_t  _start_vector, _stored_data, _start_data, _end_data;
extern uint64_t  _start_bss, _end_bss, _end_stack, _start_heap;
extern uint64_t  _global_pointer;
extern void (* const trap_vector_table[])(void);
#else
extern uint32_t  _start_vector, _stored_data, _start_data, _end_data;
extern uint32_t  _start_bss, _end_bss, _end_stack, _start_heap;
extern uint32_t  _global_pointer;
extern void (* const IV[])(void);
#endif

extern void main(void);
extern void reloc_trap_vector(const uint32_t *address);

#if defined(WOLFBOOT_RISCV_MMODE) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
/* Minimal SBI runtime (src/riscv_sbi.c): services S-mode ecalls and the
 * M-mode timer/software interrupts that back the S-mode timer and IPIs. */
extern unsigned long sbi_handle_ecall(unsigned long *regs, unsigned long epc);
extern unsigned long sbi_redirect_trap(unsigned long cause, unsigned long epc,
    unsigned long tval);
extern void sbi_timer_irq(void);
extern void sbi_ipi_irq(unsigned long hartid);
extern unsigned long sbi_illegal_insn(unsigned long *regs, unsigned long epc,
                                      unsigned long tval);
extern unsigned long sbi_misaligned_ldst(unsigned long *regs,
                                         unsigned long epc,
                                         unsigned long tval,
                                         unsigned long cause);
extern unsigned long sbi_denied_store(unsigned long *regs,
    unsigned long epc, unsigned long tval);
extern void sbi_mscratch_init(unsigned long hartid);
extern void sbi_hart_mark_started(unsigned long hartid);
#endif

/* Trap state saved for debugging */
#if __riscv_xlen == 64
static uint64_t last_cause = 0, last_epc = 0, last_tval = 0;
#else
static uint32_t last_cause = 0, last_epc = 0, last_tval = 0;
#endif

#ifdef PLIC_BASE
/* PLIC generic implementation */

void plic_set_priority(uint32_t irq, uint32_t priority)
{
    if (irq > 0 && priority <= PLIC_PRIORITY_MAX) {
#ifdef PLIC_NUM_SOURCES
        if (irq >= PLIC_NUM_SOURCES)
            return;
#endif
        PLIC_PRIORITY_REG(PLIC_BASE, irq) = priority;
    }
}

void plic_enable_interrupt(uint32_t irq)
{
    uint32_t ctx = plic_get_context();
    if (irq > 0) {
#ifdef PLIC_NUM_SOURCES
        if (irq >= PLIC_NUM_SOURCES)
            return;
#endif
        PLIC_ENABLE_REG(PLIC_BASE, ctx, irq) |= PLIC_ENABLE_BIT(irq);
    }
}

void plic_disable_interrupt(uint32_t irq)
{
    uint32_t ctx = plic_get_context();
    if (irq > 0) {
#ifdef PLIC_NUM_SOURCES
        if (irq >= PLIC_NUM_SOURCES)
            return;
#endif
        PLIC_ENABLE_REG(PLIC_BASE, ctx, irq) &= ~PLIC_ENABLE_BIT(irq);
    }
}

void plic_set_threshold(uint32_t threshold)
{
    uint32_t ctx = plic_get_context();
    if (threshold <= PLIC_PRIORITY_MAX) {
        PLIC_THRESHOLD_REG(PLIC_BASE, ctx) = threshold;
    }
}

uint32_t plic_claim(void)
{
    uint32_t ctx = plic_get_context();
    return PLIC_CLAIM_REG(PLIC_BASE, ctx);
}

void plic_complete(uint32_t irq)
{
    uint32_t ctx = plic_get_context();
    PLIC_COMPLETE_REG(PLIC_BASE, ctx) = irq;
}

static void handle_external_interrupt(void)
{
    uint32_t irq;

    /* Claim and dispatch interrupts until none pending */
    while ((irq = plic_claim()) != 0) {
        plic_dispatch_irq(irq);
        plic_complete(irq);
    }
}
#endif /* PLIC_BASE */

/* Legacy 3-arg weak hook.  The asm trap entry now calls handle_trap_ex (the
 * real dispatcher); it forwards here for interrupts it does not handle itself
 * (after the in-tree SBI/PLIC handling) and for synchronous exceptions before
 * halting.  An out-of-tree override that returns a resume epc different from
 * the faulting one keeps the extension point pre-dispatcher wolfBoot had; the
 * weak default returns epc unchanged, so the in-tree path prints and halts. */
unsigned long WEAKFUNCTION handle_trap(unsigned long cause, unsigned long epc,
    unsigned long tval)
{
    (void)cause;
    (void)tval;
    return epc;
}

/* Regs-aware trap dispatch -- called directly from src/vector_riscv.S.
 * Override this (also weak) to take full control including the saved
 * register frame.  Falls through to weak handle_trap so legacy 3-arg
 * overrides still run. */
unsigned long WEAKFUNCTION handle_trap_ex(unsigned long cause, unsigned long epc,
    unsigned long tval, unsigned long *regs)
{
#if defined(WOLFBOOT_RISCV_MMODE) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
    unsigned long ec;
#endif
    last_cause = cause;
    last_epc = epc;
    last_tval = tval;

#if defined(WOLFBOOT_RISCV_MMODE) && defined(WOLFBOOT_MMODE_SMODE_BOOT)
    /* SBI runtime: service the S-mode environment calls and the M-mode
     * timer/software interrupts that back the S-mode timer and IPIs.  All
     * other traps fall through to the fault handler below. */
    ec = cause & MCAUSE_CAUSE;
    if ((cause & MCAUSE_INT) != 0UL) {
        if (ec == (unsigned long)IRQ_M_TIMER) {
            sbi_timer_irq();
            return epc;
        }
        if (ec == (unsigned long)IRQ_M_SOFT) {
            unsigned long self;
            __asm__ volatile("csrr %0, mhartid" : "=r"(self));
            sbi_ipi_irq(self);
            return epc;
        }
    }
    else if (ec == 9UL) { /* environment call from S-mode */
        return sbi_handle_ecall(regs, epc);
    }
    else if (ec == 2UL) {
        /* Illegal instruction from S-mode OR U-mode: try the SBI
         * emulation path (rdtime -- these harts have no time CSR, and
         * userspace reaches it via the vDSO clock_gettime path). */
        unsigned long mpp = (csr_read(mstatus) >> 11) & 3UL;
        if (mpp != 3UL) { /* any non-M context */
            unsigned long nepc = sbi_illegal_insn(regs, epc, tval);
            if (nepc != 0UL) {
                return nepc;
            }
        }
        /* not handled: fall through to the fatal dump below */
    }
    else if (ec == 4UL || ec == 6UL) {
        /* Misaligned load/store from S/U mode: these harts cannot
         * delegate misaligned traps; firmware emulates them byte-wise
         * (OpenSBI parity). */
        unsigned long mpp = (csr_read(mstatus) >> 11) & 3UL;
        if (mpp != 3UL) {
            unsigned long nepc = sbi_misaligned_ldst(regs, epc, tval,
                                                     ec);
            if (nepc != 0UL) {
                return nepc;
            }
        }
        /* not handled: fall through to the fatal dump below */
    }
    else if (ec == CAUSE_STORE_ACCESS) {
        /* A register the PMP lets S-mode read only, if the HAL takes the
         * write; any other denied store goes to the OS below. */
        unsigned long mpp = (csr_read(mstatus) >> 11) & 3UL;
        if (mpp != 3UL) {
            unsigned long nepc = sbi_denied_store(regs, epc, tval);
            if (nepc != 0UL) {
                return nepc;
            }
        }
    }

    /* These harts cannot delegate access faults (medeleg reads back 0xB109):
     * a supervisor exception M-mode has nothing to do with is handed to the
     * supervisor's own vector, so the OS gets its fault instead of a parked
     * hart.  Environment calls from S-mode were serviced above. */
    if ((cause & MCAUSE_INT) == 0UL && ec != 9UL) {
        unsigned long nepc = sbi_redirect_trap(cause, epc, tval);
        if (nepc != 0UL) {
            return nepc;
        }
    }
#endif

    /* Halt on synchronous exceptions to prevent infinite trap-mret loops
     * that appear as silent hangs.  The diagnostic dump below is gated on
     * DEBUG_BOOT: a production build halts silently and relies on the
     * watchdog to reset the chip.  NOTE: keep each DEBUG_BOOT printf SIMPLE
     * (few args) to minimize the risk of recursive traps if wolfBoot's
     * state is corrupted. */
    if (!(cause & MCAUSE_INT)) {
        unsigned long resume;
        /* Offer the synchronous exception to the legacy 3-arg hook so an
         * out-of-tree platform override can service it (returning a resume
         * epc different from the faulting one).  The weak default returns
         * epc unchanged, treated as "unhandled" -> fall through to print +
         * halt (a bare resume-at-epc would spin in a silent trap-mret loop). */
        resume = handle_trap(cause, epc, tval);
        if (resume != epc) {
            return resume;
        }
#if defined(DEBUG_BOOT)
        unsigned long sp_now;
        wolfBoot_printf("TRAP: cause=%lx epc=%lx tval=%lx mstatus=%lx "
            "medeleg=%lx\n", cause, epc, tval, csr_read(mstatus),
            csr_read(medeleg));
        __asm__ volatile("mv %0, sp" : "=r"(sp_now));
        wolfBoot_printf("      sp=%lx\n", sp_now);
#if defined(WOLFBOOT_RISCV_MMODE) && defined(TARGET_mpfs250)
        /* Detect stack overflow by comparing SP to linker-defined
         * stack bottom. Trap entry pushes 32 * REGBYTES (256 bytes on
         * RV64) before calling here, so the trapping SP was slightly
         * higher. */
        extern uint8_t _main_hart_stack_bottom[];
        unsigned long bottom = (unsigned long)_main_hart_stack_bottom;
        if (sp_now < bottom) {
            wolfBoot_printf("STACK OVERFLOW: under by %lu\n",
                bottom - sp_now);
        }
        /* Dump saved register frame from trap_entry. Each slot is
         * 8 bytes (REGBYTES); slot[N] = xN.  See vector_riscv.S. */
        if (regs != NULL) {
            unsigned long *stk;
            wolfBoot_printf(
                "  ra=%lx  sp=%lx  gp=%lx  tp=%lx\n",
                regs[1], regs[2], regs[3], regs[4]);
            wolfBoot_printf(
                "  t0=%lx  t1=%lx  t2=%lx\n",
                regs[5], regs[6], regs[7]);
            wolfBoot_printf(
                "  s0=%lx  s1=%lx\n",
                regs[8], regs[9]);
            wolfBoot_printf(
                "  a0=%lx  a1=%lx  a2=%lx  a3=%lx\n",
                regs[10], regs[11], regs[12], regs[13]);
            wolfBoot_printf(
                "  a4=%lx  a5=%lx  a6=%lx  a7=%lx\n",
                regs[14], regs[15], regs[16], regs[17]);
            wolfBoot_printf(
                "  s2=%lx  s3=%lx  s4=%lx  s5=%lx\n",
                regs[18], regs[19], regs[20], regs[21]);
            wolfBoot_printf(
                "  s6=%lx  s7=%lx  s8=%lx  s9=%lx\n",
                regs[22], regs[23], regs[24], regs[25]);
            wolfBoot_printf(
                "  s10=%lx s11=%lx\n",
                regs[26], regs[27]);
            wolfBoot_printf(
                "  t3=%lx  t4=%lx  t5=%lx  t6=%lx\n",
                regs[28], regs[29], regs[30], regs[31]);
            /* The pre-trap SP is regs+32 (the 32-slot frame top).  We do not
             * walk memory above it: when the S-mode trap is serviced on the
             * dedicated per-hart M-stack (mscratch-switched), the frame sits
             * at the very top of that 4 KB stack, so bytes above it belong to
             * the adjacent hart's stack, not the trapping caller.  The saved
             * registers above (incl. ra/sp) already capture the fault
             * context. */
            stk = (unsigned long *)(regs + 32);
            wolfBoot_printf("  pre-trap sp=%lx\n", (unsigned long)stk);
        }
#endif
#endif /* DEBUG_BOOT */
        /* Halt: spin so the watchdog fires and resets the chip (recovery).
         * Do NOT pet the WDT here -- production must reset out of a fault. */
        while (1)
            ;
    }

#ifdef PLIC_BASE
    /* Check if this is an interrupt (MSB set) */
    if (cause & MCAUSE_INT) {
        unsigned long exception_code = cause & MCAUSE_CAUSE;

        /* Check for external interrupt (S-mode external = 9, M-mode external = 11) */
        if (exception_code == IRQ_S_EXT || exception_code == IRQ_M_EXT) {
            handle_external_interrupt();
        }
        /* Other interrupts (timer, software) can be handled here if needed */
    }
    /* Synchronous exceptions are not handled - just record them */
#endif

    /* Forward to the legacy 3-arg hook so out-of-tree overrides still run */
    return handle_trap(cause, epc, tval);
}

/* ============================================================================
 * Timer Functions
 * ============================================================================ */

uint64_t hal_get_timer(void)
{
#ifdef WOLFBOOT_RISCV_MMODE
    /* M-mode: rdtime not available without HSS; use mcycle (CPU clock) */
    return csr_read(mcycle);
#elif __riscv_xlen == 64
    return csr_read(time);
#else
    /* RV32: read timeh+time with wrap-around protection */
    uint32_t hi, lo;

    do {
        hi = csr_read(timeh);
        lo = csr_read(time);
    } while (hi != csr_read(timeh));

    return ((uint64_t)hi << 32) | lo;
#endif
}

uint64_t hal_get_timer_us(void)
{
    uint64_t ticks = hal_get_timer();
    uint32_t rate = RISCV_SMODE_TIMER_FREQ;
    return (ticks * 1000) / (rate / 1000);
}

#if defined(MMU) || defined(WOLFBOOT_FDT)
int WEAKFUNCTION hal_dts_fixup(void* dts_addr, uint32_t capacity)
{
#ifdef WOLFBOOT_UPDATE_DISK
    fdt_ctx ctx;

    if (fdt_open(&ctx, dts_addr, capacity) != 0 ||
            fdt_grow(&ctx, WOLFBOOT_FDT_FIXUP_HEADROOM) != 0) {
        return -1;
    }
    return wolfBoot_disk_dts_fixup(&ctx);
#else
    (void)dts_addr;
    (void)capacity;
    return 0;
#endif
}
#endif

#ifdef WOLFBOOT_RISCV_MMODE
int __attribute__((weak)) hal_smode_pmp_regions(riscv_pmp_region_t *r, int max)
{
    (void)r;
    (void)max;
    return 0;
}

static int smode_pmp_build(uint64_t *addr, uint64_t *cfg)
{
    riscv_pmp_region_t r[RISCV_PMP_ENTRIES];
    int n = 0;
    int ret;

#if defined(WOLFBOOT_PMP_DENY_BASE) && defined(WOLFBOOT_PMP_DENY_SIZE)
    r[n].base = (uint64_t)WOLFBOOT_PMP_DENY_BASE;
    r[n].size = (uint64_t)WOLFBOOT_PMP_DENY_SIZE;
    r[n].perm = 0;
    n++;
#endif
    ret = hal_smode_pmp_regions(&r[n], RISCV_PMP_ENTRIES - n);
    if (ret < 0) {
        return -1;
    }
    return riscv_pmp_build(r, n + ret, addr, cfg);
}

int riscv_smode_pmp_check(void)
{
    uint64_t addr[RISCV_PMP_ENTRIES];
    uint64_t cfg[RISCV_PMP_CFG_REGS];

    return (smode_pmp_build(addr, cfg) > 0) ? 0 : -1;
}

/* Give S-mode everything except the denied regions.  The entries are not
 * locked, so M-mode is unaffected. */
static void setup_pmp_for_smode(void)
{
    uint64_t addr[RISCV_PMP_ENTRIES];
    uint64_t cfg[RISCV_PMP_CFG_REGS];

    if (smode_pmp_build(addr, cfg) <= 0) {
        wolfBoot_panic();
    }
    csr_write(pmpaddr0, addr[0]);
    csr_write(pmpaddr1, addr[1]);
    csr_write(pmpaddr2, addr[2]);
    csr_write(pmpaddr3, addr[3]);
    csr_write(pmpaddr4, addr[4]);
    csr_write(pmpaddr5, addr[5]);
    csr_write(pmpaddr6, addr[6]);
    csr_write(pmpaddr7, addr[7]);
    csr_write(pmpaddr8, addr[8]);
    csr_write(pmpaddr9, addr[9]);
    csr_write(pmpaddr10, addr[10]);
    csr_write(pmpaddr11, addr[11]);
    csr_write(pmpaddr12, addr[12]);
    csr_write(pmpaddr13, addr[13]);
    csr_write(pmpaddr14, addr[14]);
    csr_write(pmpaddr15, addr[15]);
    csr_write(pmpcfg0, cfg[0]);
    csr_write(pmpcfg2, cfg[1]);
    __asm__ volatile("sfence.vma" ::: "memory");
}

/* Delegate common exceptions and S-mode interrupts to S-mode */
static void delegate_traps_to_smode(void)
{
    /* Delegate exceptions 0-8, 12, 13, 15 (all except S-mode ecall, reserved) */
    csr_write(medeleg, (1 << 0)|(1 << 1)|(1 << 2)|(1 << 3)|
                       (1 << 4)|(1 << 5)|(1 << 6)|(1 << 7)|
                       (1 << 8)|(1 << 12)|(1 << 13)|(1 << 15));
    /* Delegate S-mode software, timer, and external interrupts */
    csr_write(mideleg, (1 << IRQ_S_SOFT)|(1 << IRQ_S_TIMER)|(1 << IRQ_S_EXT));
}

/* Switch to S-mode and jump to entry (never returns). a0=hartid, a1=dtb */
static void __attribute__((noreturn)) enter_smode(unsigned long entry,
                                                  unsigned long hartid,
                                                  unsigned long dtb)
{
    unsigned long mstatus_val;
    csr_write(mepc, entry);
    mstatus_val  = csr_read(mstatus);
    mstatus_val &= ~MSTATUS_MPP_MASK;
    mstatus_val |= MSTATUS_MPP_S | MSTATUS_MPIE;
    mstatus_val &= ~MSTATUS_MIE;
    csr_write(mstatus, mstatus_val);
    csr_write(satp, 0);
    __asm__ volatile(
        "mv a0, %0\n"
        "mv a1, %1\n"
        "mret\n"
        : : "r"(hartid), "r"(dtb) : "a0", "a1", "memory"
    );
    __builtin_unreachable();
}

/* Public M->S handoff entry point. Sets up PMP, delegates S-mode traps,
 * then transitions the calling hart to S-mode at entry. Used both by the
 * default do_boot path and by HAL overrides that release a different hart. */
void __attribute__((noreturn))
riscv_mmode_to_smode(unsigned long entry, unsigned long hartid,
                     unsigned long dtb)
{
    setup_pmp_for_smode();
    delegate_traps_to_smode();
#if defined(WOLFBOOT_MMODE_SMODE_BOOT)
    /* Install the wolfBoot SBI trap vector on this hart so S-mode ecalls and
     * the M-timer/M-soft IRQs are serviced in M-mode here, and arm this
     * hart's dedicated M-mode trap stack (the S-mode sp is virtual once the
     * OS enables paging, so the trap entry must not store through it).
     * Keep illegal-instruction traps in M-mode: rdtime is emulated there
     * (no time CSR on these harts).  mcounteren still exposes cycle/instret
     * to S-mode.  Enable M software interrupts for IPI delivery. */
    csr_write(mtvec, (unsigned long)trap_vector_table);
    sbi_mscratch_init(hartid);
    sbi_hart_mark_started(hartid);
    csr_write(medeleg, csr_read(medeleg) & ~(1UL << 2));
    csr_write(mcounteren, 0x7UL);
    csr_write(mie, csr_read(mie) | MIE_MSIE);
#endif
    enter_smode(entry, hartid, dtb);
}

/* Weak default: hand the kernel off in S-mode on the current hart. Platforms
 * that need a different topology (e.g. the MPFS E51 must release a U54
 * because cpu@0 is disabled in the DTB) override this in their HAL. */
void __attribute__((weak, noreturn))
hal_smode_boot(unsigned long entry, unsigned long hartid, unsigned long dtb)
{
    riscv_mmode_to_smode(entry, hartid, dtb);
}
#endif /* WOLFBOOT_RISCV_MMODE */

#if __riscv_xlen == 64
/* Return the hartid saved in tp by boot_riscv_start.S */
unsigned long get_boot_hartid(void)
{
    unsigned long hartid;
    asm volatile("mv %0, tp" : "=r"(hartid));
    return hartid;
}
#endif

#if defined(MMU) || defined(WOLFBOOT_FDT)
void do_boot(const uint32_t *app_offset, const uint32_t* dts_offset)
#else
void do_boot(const uint32_t *app_offset)
#endif
{
#if __riscv_xlen == 64
    unsigned long hartid;
#endif
#if defined(MMU) || defined(WOLFBOOT_FDT)
    unsigned long dts_addr;
    /* dts_offset is NULL when the loaded image was not a FIT (or had no
     * flat_dt): skip the fixup and hand off with dtb=0 rather than deref. */
    if (dts_offset != NULL) {
        /* WOLFBOOT_DTS_MAX_SIZE is this target's DTS staging-window
         * size (see include/fdt.h); it bounds the fixups below. */
        if (hal_dts_fixup((uint32_t*)dts_offset, WOLFBOOT_DTS_MAX_SIZE) != 0) {
            wolfBoot_printf("do_boot: FDT fixup failed\n");
#ifdef WOLFBOOT_UPDATE_DISK
            /* A pass that gave up before the /chosen/wolfboot,boot-part write
             * leaves the OS with no way to tell which slot it must confirm. */
            if (wolfBoot_disk_boot_part() >= 0) {
                wolfBoot_panic();
            }
#endif
        }
    }
    dts_addr = (unsigned long)dts_offset;
#elif defined(WOLFBOOT_RISCV_MMODE) || __riscv_xlen == 64
    unsigned long dts_addr = 0;
#endif

#if __riscv_xlen == 64
    hartid = get_boot_hartid();
#endif

#ifdef DEBUG_BOOT
    wolfBoot_printf("do_boot: entry=0x%lx", (unsigned long)app_offset);
#if __riscv_xlen == 64
    wolfBoot_printf(", hartid=%lu", hartid);
#endif
#if defined(MMU) || defined(WOLFBOOT_FDT)
    wolfBoot_printf(", dts=0x%lx", dts_addr);
#endif
    wolfBoot_printf("\n");
#endif

    /* Relocate trap vector table to application */
    reloc_trap_vector(app_offset);

#ifdef WOLFBOOT_RISCV_MMODE
#ifdef WOLFBOOT_MMODE_SMODE_BOOT
    /* M-mode -> S-mode transition for Linux boot. Default: hand off on the
     * current hart. HAL may override hal_smode_boot to release a different
     * hart and self-park (see hal/mpfs250.c when MPFS_DDR_INIT is set). */
    wolfBoot_printf("M->S handoff requested by hart %lu: entry=0x%lx "
                    "dtb=0x%lx\n",
                    hartid, (unsigned long)app_offset, dts_addr);
    /* This never returns */
    hal_smode_boot((unsigned long)app_offset, hartid, dts_addr);
#else
    /* Direct M-mode jump for bare-metal payloads.
     * Define WOLFBOOT_MMODE_SMODE_BOOT to boot Linux via S-mode transition. */
    wolfBoot_printf("M-mode direct jump to 0x%lx\n", (unsigned long)app_offset);
#ifdef DEBUG_BOOT
    {
        volatile uint8_t lsr = MMUART_LSR(DEBUG_UART_BASE);
        uint32_t *p = (uint32_t*)app_offset;
        wolfBoot_printf("Pre-jump: LSR=0x%x THRE=%d\n",
                        (unsigned)lsr, (lsr & MSS_UART_THRE) ? 1 : 0);
        wolfBoot_printf("App[0]=0x%lx [1]=0x%lx\n",
                        (unsigned long)p[0], (unsigned long)p[1]);
    }
    /* Drain UART TX before jumping (~10 ms at 40 MHz) */
    { volatile int i; for (i = 0; i < 400000; i++) {} }
#endif /* DEBUG_BOOT */
    (void)hartid;
    (void)dts_addr;
    /* fence + fence.i: ensure stores from ELF loading are visible to I-fetch */
    asm volatile("fence" ::: "memory");
    asm volatile("fence.i" ::: "memory");
    asm volatile("jr %0" : : "r"(app_offset) : "memory");
    __builtin_unreachable();
#endif /* WOLFBOOT_MMODE_SMODE_BOOT */

#elif __riscv_xlen == 64
    /* S-mode / RV64 boot */
    asm volatile("fence" ::: "memory");
    riscv_icache_sync();
    asm volatile(
    #if defined(MMU) && !defined(WOLFBOOT_RISCV_MMODE)
        /* S-mode boot (e.g., when running under HSS/OpenSBI) */
        "csrw satp, zero\n"
        "sfence.vma\n"
    #endif
        "mv a0, %0\n"
        "mv a1, %1\n"
        "jr %2\n"
        : : "r"(hartid), "r"(dts_addr), "r"(app_offset) : "a0", "a1", "memory"
    );

#else /* RV32 */
    /* RV32: typically bare-metal without Linux, simpler boot */
    asm volatile("jr %0" : : "r"(app_offset) : "memory");
#endif

    /* Should never reach here */
    __builtin_unreachable();
}

void isr_empty(void)
{
}

/* Reboot functions */

#if __riscv_xlen == 32 && defined(RAM_CODE)
/* RV32 HiFive1 watchdog-based reboot */
#define AON_WDOGCFG  *(volatile uint32_t *)(0x10000000UL)
#define AON_WDOGKEY  *(volatile uint32_t *)(0x1000001CUL)
#define AON_WDOGFEED *(volatile uint32_t *)(0x10000018UL)
#define AON_WDOGCMP  *(volatile uint32_t *)(0x10000020UL)

#define AON_WDOGKEY_VALUE       0x0051F15E
#define AON_WDOGCFG_SCALE       0x0000000F
#define AON_WDOGCFG_RSTEN       0x00000100
#define AON_WDOGCFG_ZEROCMP     0x00000200
#define AON_WDOGCFG_ENALWAYS    0x00001000

void RAMFUNCTION arch_reboot(void)
{
    AON_WDOGKEY = AON_WDOGKEY_VALUE;
    AON_WDOGCMP = 0;
    /* wdogconfig: wdogrsten | enablealways | reset to 0 | max scale */
    AON_WDOGKEY = AON_WDOGKEY_VALUE;
    AON_WDOGCFG |= (AON_WDOGCFG_RSTEN | AON_WDOGCFG_ENALWAYS |
                   AON_WDOGCFG_ZEROCMP | AON_WDOGCFG_SCALE);
    AON_WDOGKEY = AON_WDOGKEY_VALUE;
    AON_WDOGFEED = 1;

    wolfBoot_panic();
}

#else /* RV64 or non-RAM_CODE */

void WEAKFUNCTION arch_reboot(void)
{
#ifdef TARGET_mpfs250
    SYSREG_MSS_RESET_CR = 0xDEAD;
#endif

    wolfBoot_panic();
}

#endif /* __riscv_xlen == 32 && RAM_CODE */
