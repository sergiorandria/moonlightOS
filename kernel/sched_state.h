/*
 * sched_state.h - thread table, endpoint/cap tables and deadlock effects.
 *
 * Verbatim split from sched.c; included only by sched.c as the single
 * kernel translation unit. Not standalone: shares scheduler state and
 * helpers defined earlier in the TU.
 */
#ifndef SCHED_STATE_H
#define SCHED_STATE_H

/* SIE masks (SSIE/STIE/SEIE) come from platform.h via kinternal.h. */

uctx_t threads[NTHREADS];
uint8_t qube_of[NTHREADS];   /* qube label per thread (qube.h) */
unsigned long qube_next = 2; /* next fresh label; 0/1 taken at boot */
#if defined(__riscv)
hart_state_t hart_states[V2_SMP_MAX_HARTS]; /* tp-relative per-hart state */
#else
int cur;
#endif
unsigned long tick __attribute__((unused)) = 0; /* Timer ticks (debug only) */

/* Scheduler statistics for fairness monitoring (exported: kinternal.h). */
unsigned long sched_ticks[NTHREADS];         /* Ticks each thread has run */
unsigned long sched_switches_total = 0;      /* Total context switches */
unsigned long sched_switches_voluntary = 0;  /* Yield-induced switches */
unsigned long sched_switches_preemptive = 0; /* Timer-induced switches */

v2_ep_t eps[V2_NEP];
_Static_assert(V2_NEP <= V2_CAP_THREADS, "endpoint count rides the thread cap (EP i owned by tid i)");
v2_caps_t caps;

/* R2.5: effects the deadlock breaker needs. Keeping the policy in
 * ipc_deadlock.c and the thread/queue effects here lets the resolver be
 * host-tested with spies while the kernel binds the real scheduler. */
static int deadlock_drop_send(int ep, int sender)
{
    if (ep < 0 || ep >= V2_NEP || sender < 0)
        return 0;
    return v2_q_drop_last(&eps[ep], (unsigned long)sender);
}

static void deadlock_wake(int tid, int status)
{
    if (tid < 0 || tid >= NTHREADS)
        return;
    if (threads[tid].state != T_BLOCKED || threads[tid].wait_kind != V2_WK_SEND)
        return;
    threads[tid].state = T_RUNNABLE;
    threads[tid].wait_kind = V2_WK_NONE;
    threads[tid].regs[10] = (uint64_t)(long)status;
    kputs("DLK: broke wait cycle at tcb=");
    kputdec((unsigned long)tid);
}

static const ipc_deadlock_ops_t deadlock_ops = {deadlock_drop_send, deadlock_wake};

#endif /* SCHED_STATE_H */
