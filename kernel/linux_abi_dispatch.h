/*
 * linux_abi_dispatch.h - trapped syscall dispatch switch.
 *
 * Verbatim split from linux_abi.c; included only by linux_abi.c as
 * the single kernel translation unit. Not standalone: shares file-
 * scope statics and helpers with earlier sections of the TU.
 */
#ifndef LINUX_ABI_DISPATCH_H
#define LINUX_ABI_DISPATCH_H

/* Signal frame layout (Linux riscv64 rt_sigframe):
 * [siginfo 128B][ucontext: flags, link, stack(24), sigmask(128B slot),
 * mcontext: gregs[32] (pc,ra,sp,gp,tp,...,t6), fpregs zeroed]. The
 * handler-visible ucontext matches musl's ucontext_t offsets; the
 * 1616-byte allocation covers the Q FP state musl reserves. */
#define LIN_SIGINFO_SZ 128UL
#define LIN_UC_OFF 128UL
#define LIN_UC_SIGMASK_OFF 168UL /* within the frame: UC header + slot */
#define LIN_MC_OFF (LIN_UC_OFF + 168UL)
#define LIN_FRAME_TOTAL 1616UL
#define LIN_SA_NODEFER 0x40000000UL
#define LIN_SA_RESETHAND 0x80000000UL

static uint8_t lin_sigframe_buf[LIN_FRAME_TOTAL];

/* Act on pending signals at a syscall boundary. Handlers (when
 * installed) get a full frame; DFL/IGN use the default dispositions.
 * resume_pc/resume_a0 are where rt_sigreturn must bring the thread
 * back (normal return: sepc+4 and the syscall result). Returns 2 when
 * a handler frame was installed (sepc/a0 already redirected: the
 * dispatcher must not advance sepc or overwrite a0), 1 when this
 * thread already switched away (self-stop via sys_yield, which
 * advanced sepc), 0 to continue the normal return. Terminate goes
 * through lin_exit (noreturn). */
static int lin_deliver_signals(int tid, uint64_t resume_pc, uint64_t resume_a0)
{
    uctx_t *t = &threads[tid];
    uint64_t sig;
    for (sig = 1u; sig <= 64u; sig++)
    {
        uint64_t bit = 1ULL << (sig - 1u);
        uint64_t handler;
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
        if (sig != 18u && !(t->sig_ignored & bit))
        {
            handler = t->sig_handlers[sig - 1u];
            if (handler > 1u && (t->sig_blocked & bit))
                continue; /* blocked handler: signal stays pending */
        }
        t->sig_pending &= ~bit;
        if (sig == 18u) /* SIGCONT: resume already applied by lin_kill */
            continue;
        if (t->sig_ignored & bit)
            continue;
        handler = t->sig_handlers[sig - 1u];
        if (handler > 1u)
        {
            uint8_t *f = lin_sigframe_buf;
            unsigned long sp = (unsigned long)t->regs[2];
            unsigned long newsp = (sp - LIN_FRAME_TOTAL) & ~15UL;
            unsigned long k;
            uint64_t flags = t->sig_flags[sig - 1u];
            if (flags & LIN_SA_RESETHAND)
            {
                t->sig_handlers[sig - 1u] = 0;
                t->sig_ignored &= ~bit;
            }
            if (newsp < V2_U_END || !lin_range_ok(tid, (uintptr_t)newsp,
                                                  LIN_FRAME_TOTAL, V2_RIGHT_W))
                lin_exit(tid, 128u + 11u); /* no stack for the frame: SIGSEGV */
            for (k = 0; k < LIN_FRAME_TOTAL; k++) /* bound: frame size */
                f[k] = 0;
            *(int *)(f + 0) = (int)sig;                  /* si_signo */
            *(int *)(f + 4) = 0;                         /* si_errno */
            *(int *)(f + 8) = -1;                        /* si_code = SI_USER */
            *(int *)(f + 16) = (int)t->sig_sender;       /* si_pid */
            *(int *)(f + 20) = 0;                        /* si_uid */
            *(uint64_t *)(f + LIN_UC_OFF + 40u) =        /* uc_sigmask[0] */
                (flags & LIN_SA_NODEFER) ? t->sig_blocked
                                         : (t->sig_blocked | bit);
            *(uint64_t *)(f + LIN_MC_OFF) = resume_pc;   /* gregs[0] = pc */
            for (k = 1; k < 32u; k++) /* bound: 31 saved regs */
                *(uint64_t *)(f + LIN_MC_OFF + k * 8u) =
                    (k == 10u) ? resume_a0 : t->regs[k];
            u_write_bytes(f, (uintptr_t)newsp, LIN_FRAME_TOTAL);
            if (!(flags & LIN_SA_NODEFER))
                t->sig_blocked |= bit;
            t->sig_blocked |= t->sig_masks[sig - 1u] & ~bit; /* sa_mask extras (never self) */
            /* riscv64 Linux returns handlers through a vdso
             * rt_sigreturn trampoline and ignores sa_restorer (musl's
             * is an empty function); ours is the .utext trampoline. */
            t->regs[1] = (uint64_t)(uintptr_t)&linux_rt_sigreturn_trampoline;
            t->regs[2] = newsp;
            t->regs[10] = sig;
            t->regs[11] = newsp;
            t->regs[12] = newsp + LIN_UC_OFF;
            t->sepc = handler;
            return 2;
        }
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
        rc = lin_sigprocmask(tid, t->regs[10], t->regs[11], t->regs[12], t->regs[13]);
        break;
    case LIN_ACT_SIGPENDING:
        rc = lin_sigpending(tid, t->regs[10], t->regs[11]);
        break;
    case LIN_ACT_SIGTIMEDWAIT:
        /* rt_sigtimedwait(set, info, timeout, sigsetsize): dequeue, no
         * handler runs for a signal taken this way. */
        rc = lin_sigtimedwait(tid, t->regs[10], t->regs[11], t->regs[12]);
        break;
    case LIN_ACT_SIGRETURN: {
        /* Restore the interrupted context from the signal frame at sp
         * (info 128B + uc; gregs at frame+296). No sepc advance and no
         * rc writeback: the restored a0/pc are the result. A frame that
         * does not validate is a fatal user error (SIGSEGV exit). */
        unsigned long sp = (unsigned long)t->regs[2];
        uint64_t mc[32];
        uint64_t saved_mask;
        unsigned long k;
        if (!lin_range_ok(tid, (uintptr_t)sp, LIN_MC_OFF + 256u, V2_RIGHT_R))
            lin_exit(tid, 128u + 11u);
        u_read_bytes(mc, (uintptr_t)(sp + LIN_MC_OFF), sizeof(mc));
        u_read_bytes(&saved_mask, (uintptr_t)(sp + LIN_UC_OFF + 40u), 8);
        for (k = 1; k < 32u; k++) /* bound: 31 saved regs */
            t->regs[k] = mc[k];
        t->sepc = mc[0];
        t->sig_blocked = saved_mask;
        t->sig_stopped = 0;
        /* A further pending signal delivers immediately on the restored
         * context (frame pc = restored pc). */
        (void)lin_deliver_signals(tid, t->sepc, t->regs[10]);
        return 1;
    }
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
    case LIN_ACT_GETRANDOM:
        rc = lin_getrandom(tid, t->regs[10], t->regs[11], t->regs[12]);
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
    /* Signal delivery at the syscall boundary. A self-stop already
     * advanced sepc inside sys_yield and switched away (1), and a
     * handler frame already redirected sepc/a0 (2): neither may be
     * advanced or overwritten here. */
    if (lin_deliver_signals(tid, t->sepc + 4u, (uint64_t)rc))
        return 1;
    t->sepc += 4;
    t->regs[10] = (uint64_t)rc;
    return 1;
}

#endif /* LINUX_ABI_DISPATCH_H */
