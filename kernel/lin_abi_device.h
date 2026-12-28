/*
 * lin_abi_device.h - device namespace, mmap, syscall names, iov, uts and signal policy.
 *
 * Verbatim split from linux_abi.h; included only by linux_abi.h in
 * each including single-TU build. Not standalone: depends on the
 * Linux ABI constants and types defined by earlier unity headers.
 */
#ifndef V2_LIN_ABI_DEVICE_H
#define V2_LIN_ABI_DEVICE_H

/* The stage-1 namespace, as pure policy: a path names one of two character
 * devices or nothing at all. "/dev/null" discards writes and reads EOF;
 * "/dev/zero" writes zeros and discards input, like Linux. Both are the two
 * nodes programs actually open when they only want a sink or a source, so a
 * program can be built, tested and run here without a filesystem. */
static inline int lin_abi_dev_of(const char *path)
{
    static const char nul[] = "/dev/null";
    static const char zero[] = "/dev/zero";
    unsigned i = 0;
    while (nul[i] != '\0' && path[i] == nul[i]) /* bound: sizeof nul */
        i++;
    if (nul[i] == '\0' && path[i] == '\0')
        return LIN_FD_NULL;
    i = 0;
    while (zero[i] != '\0' && path[i] == zero[i]) /* bound: sizeof zero */
        i++;
    if (zero[i] == '\0' && path[i] == '\0')
        return LIN_FD_ZERO;
    return LIN_FD_FREE;
}

/* Is this mmap request one this personality can honour?
 *
 * Anonymous + private is the libc-allocator/thread-stack case, and the only
 * one that can be backed by frames with no filesystem behind them. The
 * protection must be R and/or W but never X (W^X: the caps model grants
 * execute only through an image's own segments), the offset must be 0
 * (there is no file to offset into) and MAP_FIXED is refused because honouring
 * it would let a program place a mapping over the kernel's own choice and
 * break the contiguity the window has to keep. */
static inline int lin_abi_mmap_ok(uint64_t flags, uint64_t prot, uint64_t fd, uint64_t off)
{
    if ((flags & (LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS)) != (LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS))
        return 0;
    if (flags & ~(LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS))
        return 0; /* no MAP_FIXED, no MAP_SHARED, no MAP_POPULATE */
    if ((prot & ~(LIN_PROT_READ | LIN_PROT_WRITE)) != 0 || (prot & (LIN_PROT_READ | LIN_PROT_WRITE)) == 0)
        return 0; /* no PROT_EXEC, and a mapping nobody can touch is a bug */
    if (fd != ~0ULL)
        return 0; /* MAP_ANONYMOUS still passes fd = -1 */
    if (off != 0)
        return 0;
    return 1;
}

/* Names for the numbers a porting effort actually trips over, for the
 * one-shot "unimplemented syscall" line. A bare number makes the reader grep
 * an asm-generic table; the name says what the program lost ("mmap" in the
 * log is a libc allocator falling back, "ioctl" is an isatty probe). Numbers
 * this kernel does translate are absent on purpose - they never print. */
static inline const char *lin_abi_syscall_name(uint64_t nr)
{
    switch (nr)
    {
    case 29:
        return "ioctl";
    case 62:
        return "lseek";
    case 65:
        return "readv";
    case 78:
        return "readlinkat";
    case 79:
        return "newfstatat";
    case 80:
        return "fstat";
    case 93:
        return "exit";
    case 98:
        return "futex";
    case 113:
        return "clock_gettime";
    case 129:
        return "kill";
    case 131:
        return "tgkill";
    case 160:
        return "uname";
    case 215:
        return "munmap";
    case 216:
        return "mremap";
    case 222:
        return "mmap";
    case 226:
        return "mprotect";
    case 233:
        return "madvise";
    case 261:
        return "prlimit64";
    case 278:
        return "getrandom";
    case 96:
        return "set_tid_address";
    default:
        return "";
    }
}

/* writev's iovec count: Linux refuses a count above IOV_MAX, and so do we,
 * because the array is copied into a fixed kernel buffer. */
static inline int lin_abi_iovcnt_ok(uint64_t n)
{
    return n <= (uint64_t)LIN_IOV_MAX;
}

/* Bytes this call will actually print: the caller's count, capped. */
static inline unsigned int lin_abi_write_len(uint64_t len)
{
    if (len > (uint64_t)LINUX_WRITE_MAX)
        len = (uint64_t)LINUX_WRITE_MAX;
    return (unsigned int)len;
}

/* utsname has no short form on Linux: all six fields are copied, so a buffer
 * that cannot hold them is -EINVAL instead of a partial write. */
static inline int lin_abi_utsname_len_ok(unsigned long len)
{
    return len >= (unsigned long)LIN_UTS_BYTES;
}

/* Signal *handler delivery* does not exist in stage 1, so rt_sigaction
 * accepts SIG_DFL/SIG_IGN (now stored kernel-side, so kill() applies the
 * disposition) and refuses a real handler pointer with -ENOSYS: the
 * program learns it has no delivery instead of installing a callback
 * that can never run. (glibc and musl both tolerate the failure.) */
#define LIN_SIG_DFL 0
#define LIN_SIG_IGN 1
static inline int lin_abi_sigaction_ok(uint64_t handler)
{
    return handler == (uint64_t)LIN_SIG_DFL || handler == (uint64_t)LIN_SIG_IGN;
}

/* Signal numbers this personality models (1..64, incl. realtime). */
static inline int lin_sig_valid(uint64_t sig)
{
    return sig >= 1u && sig <= 64u;
}

/* Default dispositions (stage 1: no handler delivery). Terminate on the
 * usual fatal set; stop on STOP/TSTP/TTIN/TTOU; everything else (CHLD,
 * URG, WINCH, CONT, realtime, ...) is ignored by default. */
static inline int lin_sig_default_term(uint64_t sig)
{
    switch (sig) {
    case 1: case 2: case 3: case 6: case 7: case 8: case 9: case 11:
    case 15: case 24: case 25: case 31:
        return 1;
    default:
        return 0;
    }
}

static inline int lin_sig_default_stop(uint64_t sig)
{
    return sig == 19u || sig == 20u || sig == 21u || sig == 22u;
}

/* Which clocks can be answered. The MONOTONIC family is real: it is the
 * same counter the scheduler ticks on. BOOTTIME is monotonic here (no
 * suspend). REALTIME is answered from the Goldfish RTC when the DTB
 * provided one (dispatch refuses -ENOSYS when v2_rtc_read_ns reports no
 * RTC, never inventing an epoch); REALTIME_COARSE returns the same RTC
 * value (the coarse contract permits a more precise answer).
 * PROCESS/THREAD_CPUTIME read the per-thread run-tick counters
 * (sched_ticks): a Linux thread here is the whole process and its only
 * thread, so both clocks name the same accounting. */
static inline int lin_abi_clock_ok(uint64_t id)
{
    return id == (uint64_t)LIN_CLOCK_MONOTONIC || id == (uint64_t)LIN_CLOCK_MONOTONIC_RAW ||
           id == (uint64_t)LIN_CLOCK_MONOTONIC_COARSE || id == (uint64_t)LIN_CLOCK_BOOTTIME ||
           id == (uint64_t)LIN_CLOCK_REALTIME || id == (uint64_t)LIN_CLOCK_REALTIME_COARSE ||
           id == (uint64_t)LIN_CLOCK_PROCESS_CPUTIME || id == (uint64_t)LIN_CLOCK_THREAD_CPUTIME;
}

#endif /* V2_LIN_ABI_DEVICE_H */
