/*
 * linux_abi_dispatch.h - trapped syscall dispatch switch.
 *
 * Verbatim split from linux_abi.c; included only by linux_abi.c as
 * the single kernel translation unit. Not standalone: shares file-
 * scope statics and helpers with earlier sections of the TU.
 */
#ifndef LINUX_ABI_DISPATCH_H
#define LINUX_ABI_DISPATCH_H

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
    t->sepc += 4;
    t->regs[10] = (uint64_t)rc;
    return 1;
}

#endif /* LINUX_ABI_DISPATCH_H */
