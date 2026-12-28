/*
 * sched_tick.h - time wakeups, deadlock checks and timer preemption.
 *
 * Verbatim split from sched.c; included only by sched.c as the single
 * kernel translation unit. Not standalone: shares scheduler state and
 * helpers defined earlier in the TU.
 */
#ifndef SCHED_TICK_H
#define SCHED_TICK_H

/* Wall-clock wake for the taskbar tray.
 *
 * The display server blocks in WAIT and has no timer of its own, so without
 * this the tray clock would freeze until the next mouse move. The scheduler
 * already ticks at 10 ms; every hundredth tick it hands tid 10 the
 * CLOCK_WAKE_BIT notify, and WAIT returns to a server that re-reads the RTC.
 * Only a BLOCKED-in-WAIT thread is woken, and only its notify is OR'd: if the
 * server is already runnable the bit simply stays pending until its next
 * WAIT, so this can never lose an event or preempt anything. */
static void clock_wake_display(void)
{
    if (threads[T_GUI].state == T_BLOCKED && threads[T_GUI].wait_kind == V2_WK_WAIT)
    {
        threads[T_GUI].notify |= CLOCK_WAKE_BIT;
        threads[T_GUI].state = T_RUNNABLE;
    }
    else
        threads[T_GUI].notify |= CLOCK_WAKE_BIT; /* pending for the next WAIT */
}

/* Timer wake for the net service, same contract as the tray clock above.
 * The net service parks in WAIT with recv waiters armed; without a
 * periodic wake its S_TIMEOUT expiry sweep (and retransmit/ARP timers)
 * can only run on the next IRQ or message — a silent peer would strand
 * an armed waiter forever. One tick wake per second bounds expiry to
 * deadline + 1 s. Boot probes that WAIT for the IRQ bit tolerate the
 * tick bit by looping on their rdtime budget (net v2_main.c). */
static void net_tick_wake(void)
{
    if (threads[T_NET].state == T_BLOCKED && threads[T_NET].wait_kind == V2_WK_WAIT)
    {
        threads[T_NET].notify |= NET_TICK_BIT;
        threads[T_NET].state = T_RUNNABLE;
    }
    else
        threads[T_NET].notify |= NET_TICK_BIT; /* pending for the next WAIT */
}

/* sched_tick: S-mode timer preemption (S-mode timer). Guard: a timer
 * interrupt during halt must never return (would corrupt kernel state
 * via the trap.S epilogue with zeroed sepc/sp). */
void sched_tick(void)
{
    /* getrandom wake: a foreign thread parked for a vault entropy reply
     * becomes runnable when the reply lands in its endpoint queue (the
     * re-trapped syscall then drains it), or when the vault is recv-
     * waiting so a not-yet-sent request can hand off. Runs before the
     * halt guard: in the all-blocked halt the timer disarms, so this
     * scan is also repeated in halt_no_runnable. */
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
    }
    /* Guard: timer interrupt during halt must never return
     * (would corrupt kernel state via trap.S epilogue with
     * zeroed sepc/sp). Schedule a woken thread or re-park. */
    if (cur_ctx == &halt_ctx)
    {
        static unsigned halt_strikes = 0;
        int n = pick_next();
        if (n >= 0)
        {
            halt_strikes = 0;
            enter_thread(n);
        }
        /* Watchdog: each expiry re-enters halt (fresh deadlock-break
         * attempt + dump + 5 s rearm). Three strikes with no progress
         * means wedged for good: reset rather than park dark forever. */
        if (++halt_strikes >= 3u)
            v2_machine_reset();
        halt_no_runnable();
    }
    sbi_set_timer(rdtime() + v2_tick_delta());
    /* tick++; */ /* Unused - debug only */
    /* Observability/health clocks ride the one periodic event the kernel
     * already has. All three are O(1) or O(V2_NEP) with no allocation or
     * blocking, so they are safe on the trap path (no nested trap). */
    kernel_monitor_tick();   /* kernel uptime + per-subsystem clock */
    ipc_deadlock_tick();     /* wait-for graph clock (deadlock timeouts) */
    /* One tray-clock + net-tick wake per second: 100 ticks of 10 ms.
     * Cheap enough to live on the trap path (one compare, at most two
     * ORs), and they are the only periodic events the idle desktop and
     * the parked net service have. */
    {
        static unsigned clock_wake_ticks = 0;
        if (++clock_wake_ticks >= 100u) /* 1 s at the 10 ms tick (hz/100) */
        {
            clock_wake_ticks = 0;
            clock_wake_display();
            net_tick_wake();
        }
    }
    /* R2.5: detect and break a circular wait on the scheduling clock, so a
     * cycle does not require the all-blocked halt path to be noticed. */
    if (ipc_deadlock_check_cycle())
        (void)ipc_deadlock_break(&deadlock_ops);
    /* Never preempt the kernel's own S-mode context. kboot() enables SIE
     * before it finishes spawning the services, so a timer tick there used to
     * switch to an already-runnable U thread and never come back: enter_thread
     * enters U-mode unconditionally (u_enter clears SPP), while thread 0 is
     * T_PARKED. kboot was then abandoned mid-spawn loop — under OVMF the tick
     * landed after the tty spawn, so vault/cryptblk/gui were never spawned and
     * the shell deadlocked waiting for their pongs ("no runnable left"). The
     * halt guard above is the one S-mode context that must switch; everything
     * else returns to the interrupted kernel code. */
    uint64_t sstatus_v;
    asm volatile("csrr %0, sstatus" : "=r"(sstatus_v));
    if ((sstatus_v >> 8) & 1UL) /* SPP=1: trapped from S-mode */
        return;
    /* Timer preemption: rotate from the current TID so runnable
     * peers receive a turn before this thread is selected again. */
#if KERNEL_MONITOR_ENABLED
    sched_switches_preemptive++;
#endif
    int n = pick_next();
    if (n < 0)
        halt_no_runnable();
    enter_thread(n);
}

#endif /* SCHED_TICK_H */
