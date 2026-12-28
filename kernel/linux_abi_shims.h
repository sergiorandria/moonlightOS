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
    (void)sig;      /* every signal is in the same state: none is ever raised */
    if (act == 0)
        return old == 0 ? 0 : lin_abi_err(LIN_ENOSYS);
    if (!lin_range_ok(tid, (uintptr_t)act, sizeof(sa), V2_RIGHT_R))
        return lin_abi_err(LIN_EINVAL);
    u_read_bytes(sa, (uintptr_t)act, sizeof(sa));
    return lin_abi_sigaction_ok(sa[0]) ? 0 : lin_abi_err(LIN_ENOSYS);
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

#endif /* LINUX_ABI_SHIMS_H */
