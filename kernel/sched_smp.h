/*
 * sched_smp.h - per-hart state, stacks, BKL and secondary-hart entry.
 *
 * Verbatim split from sched.c; included only by sched.c as the single
 * kernel translation unit. Not standalone: shares scheduler state and
 * helpers defined earlier in the TU.
 */
#ifndef SCHED_SMP_H
#define SCHED_SMP_H

#ifndef __riscv
uctx_t *cur_ctx; /* read by trap.S */
#endif
uintptr_t trap_stack_top;

/* S4c live input (Task 4): post-halt IRQ traps must not save over a live
 * thread. The trap entry stores into cur_ctx unconditionally, but in halt
 * cur is a stale victim (its regs hold that thread's BLOCKED resume
 * state) — saving halt regs there would destroy it, and the woken thread
 * could never resume. So halt points cur_ctx here (cur itself stays a
 * valid tid: fault paths index threads[cur]). Zero-init BSS, written
 * only by trap entry from halt. */
uctx_t halt_ctxs[V2_SMP_MAX_HARTS]; /* per-hart halt save areas */

uint8_t kstack[16384] __attribute__((aligned(16)));
uint8_t *kstack_top = kstack + sizeof(kstack);

/* Per-hart kernel/trap stacks for secondary harts (hart 0: kstack above). */
#define V2_HART_STACK_SIZE 8192u
#define V2_HART_TRAP_SIZE 4096u
uint8_t kstacks[V2_SMP_MAX_HARTS][V2_HART_STACK_SIZE] __attribute__((aligned(16)));
uint8_t trap_stacks[V2_SMP_MAX_HARTS][V2_HART_TRAP_SIZE] __attribute__((aligned(4096)));
spinlock_t v2_bkl;
volatile unsigned long v2_harts_online;
unsigned long v2_hart_online_mask; /* started-hart bits (both writers hold BKL) */

uint8_t *v2_hart_stack_top(unsigned long hart)
{
    if (hart == 0)
        return kstack_top;
    if (hart >= V2_SMP_MAX_HARTS)
        return kstack_top; /* unreachable: _start_hart parks OOB harts */
    return kstacks[hart] + V2_HART_STACK_SIZE;
}

/* Usable trap top = physical top - 24 (preset hart_state* at usable+16). */
uint8_t *v2_hart_trap_top(unsigned long hart)
{
    if (hart >= V2_SMP_MAX_HARTS)
        return trap_stack + sizeof(trap_stack) - 24u;
    return trap_stacks[hart] + V2_HART_TRAP_SIZE - 24u;
}

extern void _start_hart(void);

/* Secondary entry (start.S _start_hart): publish online, then schedule. */
__attribute__((noreturn)) void smp_secondary_entry(unsigned long hart)
{
    hart_states[hart].hart = hart;
    {
        hart_state_t *h = &hart_states[hart];
#ifdef __CHERI_PURE_CAPABILITY__
        {
            uintptr_t raw = (uintptr_t)h;
            __asm__ volatile("ld tp, 0(%0)" ::"C"(&raw) : "memory");
        }
#else
        __asm__ volatile("mv tp, %0" ::"r"(h) : "memory");
#endif
    }
    spinlock_acquire(&v2_bkl);
    v2_harts_online++;
    v2_hart_online_mask |= 1UL << hart; /* TLB-shootdown IPI target set */
    spinlock_release(&v2_bkl);
    cur_ctx = &halt_ctx; /* halt area first (pre-first-enter traps) */
    asm volatile("csrs sstatus, %0" ::"r"(1UL << 1) : "memory"); /* SIE */
    for (;;)
    {
        int n;
        spinlock_acquire(&v2_bkl);
        n = pick_next();
        if (n >= 0)
            enter_thread(n); /* releases BKL inside, noreturn */
        spinlock_release(&v2_bkl);
        sbi_set_timer(rdtime() + v2_tick_delta());
        asm volatile("wfi");
    }
}

/* First enter: locked pick_next (a secondary may own any given tid). */
__attribute__((noreturn)) void smp_first_enter(void)
{
    int n;
    spinlock_acquire(&v2_bkl);
    /* Tid 0 starts parked with sepc 0 (no in-kernel payload runs there);
     * pick_next only enters runnable threads. */
    n = pick_next();
    if (n >= 0)
        enter_thread(n); /* releases BKL, noreturn */
    halt_no_runnable();
}

/* Hart0: HSM-start secondaries, bounded-wait (1 s), report. */
void smp_start_secondaries(void)
{
    unsigned long nh = v2_hart_count();
    unsigned long h, want;
    uint64_t t0;
    if (nh > V2_SMP_MAX_HARTS)
        nh = V2_SMP_MAX_HARTS;
    spinlock_init(&v2_bkl);
    v2_harts_online = 1;
    v2_hart_online_mask = 1UL << v2_this_hart()->hart; /* hart0 bit */
    if (nh <= 1u)
    {
        kputs("SMP: 1 hart (single-hart)\n");
        return;
    }
    for (h = 1; h < nh; h++)
        (void)sbi_hart_start(h, (unsigned long)_start_hart, 0);
    t0 = rdtime();
    want = nh;
    /* Bounded wait, 5 s of rdtime: at 1 s a secondary starting under load
     * (TCG host busy) had not yet incremented, hart0 printed a short
     * count, and the latecomer incrementing afterwards never reprinted
     * the online marker - the boot looked single-hart forever after.
     * The wait exits the moment the count reaches `want`, so the fast
     * path costs nothing; only a genuinely missing hart pays the bound. */
    while (v2_harts_online < want && rdtime() - t0 < v2_tick_hz() * 5u) /* busy-poll, not wfi */
        asm volatile("" ::: "memory");
    kputs("SMP: ");
    kputdec(v2_harts_online);
    kputs(" harts online (BKL; TLB shootdown via IPI step 3c)\n");
    if (v2_harts_online < want)
        kputs("SMP: warn short online count\n");
}

#endif /* SCHED_SMP_H */
