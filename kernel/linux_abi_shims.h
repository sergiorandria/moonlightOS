/*
 * linux_abi_shims.h - identity, signal, protection and clock shims.
 *
 * Verbatim split from linux_abi.c; included only by linux_abi.c as
 * the single kernel translation unit. Not standalone: shares file-
 * scope statics and helpers with earlier sections of the TU.
 */
#ifndef LINUX_ABI_SHIMS_H
#define LINUX_ABI_SHIMS_H

/* uname(buf): all six 65-byte fields, in Linux's order. The buffer must be
 * writable in the caller's window (caps model, not the PTE) and big enough
 * for the whole struct: Linux has no short utsname, so a 100-byte buffer is
 * -EINVAL rather than a partial fill. */
static int64_t lin_uname(int tid, uint64_t ubuf, uint64_t len)
{
    char uts[LIN_UTS_BYTES];
    static const char *const fields[LIN_UTS_FIELDS] = {LIN_UTS_SYSNAME, LIN_UTS_NODENAME, LIN_UTS_RELEASE,
                                                       LIN_UTS_VERSION, LIN_UTS_MACHINE, LIN_UTS_DOMAIN};
    if (!lin_abi_utsname_len_ok((unsigned long)len))
        return lin_abi_err(LIN_EINVAL);
    if (!lin_range_ok(tid, (uintptr_t)ubuf, (unsigned long)LIN_UTS_BYTES, V2_RIGHT_W))
        return lin_abi_err(LIN_EINVAL);
    for (int f = 0; f < LIN_UTS_FIELDS; f++) /* bound: LIN_UTS_FIELDS */
    {
        char *dst = uts + f * LIN_UTS_FIELD_LEN;
        const char *src = fields[f];
        int i = 0;
        while (src[i] && i < LIN_UTS_FIELD_LEN - 1) /* bound: one field */
        {
            dst[i] = src[i];
            i++;
        }
        while (i < LIN_UTS_FIELD_LEN) /* bound: one field */
            dst[i++] = 0;
    }
    u_write_bytes(uts, (uintptr_t)ubuf, (unsigned long)LIN_UTS_BYTES);
    return 0;
}

/* rt_sigaction(sig, act, old, sigsetsize). Only SIG_DFL/SIG_IGN succeed (see
 * lin_abi_sigaction_ok). Nothing tracks an installed action, so asking for the
 * old one is -ENOSYS instead of a buffer of stale bytes. */
static int64_t lin_sigaction(int tid, uint64_t sig, uint64_t act, uint64_t old)
{
    uint64_t i = sig - 1u;
    uint64_t sa[4]; /* handler, flags, restorer, mask[2] as u32s (32B) */
    if (!lin_sig_valid(sig))
        return lin_abi_err(LIN_EINVAL);
    if (old != 0)
    {
        uint64_t ob[4];
        unsigned long k;
        for (k = 0; k < 4u; k++) /* bound: 4 (sigaction words) */
            ob[k] = 0;
        ob[0] = threads[tid].sig_handlers[i];
        ob[1] = threads[tid].sig_flags[i];
        ob[2] = threads[tid].sig_restorer[i];
        ob[3] = threads[tid].sig_masks[i];
        if (!lin_range_ok(tid, (uintptr_t)old, sizeof(ob), V2_RIGHT_W))
            return lin_abi_err(LIN_EINVAL);
        u_write_bytes(ob, (uintptr_t)old, sizeof(ob));
    }
    if (act == 0)
        return 0;
    if (!lin_range_ok(tid, (uintptr_t)act, sizeof(sa), V2_RIGHT_R))
        return lin_abi_err(LIN_EINVAL);
    u_read_bytes(sa, (uintptr_t)act, sizeof(sa));
    /* SIGKILL/SIGSTOP are uncatchable: install is accepted, ignored. */
    if (sig == 9u || sig == 19u)
        return 0;
    threads[tid].sig_handlers[i] = sa[0];
    threads[tid].sig_flags[i] = sa[1];
    threads[tid].sig_restorer[i] = sa[2];
    threads[tid].sig_masks[i] = sa[3];
    if (sa[0] == (uint64_t)LIN_SIG_IGN)
        threads[tid].sig_ignored |= (1ULL << i);
    else
        threads[tid].sig_ignored &= ~(1ULL << i);
    return 0;
}

/* rt_sigprocmask(how, set, old, size): size is the user sigset size (8). */
static int64_t lin_sigprocmask(int tid, uint64_t how, uint64_t set, uint64_t old,
                               uint64_t size)
{
    uint64_t prev = threads[tid].sig_blocked;
    uint64_t nw = prev;
    if (size != 8u)
        return lin_abi_err(LIN_EINVAL);
    if (old != 0)
    {
        if (!lin_range_ok(tid, (uintptr_t)old, 8, V2_RIGHT_W))
            return lin_abi_err(LIN_EINVAL);
        u_write_bytes(&prev, (uintptr_t)old, 8);
    }
    if (how == 2u) /* SIG_SETMASK */
    {
        if (set == 0)
            return lin_abi_err(LIN_EFAULT);
    }
    else if (how != 0u && how != 1u) /* SIG_BLOCK / SIG_UNBLOCK */
        return lin_abi_err(LIN_EINVAL);
    if (set != 0)
    {
        uint64_t m;
        if (!lin_range_ok(tid, (uintptr_t)set, 8, V2_RIGHT_R))
            return lin_abi_err(LIN_EINVAL);
        u_read_bytes(&m, (uintptr_t)set, 8);
        if (how == 0u)
            nw = prev | m;
        else if (how == 1u)
            nw = prev & ~m;
        else
            nw = m;
    }
    threads[tid].sig_blocked = nw;
    return 0;
}

/* rt_sigpending(set, size): pending & ~blocked, as Linux reports. */
static int64_t lin_sigpending(int tid, uint64_t set, uint64_t size)
{
    uint64_t p;
    if (size != 8u)
        return lin_abi_err(LIN_EINVAL);
    if (!lin_range_ok(tid, (uintptr_t)set, 8, V2_RIGHT_W))
        return lin_abi_err(LIN_EINVAL);
    p = threads[tid].sig_pending & ~threads[tid].sig_blocked;
    u_write_bytes(&p, (uintptr_t)set, 8);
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

/* kill(pid, sig) / tkill(tid, sig) / tgkill(tgid, tid, sig), normalized by
 * the dispatcher to (target pid or 0=self, sig). Pids are tid+1 in this
 * personality, so pid 0 is the caller and pid N targets thread N-1.
 * Only Linux-personality targets accept signals (a native V2 thread has
 * no signal state to deliver to): anything else is -ESRCH. A zero signal
 * is an existence check. SIGCONT on a stopped target clears the stop and
 * makes it runnable again. */
static int64_t lin_kill(int tid, uint64_t pid_arg, uint64_t sig)
{
    int target;
    uctx_t *t;
    if (!lin_sig_valid(sig) && sig != 0u)
        return lin_abi_err(LIN_EINVAL);
    if (pid_arg == 0u)
        target = tid;
    else
    {
        if (pid_arg > (uint64_t)NTHREADS)
            return lin_abi_err(LIN_ESRCH);
        target = (int)pid_arg - 1;
    }
    t = &threads[target];
    if (t->personality != LINUX_PERSONALITY || t->state == T_DEAD)
        return lin_abi_err(LIN_ESRCH);
    if (sig == 0u)
        return 0;
    if (sig == 18u && t->sig_stopped) /* SIGCONT resumes a stopped target */
    {
        t->sig_stopped = 0;
        t->state = T_RUNNABLE;
    }
    t->sig_pending |= (1ULL << (sig - 1u));
    t->sig_sender = (uint64_t)tid + 1u;
    return 0;
}


#endif /* LINUX_ABI_SHIMS_H */
