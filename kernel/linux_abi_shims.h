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
    uint64_t sa[4]; /* struct sigaction: handler, flags, restorer, mask */
    if (!lin_sig_valid(sig))
        return lin_abi_err(LIN_EINVAL);
    if (act == 0)
        return old == 0 ? 0 : lin_abi_err(LIN_ENOSYS);
    if (!lin_range_ok(tid, (uintptr_t)act, sizeof(sa), V2_RIGHT_R))
        return lin_abi_err(LIN_EINVAL);
    u_read_bytes(sa, (uintptr_t)act, sizeof(sa));
    if (!lin_abi_sigaction_ok(sa[0]))
        return lin_abi_err(LIN_ENOSYS); /* handler delivery: stage 2 */
    /* Store the disposition kernel-side so kill() delivery honours it.
     * SIGKILL/SIGSTOP are uncatchable: IGN there is a no-op (as on Linux). */
    if (sig != 9u && sig != 19u)
    {
        if (sa[0] == (uint64_t)LIN_SIG_IGN)
            threads[tid].sig_ignored |= (1ULL << (sig - 1u));
        else
            threads[tid].sig_ignored &= ~(1ULL << (sig - 1u));
    }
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
    return 0;
}


#endif /* LINUX_ABI_SHIMS_H */
