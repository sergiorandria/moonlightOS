/*
 * sched_switch.h - trap stack, round-robin pick and context switch.
 *
 * Verbatim split from sched.c; included only by sched.c as the single
 * kernel translation unit. Not standalone: shares scheduler state and
 * helpers defined earlier in the TU.
 */
#ifndef SCHED_SWITCH_H
#define SCHED_SWITCH_H

/* K9 guard page below (linker.ld _trap_guard), left unmapped. */
uint8_t trap_stack[4096] __attribute__((section(".trap_stack"), aligned(4096)));

uint64_t u_sp[NTHREADS]; /* stashed pre-MMU: S must not read U pages */

int pick_next(void)
{
    unsigned char runnable[NTHREADS];
    int i;
    for (i = 0; i < NTHREADS; i++) /* bound: NTHREADS */
        runnable[i] = threads[i].state == T_RUNNABLE &&
                      (threads[i].running_hart < 0 ||
                       threads[i].running_hart == (int)v2_this_hart()->hart);
    i = v2_sched_pick(runnable, NTHREADS, cur);
    if (i >= 0)
        return i;
#if KERNEL_MONITOR_ENABLED
    kernel_monitor_op_failure(KERNEL_SUBSYS_SCHED, KERNEL_ERROR_OTHER);
#endif
    return -1;
}

__attribute__((noreturn)) void enter_thread(int id)
{
    uint64_t active_satp;
    uint64_t target_satp = threads[id].vspace_root_ppn;
#if KERNEL_MONITOR_ENABLED
    uint64_t start = kernel_monitor_op_start(KERNEL_SUBSYS_SCHED);
#endif
    threads[cur].running_hart = -1; /* switch away: release previous thread */
    cur = id;
    cur_ctx = &threads[id];
    threads[id].running_hart = (int)v2_this_hart()->hart;
    sched_ticks[id]++;
    sched_switches_total++;
    /* Same-thread preemption/yield keeps its translations; flush only on
     * an actual address-space switch. Mapping changes fence at their sites. */
    asm volatile("csrr %0, satp" : "=r"(active_satp));
    if (active_satp != target_satp)
        asm volatile("csrw satp, %0" ::"r"(target_satp) : "memory");
    /* Lazy shootdown (step 3b): flush only if the mapping generation
     * moved since this hart last flushed (trap-entry asm checks too). */
    if (active_satp != target_satp || v2_this_hart()->tlb_seen != v2_tlb_gen)
    {
        v2_this_hart()->tlb_seen = v2_tlb_gen;
        asm volatile("sfence.vma" ::: "memory");
    }
#if KERNEL_MONITOR_ENABLED
    kernel_monitor_op_end(KERNEL_SUBSYS_SCHED, start, 1);
#endif
    spinlock_release(&v2_bkl); /* U-mode runs unlocked; trap entry re-acquires */
    u_enter(&threads[id], (unsigned long)v2_hart_trap_top(v2_this_hart()->hart),
            (unsigned long)v2_this_hart());
    __builtin_unreachable();
}

#endif /* SCHED_SWITCH_H */
