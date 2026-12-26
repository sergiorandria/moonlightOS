/* sched.c - thread table, scheduler, kernel object state (SRP: scheduling).
 *
 * Split out of kboot.c (SOLID Sprint 1). Owns the runnable state machine
 * and the tick preemption policy. */
#include <stdint.h>

#include "caps.h"
#include "ipc.h"
#include "ipc_deadlock.h"
#include "kernel_monitor.h"
#include "kinternal.h"
#include "platform.h"
#include "power.h" /* v2_machine_reset: halt watchdog escalation */
#include "sched_pick.h" /* pure pick model (Isabelle V2_A bridge) */
#include "spinlock.h"   /* v2_bkl: SMP step-1 big kernel lock */
#include "services.h" /* T_GUI: the tray-clock wake target */

/* SIE fence masks (SIE_MASK_STIE / SIE_MASK_STIE_SEIE) come from platform.h
 * via kinternal.h (RISC-V Privileged Spec Ch.4: SSIE=bit1, STIE=bit5,
 * SEIE=bit9). Included directly for clarity. */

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
    kputs("\n");
}

static const ipc_deadlock_ops_t deadlock_ops = {deadlock_drop_send, deadlock_wake};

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

uint8_t *v2_hart_stack_top(unsigned long hart)
{
    if (hart == 0)
        return kstack_top;
    if (hart >= V2_SMP_MAX_HARTS)
        return kstack_top; /* unreachable: _start_hart parks OOB harts */
    return kstacks[hart] + V2_HART_STACK_SIZE;
}

/* Usable trap top = physical top - 24; preset hart_state* at usable+16
 * (above the usable stack, unreachable by handler frames; see trap.S). */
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
        __asm__ volatile("mv tp, %0" ::"r"(h) : "memory");
    }
    spinlock_acquire(&v2_bkl);
    v2_harts_online++;
    spinlock_release(&v2_bkl);
    /* Step 2b: schedule here too (halt area first, timer wakeups). */
    cur_ctx = &halt_ctx;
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

/* Hart0 side: HSM-start secondaries, bounded-wait (1 s), report. */
void smp_start_secondaries(void)
{
    unsigned long nh = v2_hart_count();
    unsigned long h, want;
    uint64_t t0;
    if (nh > V2_SMP_MAX_HARTS)
        nh = V2_SMP_MAX_HARTS;
    spinlock_init(&v2_bkl);
    v2_harts_online = 1;
    if (nh <= 1u)
    {
        kputs("SMP: 1 hart (single-hart)\n");
        return;
    }
    for (h = 1; h < nh; h++)
        (void)sbi_hart_start(h, (unsigned long)_start_hart, 0);
    t0 = rdtime();
    want = nh;
    /* Busy-poll, NOT wfi (sret returns to the wfi itself; body never runs). */
    while (v2_harts_online < want && rdtime() - t0 < v2_tick_hz())
        asm volatile("" ::: "memory");
    kputs("SMP: ");
    kputdec(v2_harts_online);
    kputs(" harts online (BKL step 2b: all harts schedule)\n");
    if (v2_harts_online < want)
        kputs("SMP: warn short online count\n");
}
/* K9: page-aligned and preceded by a linker-reserved guard page
 * (linker.ld _trap_guard); pagetable_init leaves the guard unmapped. */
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
    /* No runnable threads - potential deadlock or idle state */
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
     * sie should read 0x220 minus STIE (timer parked); SEIE must stay set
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
    asm volatile("csrr %0, sie" : "=r"(sie_v));
    /* Idle = at least one thread parked in WAIT, i.e. an external IRQ can
     * still make progress. Without one this is a genuine deadlock. */
    idle = halt_has_irq_waiter();
    if (idle)
    {
        static int idle_announced = 0;
        if (!idle_announced)
        {
            idle_announced = 1;
            kputs("IDLE: all threads waiting; cpu parked for an interrupt\n");
        }
    }
    else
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
        kputs("\n");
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
    /* SIE watchdog (input-death mitigation): SEIE must be set at park
     * or no external IRQ can ever wake WFI. If a prior critical section
     * leaked SEIE-clear (e.g. mismatched csrc/csrs masks), count it,
     * report, and repair so the hart stays reachable. This must fire
     * zero times on a healthy tree; any print here is a pairing bug. */
    {
        static unsigned long sie_watchdog_repairs = 0;
        if ((sie_v & SIE_MASK_SEIE) == 0)
        {
            sie_watchdog_repairs++;
            kputs("HALT-WDOG: SEIE clear at park, repairing n=");
            kputdec(sie_watchdog_repairs);
            kputs(" entry sie=");
            kputhex(sie_v);
            kputs("\n");
            asm volatile("csrs sie, %0" ::"r"(SIE_MASK_SEIE) : "memory");
        }
    }
    /* Park-timer hygiene: the periodic tick is still armed, so a pending
     * timer would wake WFI, print "[tick ...]" spam after the marker, and
     * re-arm (repeating forever). Push stimecmp to the end of time and
     * clear STIE BEFORE the loop so the marker prints exactly once and
     * the CPU truly parks.
     *
     * NOTE: We only clear STIE (timer), NOT SEIE (external IRQs). This
     * allows virtio IRQs (input, net, blk) to wake the CPU from halt
     * via the trap path. The pattern is:
     *   - SIE_MASK_STIE_SEIE: full disable for atomic sections (IPC, IRQ wake)
     *   - SIE_MASK_STIE only: timer-only disable (halt context, keep external IRQs) */
    if (idle)
    {
        sbi_set_timer(~0UL);
        asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE) : "memory"); /* clear STIE only, keep SEIE for IRQ wake */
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
        *(hart_state_t **)(htop + 16u) = v2_this_hart(); /* trap-entry preset slot */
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

/* Wall-clock wake for the taskbar tray.
 *
 * The display server blocks in WAIT and has no timer of its own, so without
 * this the tray clock would freeze until the next mouse move. The scheduler
 * already ticks at 100 ms (TICK_DELTA); every tenth tick it hands tid 10 the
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
    /* One tray-clock + net-tick wake per second: 10 ticks of 100 ms.
     * Cheap enough to live on the trap path (one compare, at most two
     * ORs), and they are the only periodic events the idle desktop and
     * the parked net service have. */
    {
        static unsigned clock_wake_ticks = 0;
        if (++clock_wake_ticks >= 10u)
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
