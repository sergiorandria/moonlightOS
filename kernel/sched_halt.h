/*
 * sched_halt.h - terminal park, deadlock dump and watchdog.
 *
 * Verbatim split from sched.c; included only by sched.c as the single
 * kernel translation unit. Not standalone: shares scheduler state and
 * helpers defined earlier in the TU.
 */
#ifndef SCHED_HALT_H
#define SCHED_HALT_H

/* Terminal park: nothing runnable.
 *
 * Two very different states reach this function and they must not look the
 * same to a user:
 *   - GENUINE IDLE: a thread waits in V2_WK_WAIT, so an external interrupt
 *     (virtio keyboard, UART serial RX, net, blk) wakes it. Every service
 *     blocked on IPC is normal once the shell is at its prompt. Announce it
 *     once and park quietly.
 *   - DEADLOCK: no thread waits on an interrupt, so blocked senders/recv
 *     can never be paired. Print the full diagnostic dump (a real panic).
 * Parked threads never wake; blocked threads wake only via a matching IPC
 * op, which requires a runnable peer. (No timeout yet: Stage 4 time.) */
static int halt_has_irq_waiter(void)
{
    int t;
    for (t = 0; t < NTHREADS; t++)
    { /* bound: NTHREADS */
        if (threads[t].state == T_BLOCKED && threads[t].wait_kind == V2_WK_WAIT)
            return 1;
    }
    return 0;
}

__attribute__((noreturn)) void halt_no_runnable(void)
{
    /* Deadlock diagnostic: report interrupt-mask and per-thread state at a
     * genuine halt (no interrupt-waiting thread, so no progress is possible).
     * sie should read 0x222 minus STIE (timer parked); SEIE must stay set
     * or no external IRQ can ever wake us again. */
    uint64_t sie_v = 0, sip_v = 0, sst_v = 0, sepc_v = 0, stvec_v = 0, satp_v = 0;
    int idle;
    /* R2.5: a circular wait can reach halt directly (the second sender's
     * pick_next finds no runnable peer). Withdraw a queued message and wake
     * one sender before parking; enter_thread then resumes it. */
    if (ipc_deadlock_check_cycle() && ipc_deadlock_break(&deadlock_ops))
    {
        int n = pick_next();
        if (n >= 0)
            enter_thread(n);
    }
    /* getrandom wake: a reply queued since the park disarmed the timer
     * (idle path below clears STIE, so sched_tick's scan may never run
     * again). Settling it here is the only wake source in that state. */
    {
        int gt;
        for (gt = 0; gt < NTHREADS; gt++) /* bound: NTHREADS */
        {
            uctx_t *g = &threads[gt];
            if (g->grnd_pending && g->state == T_PARKED &&
                ((g->grnd_inflight && eps[gt].send_len > 0) ||
                 (!g->grnd_inflight && eps[8].recv_len > 0)))
                g->state = T_RUNNABLE;
        }
        {
            int n = pick_next();
            if (n >= 0)
                enter_thread(n);
        }
    }
    int grnd_out = 0;
    asm volatile("csrr %0, sie" : "=r"(sie_v));
    /* Idle = at least one thread parked in WAIT, i.e. an external IRQ can
     * still make progress. Without one this is a genuine deadlock. An
     * outstanding getrandom also disqualifies idle: its vault peer may be
     * merely runnable (not IRQ-waiting), and disarming the timer here
     * would strand both (the reply-wake scan lives on the tick). */
    {
        int gt;
        for (gt = 0; gt < NTHREADS; gt++) /* bound: NTHREADS */
            if (threads[gt].grnd_pending)
                grnd_out = 1;
    }
    idle = halt_has_irq_waiter() && !grnd_out;
    if (idle)
    {
        static int idle_announced = 0;
        if (!idle_announced)
        {
            idle_announced = 1;
            kputs("IDLE: all threads waiting; cpu parked for an interrupt\n");
        }
    }
    else if (!grnd_out)
    {
        asm volatile("csrr %0, sip" : "=r"(sip_v));
        asm volatile("csrr %0, sstatus" : "=r"(sst_v));
        asm volatile("csrr %0, sepc" : "=r"(sepc_v));
        asm volatile("csrr %0, stvec" : "=r"(stvec_v));
        asm volatile("csrr %0, satp" : "=r"(satp_v));
        kputs("no runnable left; parking cpu sie=");
        kputhex(sie_v);
        kputs(" sip=");
        kputhex(sip_v);
        kputs(" sstatus=");
        kputhex(sst_v);
        kputs(" sepc=");
        kputhex(sepc_v);
        kputs(" stvec=");
        kputhex(stvec_v);
        kputs(" satp=");
        kputhex(satp_v);
        for (int t = 0; t < NTHREADS; t++)
        {
            sbi_putchar(' ');
            sbi_putchar(' ');
            sbi_putchar('t');
            sbi_putchar('=');
            sbi_putchar("0123456789abcdef"[(t >> 4) & 0xF]);
            sbi_putchar("0123456789abcdef"[t & 0xF]);
            sbi_putchar(' ');
            sbi_putchar('s');
            sbi_putchar('=');
            sbi_putchar('0' + threads[t].state);
            sbi_putchar(' ');
            sbi_putchar('w');
            sbi_putchar('=');
            sbi_putchar('0' + threads[t].wait_kind);
            sbi_putchar(' ');
            sbi_putchar('q');
            sbi_putchar('=');
            kputdec((unsigned long)(t < V2_NEP ? eps[t].send_len : 0));
            sbi_putchar('\n');
        }
    }
    /* SIE watchdog: SEIE must be set at park or no IRQ can wake WFI.
     * Count/report/repair a leaked SEIE-clear (pairing bug if fired). */
    {
        static unsigned long sie_watchdog_repairs = 0;
        if ((sie_v & SIE_MASK_SEIE) == 0)
        {
            sie_watchdog_repairs++;
            kputs("HALT-WDOG: SEIE clear at park, repairing n=");
            kputdec(sie_watchdog_repairs);
            kputs(" entry sie=");
            kputhex(sie_v);
            asm volatile("csrs sie, %0" ::"r"(SIE_MASK_SEIE) : "memory");
        }
    }
    /* Park-timer hygiene: end-of-time + clear STIE (keep SEIE). */
    if (idle)
    {
        sbi_set_timer(~0UL);
        asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE) : "memory"); /* clear STIE only, keep SEIE for IRQ wake */
    }
    else if (grnd_out)
    {
        /* getrandom in flight: keep the 10 ms tick armed so sched_tick's
         * wake scan + halt-guard pick can run the vault peer, then the
         * waiter. No dump: this is progress, not a wedge. */
        sbi_set_timer(rdtime() + v2_tick_delta());
    }
    else
    {
        /* Watchdog: genuine deadlock (no IRQ waiter can ever wake us).
         * Arm a 5 s timer instead of parking forever: sched_tick's halt
         * guard retries break/pick on each expiry and escalates to a
         * cold reset after 3 strikes without progress (~15 s). STIE
         * stays armed; SEIE was already kept above. */
        sbi_set_timer(rdtime() + 5UL * v2_tick_hz());
    }
    /* S4c live input (Task 4): traps clear sstatus.SIE on entry, so a halt
     * reached from any trap context parks with SIE=0 — post-park IRQs
     * (input) would pend forever with no trap and no wake. Re-enable SIE
     * so WFI still traps (STIE stays cleared + timer maxed: no tick spam,
     * marker still prints once per entry). Point cur_ctx at the halt
     * save area (never a live thread: entry would clobber its BLOCKED
     * resume state) and sscratch at the trap stack (stale user-sp would
     * fault the entry store under SUM=0).
     *
     * ORDER MATTERS (burst-race fix): set cur_ctx and sscratch BEFORE
     * enabling SIE. When halt runs, sscratch still holds the outer user
     * sp (the trap that led here swapped it in). If an input IRQ fires
     * after SIE is set but before sscratch is repaired, the trap entry
     * swaps sp into that U value and its first store faults under SUM=0
     * (stval=U addr, epc=trap-entry sd) — the burst-typing fault loop.
     * SIE is therefore the LAST thing enabled. */
    cur_ctx = &halt_ctx;
    {
        unsigned long htop = (unsigned long)v2_hart_trap_top(v2_this_hart()->hart);
        *(hart_state_t **)(htop + 16u) = v2_this_hart(); /* trap-entry preset */
        asm volatile("csrw sscratch, %0" ::"r"(htop) : "memory");
    }
    /* Release BKL before parking: the waking IRQ handler must acquire
     * it at entry; holding it here would deadlock all input wakeups. */
    spinlock_release(&v2_bkl);
    asm volatile("csrs sstatus, %0" ::"r"(1UL << 1) : "memory"); /* SIE */
    for (;;)
        asm volatile("wfi");
    __builtin_unreachable();
}

#endif /* SCHED_HALT_H */
