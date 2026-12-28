/*
 * linux_abi_dispatch.h - trapped syscall dispatch switch.
 *
 * Verbatim split from linux_abi.c; included only by linux_abi.c as
 * the single kernel translation unit. Not standalone: shares file-
 * scope statics and helpers with earlier sections of the TU.
 */
#ifndef LINUX_ABI_DISPATCH_H
#define LINUX_ABI_DISPATCH_H

/* Act on pending signals with default dispositions (stage 1: handlers
 * are refused at install, so every delivered signal is DFL or IGN).
 * Returns 1 when this thread already switched away (self-stop via
 * sys_yield, which advanced sepc): the dispatcher must not advance it
 * again. Terminate goes through lin_exit (noreturn). */
static int lin_deliver_signals(int tid)
{
    uctx_t *t = &threads[tid];
    uint64_t sig;
    for (sig = 1u; sig <= 64u; sig++)
    {
        uint64_t bit = 1ULL << (sig - 1u);
        if (!(t->sig_pending & bit))
            continue;
        if (sig == 19u) /* SIGSTOP: uncatchable, always stops */
        {
            t->sig_pending &= ~bit;
            t->sig_stopped = 1;
            t->state = T_PARKED;
            t->regs[10] = 0;
            t->sepc += 4u; /* sys_yield will not return through dispatch */
            sys_yield();
            return 1;
        }
        t->sig_pending &= ~bit;
        if (sig == 18u) /* SIGCONT: resume already applied by lin_kill */
            continue;
        if (t->sig_ignored & bit)
            continue;
        if (lin_sig_default_stop(sig))
        {
            t->sig_stopped = 1;
            t->state = T_PARKED;
            t->regs[10] = 0;
            t->sepc += 4u;
            sys_yield();
            return 1;
        }
        if (lin_sig_default_term(sig))
            lin_exit(tid, 128u + sig);
        /* ignore-default signals (CHLD/URG/WINCH/realtime): drop */
    }
    return 0;
}

/* mprotect(addr, len, prot): the range must be mapped and page-aligned, and
 * that is the whole contract stage 1 can keep. Protection is NOT enforced -
 * it does not have to be: what a thread may touch is decided by the caps
 * model before any access, not by PTE flags, so there is no protection state
 * for mprotect to change. Accepting it lets a self-relocating binary (and a
 * RELRO pass) make progress; refusing it would break programs for no gain.
 * `prot` is validated only for the flags Linux defines. */
static int64_t lin_mprotect(int tid, uint64_t addr, uint64_t len, uint64_t prot)
{
    if (len == 0 || (addr & 4095UL) != 0)
        return lin_abi_err(LIN_EINVAL);
    if ((prot & ~(uint64_t)7) != 0) /* PROT_READ|WRITE|EXEC only */
        return lin_abi_err(LIN_EINVAL);
    if (!lin_range_ok(tid, (uintptr_t)addr, (unsigned long)len, 0))
        return lin_abi_err(LIN_ENOMEM);
    return 0;
}

/* clock_gettime/getres. `ticks` is rdtime(), which is the counter the
 * scheduler already uses, so MONOTONIC advances at the rate this kernel
 * believes time passes - there is no second notion of time to drift against.
 * REALTIME (and COARSE) reads the Goldfish RTC (ns since epoch; -ENOSYS
 * when the DTB had no RTC node). CPU-time clocks convert the caller's
 * sched_ticks run counter at the tick rate. */
static int64_t lin_clock(int tid, uint64_t id, uint64_t uts, int is_res, uint64_t now)
{
    uint64_t tv[2];
    if (!lin_abi_clock_ok(id))
        return lin_abi_err(LIN_ENOSYS);
    if (!lin_range_ok(tid, (uintptr_t)uts, sizeof(tv), V2_RIGHT_W))
        return lin_abi_err(LIN_EINVAL);
    if (is_res && (id == (uint64_t)LIN_CLOCK_REALTIME || id == (uint64_t)LIN_CLOCK_REALTIME_COARSE))
    {
        tv[0] = 0;
        tv[1] = 1; /* Goldfish RTC ticks in nanoseconds */
    }
    else if (is_res)
    {
        uint64_t hz = v2_tick_hz();
        tv[0] = 0;
        tv[1] = hz != 0 ? 1000000000ULL / hz : LIN_CLOCK_RES_NS;
    }
    else if (id == (uint64_t)LIN_CLOCK_REALTIME || id == (uint64_t)LIN_CLOCK_REALTIME_COARSE)
    {
        uint64_t ns;
        if (!v2_rtc_read_ns(&ns))
            return lin_abi_err(LIN_ENOSYS);
        tv[0] = ns / 1000000000ULL;
        tv[1] = ns % 1000000000ULL;
    }
    else if (id == (uint64_t)LIN_CLOCK_PROCESS_CPUTIME || id == (uint64_t)LIN_CLOCK_THREAD_CPUTIME)
    {
        uint64_t hz = v2_tick_hz();
        tv[0] = lin_tv_sec_hz((uint64_t)sched_ticks[tid], hz);
        tv[1] = lin_tv_nsec_hz((uint64_t)sched_ticks[tid], hz);
    }
    else
    {
        uint64_t hz = v2_tick_hz();
        tv[0] = lin_tv_sec_hz(now, hz);
        tv[1] = lin_tv_nsec_hz(now, hz);
    }
    u_copy_out((uintptr_t)uts, tv, sizeof(tv) / sizeof(tv[0]));
    return 0;
}

/* Translate one trapped syscall. Returns 1 when it was consumed (it always
 * is: an unknown number is -ENOSYS, which a Linux program understands). */
int linux_abi_dispatch(int tid)
{
    uctx_t *t = &threads[tid];
    uint64_t nr = t->regs[17]; /* a7 */
    int64_t rc;

    switch (lin_abi_action(nr))
    {
    case LIN_ACT_WRITE:
        rc = lin_write(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_WRITEV:
        rc = lin_writev(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_READ:
        rc = lin_read(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_CLOSE:
        rc = lin_close(tid, t->regs[10]);
        break;
    case LIN_ACT_OPENAT:
        rc = lin_openat(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_GETCWD:
        rc = lin_getcwd(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_EXIT:
        lin_exit(tid, t->regs[10]); /* does not return */
    case LIN_ACT_BRK:
        rc = lin_brk(tid, t->regs[10]);
        break;
    case LIN_ACT_MMAP:
        rc = lin_mmap(tid, t->regs[10], t->regs[11], t->regs[12], t->regs[13], t->regs[14], t->regs[15]);
        break;
    case LIN_ACT_MUNMAP:
        rc = lin_munmap(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_GETPID:
    case LIN_ACT_GETTID:
    case LIN_ACT_SET_TID:
        /* Linux never returns 0 or a negative pid; +1 keeps tid 0 valid.
         * set_tid_address returns the caller's tid too, and the pointer it
         * was given is a futex/waitv hook: there are no non-main threads a
         * parent could join on, so it is recorded nowhere (documented). */
        rc = (int64_t)tid + 1;
        break;
    case LIN_ACT_GETUID:
        rc = 0; /* one uid exists; there is no user database to consult */
        break;
    case LIN_ACT_ROBUST:
        /* A robust futex list exists so a dying thread releases locks. There
         * are no futexes to release, so there is nothing to record or walk. */
        rc = 0;
        break;
    case LIN_ACT_SIGPROCMASK:
        /* A mask is only observable through delivery, and nothing is ever
         * delivered: accepting it does not change any behaviour a program
         * can see, unlike accepting a handler (which it would rely on). */
        rc = 0;
        break;
    case LIN_ACT_SIGACTION:
        rc = lin_sigaction(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_UNAME:
        rc = lin_uname(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_MPROTECT:
        rc = lin_mprotect(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_CLOCK_GETTIME:
        rc = lin_clock(tid, t->regs[10], t->regs[11], 0, rdtime());
        break;
    case LIN_ACT_CLOCK_GETRES:
        rc = lin_clock(tid, t->regs[10], t->regs[11], 1, rdtime());
        break;
    case LIN_ACT_PRLIMIT:
        rc = lin_prlimit(tid, t->regs[10], t->regs[11], t->regs[12], t->regs[13]);
        break;
    case LIN_ACT_KILL:
        /* kill(pid, sig) / tkill(tid, sig): args (a0=target, a1=sig);
         * tgkill(tgid, tid, sig): args (a1=target, a2=sig). */
        if (nr == LIN_SYS_TGKILL)
            rc = lin_kill(tid, t->regs[11], t->regs[12]);
        else
            rc = lin_kill(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_YIELD:
        /* A real reschedule through the native path. sys_yield() advances
         * sepc itself (it is what V2_YIELD calls), so doing it here too would
         * skip the instruction after the ecall - an earlier version faulted on exactly
         * that when this was first written. The result goes in a0 before the
         * switch, so the thread sees 0 when it is scheduled again. */
        t->regs[10] = 0;
        sys_yield();
        return 1;
    default:
        /* The one place a gap becomes visible instead of silent. -ENOSYS is
         * what the program needs; the line is what the person porting it
         * needs, and it prints once per number. */
        lin_note_unknown(tid, nr);
        rc = lin_abi_err(LIN_ENOSYS);
        break;
    }
    /* Default-disposition delivery at the syscall boundary (stage 1:
     * handlers are refused at install). A self-stop already advanced
     * sepc inside sys_yield and switched away: do not advance twice. */
    if (lin_deliver_signals(tid))
        return 1;
    t->sepc += 4;
    t->regs[10] = (uint64_t)rc;
    return 1;
}

#endif /* LINUX_ABI_DISPATCH_H */
