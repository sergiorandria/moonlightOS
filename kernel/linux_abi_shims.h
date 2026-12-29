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

/* rt_sigaction(sig, act, old, sigsetsize): the handler/flags/restorer/mask
 * are stored kernel-side and delivered at syscall boundaries (see
 * linux_abi_dispatch.h); SIG_IGN sets the ignored bit. Asking for the old
 * action reads the stored quadruple back. */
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
    if (t->state == T_DEAD)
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


/* getrandom(buf, len, flags): vault ENTROPY_REQ service (EP8, tag 12),
 * 32 fresh DRBG bytes per reply. Resumable: a blocking request that
 * cannot complete now parks the thread with sepc rewound to the ecall
 * (sched_tick wakes it when the reply lands; the re-trap drains it).
 * GRND_NONBLOCK returns -EAGAIN instead of parking and keeps the
 * pending state so the next call drains the in-flight reply. */
static int lin_grnd_take(int tid, uint64_t *words)
{
    v2_ep_t *e = &eps[tid];
    v2_slot_t slot;
    unsigned long snd;
    if (e->send_len == 0)
        return 0;
    if (v2_q_take_send(e, &slot) != V2_OK)
        return 0;
    snd = slot.sender;
    if (snd < (unsigned long)NTHREADS && threads[snd].state == T_BLOCKED &&
        threads[snd].wait_kind == V2_WK_SEND)
    {
        asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory");
        if (threads[snd].state == T_BLOCKED && threads[snd].wait_kind == V2_WK_SEND)
        {
            threads[snd].state = T_RUNNABLE;
            threads[snd].wait_kind = V2_WK_NONE;
            ipc_deadlock_wait_end((int)snd);
            threads[snd].regs[10] = (uint64_t)V2_OK;
        }
        asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory");
    }
    if (slot.len != 4u || snd != 8u || qube_of[snd] != 6u)
        return 0; /* foreign/short: dropped, never trusted */
    for (unsigned long k = 0; k < 4u; k++) /* bound: 4 (reply words) */
        words[k] = slot.words[k];
    return 1;
}

static int64_t lin_getrandom(int tid, uint64_t buf, uint64_t len, uint64_t flags)
{
    uctx_t *t = &threads[tid];
    const uint64_t req[1] = {12u}; /* ENTROPY_REQ */
    if (flags & ~7u) /* NONBLOCK | RANDOM | INSECURE */
        return lin_abi_err(LIN_EINVAL);
    if (!t->grnd_pending)
    {
        if (len == 0u)
            return 0;
        if (!lin_range_ok(tid, (uintptr_t)buf, (unsigned long)len, V2_RIGHT_W))
            return lin_abi_err(LIN_EFAULT);
        t->grnd_buf = buf;
        t->grnd_remain = len;
        t->grnd_filled = 0;
        t->grnd_flags = flags;
        t->grnd_pending = 1;
        t->grnd_inflight = 0;
    }
    for (;;)
    {
        uint64_t words[4];
        if (lin_grnd_take(tid, words))
        {
            uint8_t tmp[32];
            unsigned long chunk = t->grnd_remain < 32u ? (unsigned long)t->grnd_remain : 32u;
            unsigned long k;
            t->grnd_inflight = 0;
            for (k = 0; k < chunk; k++) /* bound: 32 (entropy block) */
                tmp[k] = (uint8_t)(words[k >> 3] >> (8u * (k & 7u)));
            u_write_bytes(tmp, (uintptr_t)(t->grnd_buf + t->grnd_filled), chunk);
            t->grnd_filled += chunk;
            t->grnd_remain -= chunk;
            if (t->grnd_remain == 0u)
            {
                uint64_t done = t->grnd_filled;
                t->grnd_pending = 0;
                return (int64_t)done;
            }
        }
        if (!t->grnd_inflight)
        {
            /* Send with direct handoff: a bare v2_q_send would strand the
             * request in the queue while the vault sits recv-parked on
             * EP8 (nobody wakes it). Mirrors sys_send's waiter handoff;
             * the stamp (sender tid + qube) is preserved for the vault. */
            unsigned long wr;
            int sent = 0;
            if (v2_q_take_waiter(&eps[8], &wr) == V2_OK && wr < (unsigned long)NTHREADS)
            {
                unsigned long cap = (unsigned long)threads[wr].ipc_cap;
                unsigned long nw = 1u < cap ? 1u : cap;
                u_copy_out_to(wr, threads[wr].ipc_ptr, req, nw);
                threads[wr].regs[10] = (uint64_t)nw;
                threads[wr].regs[11] = (uint64_t)tid;
                threads[wr].regs[12] = (uint64_t)qube_of[tid];
                threads[wr].regs[13] = 0;
                asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory");
                threads[wr].state = T_RUNNABLE;
                threads[wr].wait_kind = V2_WK_NONE;
                ipc_deadlock_wait_end((int)wr);
                asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory");
                sent = 1;
            }
            if (!sent)
            {
                /* No waiter: never queue the request (a queued kernel
                 * send would be dropped by the vault's recv gate, which
                 * requires sender QX the Linux child does not hold).
                 * Park instead; sched_tick wakes us when the vault is
                 * recv-waiting on EP8 (or a stale reply is queued). */
                if (t->grnd_flags & 1u)
                    return lin_abi_err(LIN_EAGAIN);
            }
            else
            {
                t->grnd_inflight = 1;
                continue; /* take may succeed if a stale reply was queued */
            }
        }
        /* Request in flight, no reply yet. */
        if (t->grnd_flags & 1u) /* GRND_NONBLOCK */
            return lin_abi_err(LIN_EAGAIN);
        t->state = T_PARKED; /* sepc stays at the ecall: re-trap on wake */
        {
            int n = pick_next();
            if (n < 0)
                halt_no_runnable();
            enter_thread(n); /* noreturn */
        }
    }
}

/* Dequeue the lowest pending signal in `mask` from tid's kernel pending
 * set. Returns the signal number, or 0 when none is pending. */
static uint64_t lin_sig_take(int tid, uint64_t mask)
{
    uint64_t sig;
    for (sig = 1u; sig <= 64u; sig++)
    {
        uint64_t bit = 1ULL << (sig - 1u);
        if ((threads[tid].sig_pending & mask) & bit)
        {
            threads[tid].sig_pending &= ~bit;
            return sig;
        }
    }
    return 0;
}

/* rt_sigtimedwait(set, info, timeout) for the Linux personality. All
 * pointers are validated BEFORE the dequeue, so a bad info/timeout is
 * -EFAULT with the signal still pending. On success the signal is
 * removed from the kernel set and a minimal siginfo is written
 * (si_signo/si_code=SI_USER/si_pid from the kill sender). No signal in
 * the set is -EAGAIN: a blocking wait (NULL or future timeout) cannot
 * park in stage 1, so it fails honestly instead of hanging - a caller
 * that wants to wait must poll like the native libc does. */
static int64_t lin_sigtimedwait(int tid, uint64_t set, uint64_t info,
                                uint64_t timeout)
{
    uint64_t mask;
    uint64_t sig;
    if (set == 0 || !lin_range_ok(tid, (uintptr_t)set, 8, V2_RIGHT_R))
        return lin_abi_err(LIN_EFAULT);
    if (info != 0 && !lin_range_ok(tid, (uintptr_t)info, 128, V2_RIGHT_W))
        return lin_abi_err(LIN_EFAULT);
    if (timeout != 0 && !lin_range_ok(tid, (uintptr_t)timeout, 16, V2_RIGHT_R))
        return lin_abi_err(LIN_EFAULT);
    u_read_bytes(&mask, (uintptr_t)set, 8);
    sig = lin_sig_take(tid, mask);
    if (sig == 0)
        return lin_abi_err(LIN_EAGAIN);
    if (info != 0)
    {
        uint8_t si[128];
        unsigned long k;
        for (k = 0; k < sizeof(si); k++) /* bound: 128 (siginfo size) */
            si[k] = 0;
        *(int *)(si + 0) = (int)sig;                  /* si_signo */
        *(int *)(si + 8) = -1;                        /* si_code = SI_USER */
        *(int *)(si + 16) = (int)threads[tid].sig_sender; /* si_pid */
        u_write_bytes(si, (uintptr_t)info, sizeof(si));
    }
    return (int64_t)sig;
}

/* Personality-independent identity + signal syscalls for native
 * Moonlight-libc threads (trap default arm, kernel_sig_syscall).
 * getpid/gettid answer tid+1 - the pid lin_kill targets, and the key
 * libc's per-thread errno slots use. The libc signal layer
 * polls the kernel pending set at yield boundaries: kill/tkill/tgkill
 * enqueue into threads[target].sig_pending (delivery is the caller's
 * libc, via rt_sigtimedwait dequeue below), rt_sigpending reports it,
 * rt_sigtimedwait dequeues the lowest pending signal in the caller's
 * set (0 when none: the libc spins/yields on top). Returns the syscall
 * result (signal number, byte count semantics per the callers in
 * signal_deliver.h/signal_wait.h), negative errno on failure. */
long kernel_sig_syscall(uint64_t sys)
{
    uctx_t *t = &threads[cur];
    if (sys == (uint64_t)LIN_SYS_GETPID || sys == (uint64_t)LIN_SYS_GETTID)
        return (long)cur + 1; /* the pid lin_kill targets; errno keys on it */
    if (sys == (uint64_t)LIN_SYS_KILL)
        return lin_kill(cur, t->regs[10], t->regs[11]);
    if (sys == (uint64_t)LIN_SYS_TKILL)
        return lin_kill(cur, t->regs[10], t->regs[11]);
    if (sys == (uint64_t)LIN_SYS_TGKILL)
        return lin_kill(cur, t->regs[11], t->regs[12]);
    if (sys == (uint64_t)LIN_SYS_RT_SIGPENDING)
        return lin_sigpending(cur, t->regs[10], 8u);
    if (sys == (uint64_t)LIN_SYS_RT_SIGTIMEDWAIT)
    {
        uint64_t mask = ~0ULL;
        if (t->regs[10] != 0)
        {
            if (!lin_range_ok(cur, (uintptr_t)t->regs[10], 8, V2_RIGHT_R))
                return lin_abi_err(LIN_EFAULT);
            u_read_bytes(&mask, (uintptr_t)t->regs[10], 8);
        }
        return (long)lin_sig_take(cur, mask); /* 0 = none pending: poll */
    }
    return lin_abi_err(LIN_ENOSYS);
}

/* Native clone(220) for Moonlight-libc threads: the pthread_create shape
 * (VM|FILES|SIGHAND|PARENT_SETTID|CHILDCLEARTID, exit-signal byte 17,
 * explicit stack top). Reuses the FORK machinery verbatim (COW VSpace +
 * caps copy + signal-state inheritance) instead of a second fork
 * implementation; the child resumes at the already-advanced sepc with
 * a0=0 and, when stack != 0, sp = stack. Parent returns child+1 - the
 * pid lin_kill/getpid use, which is what libc stores as th->tid and
 * passes back to kill(). Unsupported flag bits, a nonzero exit-signal
 * byte other than 0/17, a misaligned stack, or a nonzero ctid (no
 * clear-on-exit exists here) are -EINVAL before any slot is consumed.
 * A Linux-personality caller never reaches here (trap routes it to the
 * translator, where clone stays -ENOSYS for now). */
long kernel_clone_syscall(uint64_t flags, uint64_t stack, uint64_t ptid,
                          uint64_t ctid)
{
    uctx_t *t = &threads[cur];
    long rc;
    uint64_t pid;

    if ((flags & ~0xFFu) & ~(0x100u | 0x200u | 0x800u | 0x100000u | 0x200000u))
        return lin_abi_err(LIN_EINVAL); /* only VM|FILES|SIGHAND|SETTID|CLEARTID bits */
    if ((flags & 0xFFu) != 0u && (flags & 0xFFu) != 17u)
        return lin_abi_err(LIN_EINVAL); /* exit-signal byte: none or SIGCHLD */
    if (ctid != 0u)
        return lin_abi_err(LIN_EINVAL); /* clear-on-exit unsupported */
    if (stack != 0u && (stack & 15u) != 0u)
        return lin_abi_err(LIN_EINVAL);
    if (ptid != 0u && !lin_range_ok(cur, (uintptr_t)ptid, 8, V2_RIGHT_W))
        return lin_abi_err(LIN_EFAULT);
    /* FORK's child resumes at threads[cur].sepc verbatim, expecting the
     * INVOKE dispatch to have advanced it past the ecall; do the same. */
    t->sepc += 4u;
    rc = syscall_proc_invoke(V2_INV_FORK, 0, 0, 0);
    if (rc < 0)
        return lin_abi_err(rc == V2_ERR_OVERFLOW ? LIN_EAGAIN : LIN_EINVAL);
    pid = (uint64_t)rc + 1u;
    if (stack != 0u)
        threads[rc].regs[2] = stack; /* thread stack replaces fork's private one */
    if (ptid != 0u)
    {
        /* Parent settid via the frame itself, NOT u_write_bytes: after
         * FORK the parent's pages are COW read-only in hardware, and a
         * kernel-context SUM store into one faults into the COW break
         * handler, which re-acquires the BKL the trap entry already
         * holds - a self-deadlock (observed). Writing the frame by PA
         * (caps model still authorizes it, validated above) sidesteps
         * the PTE entirely; the slot is parent-private in practice.
         * Known latent issue: any other kernel SUM store into a
         * fork-shared page deadlocks the same way - needs a trap-entry
         * BKL re-entrancy redesign, flagged for the kernel owners. */
        unsigned long vpn = (ptid - (unsigned long)V2_U_END) >> 12;
        unsigned long off = ptid & 4095u;
        int m = v2_vm_find(&caps, (unsigned long)cur, vpn);
        if (m >= 0)
        {
            unsigned long frame = caps.vm[cur][m].frame;
            volatile uint8_t *dst = (volatile uint8_t *)(V2_FRAME_PHYS_BASE +
                                                           frame * 4096u + off);
            const uint8_t *src = (const uint8_t *)&pid;
            unsigned long i;
            for (i = 0; i < 8u; i++) /* bound: 8 (one settid word) */
                dst[i] = src[i];
            if (off == 0u)
                caps.fdata[frame] = pid; /* word-model shadow stays coherent */
        }
    }
    return (long)pid;
}

#endif /* LINUX_ABI_SHIMS_H */
