/* userspace/linuxdemo/main.c - a program written against Linux, not us.
 *
 * This is the point of the ABI personality demo: the code below knows only
 * the Linux rv64 syscall numbers (asm-generic table) and the Linux calling
 * convention - a7 = number, a0..a2 = args, negative a0 = errno. Its only
 * include is services/linux_uapi.h, which is the asm-generic rv64 number
 * table (what <asm/unistd.h> would give it), not the MoonlightOS ABI: it
 * calls no V2_*, uses no capability, and does not know the kernel has an IPC
 * plane at all. It is the same shape a statically linked rv64 Linux
 * binary has at the syscall boundary, which is the boundary a personality
 * has to meet.
 *
 * It runs because the shell spawned it with V2_INV_LINUX_SPAWN, which tags
 * the thread; the kernel then translates these numbers
 * (kernel/linux_abi.c) instead of skipping them.
 *
 * Markers are printed through write(2) so the whole path is proven: Linux
 * syscall number -> kernel translator -> user buffer read -> console. The
 * final `exit` marker is printed by the kernel, because a thread cannot
 * print after it has died.
 */
#include <stdint.h>

#include "services/linux_uapi.h"

/* One Linux syscall. Three args is all the demo needs, and matches the
 * rv64 convention exactly (a7 number, a0-a2 args, a0 result). */
/* Touch a .bss object so the image has a writable segment: the loader derives
 * the program break from the writable segments, and brk(0) must have a real
 * answer to report. */
static volatile char demo_bss[32];

/* uname(2) buffer: struct utsname is six 65-byte fields. In .bss so the
 * writable segment stays non-empty and the copy-out target is a real page. */
static char demo_uts[LIN_UTS_BYTES];

/* struct sigaction: handler, flags, restorer, mask (rv64). */
static unsigned long demo_sa[4];

/* struct timespec: tv_sec, tv_nsec. */
static unsigned long demo_ts[2];
static unsigned long demo_res[2];

/* struct rlimit64: soft, hard. */
static unsigned long demo_rl[2];
static unsigned long demo_rl_as[2];

static long lin(long nr, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a7 asm("a7") = nr;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a7) : "memory");
    return r_a0;
}

/* Four arguments (prlimit64). a0..a3 are the rv64 argument registers; the
 * three-arg form above is kept for everything else because it is what most
 * calls need and the register set stays obvious. */
static long lin4(long nr, long a0, long a1, long a2, long a3)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = nr;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a7) : "memory");
    return r_a0;
}

/* Six arguments (mmap). a0..a5 are the rv64 argument registers. */
static long lin6(long nr, long a0, long a1, long a2, long a3, long a4, long a5)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a4 asm("a4") = a4;
    register long r_a5 asm("a5") = a5;
    register long r_a7 asm("a7") = nr;
    asm volatile("ecall" : "+r"(r_a0)
                 : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a4), "r"(r_a5), "r"(r_a7)
                 : "memory");
    return r_a0;
}

static long lin_write(int fd, const char *s, unsigned long n)
{
    return lin(LIN_SYS_WRITE, (long)fd, (long)s, (long)n);
}

/* strcmp for the utsname fields: same rule as everything else here, no libc. */
static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return *a == *b;
}

/* Fixed-size literal, no strlen: the demo must not depend on anything but
 * the syscall boundary. Returns 0 when the whole string was written. */
static int say(const char *s, unsigned long n)
{
    return lin_write(1, s, n) == (long)n ? 0 : 1;
}

#define SAY(lit) (say((lit), sizeof(lit) - 1u))

int linux_main(void)
{
    demo_bss[0] = 1; /* keep the writable segment (see above) */

    if (SAY("LINUX: hello from the linux ABI\n"))
        return 1;

    /* writev(2): the flush path of every libc. Two iovecs must come out as one
     * contiguous line, and the return must be the TOTAL - that count is the
     * only thing a library checks before dropping its buffer. A translator
     * that answered -ENOSYS here would print nothing at all from printf(). */
    {
        static const char iov_a[] = "LINUX: writev ";
        static const char iov_b[] = "ok\n";
        unsigned long iov[4];
        iov[0] = (unsigned long)iov_a;
        iov[1] = sizeof(iov_a) - 1u;
        iov[2] = (unsigned long)iov_b;
        iov[3] = sizeof(iov_b) - 1u;
        long n = lin(LIN_SYS_WRITEV, 1, (long)iov, 2);
        if (n != (long)((sizeof(iov_a) - 1u) + (sizeof(iov_b) - 1u)))
            (void)SAY("LINUX: writev FAIL\n");
    }

    /* mmap/munmap: what a libc allocator uses for anything it does not take
     * from brk. Two anonymous pages must be readable AND writable at both
     * ends (a returned address with no mapping behind it faults here), and
     * munmap must take them away again. */
    {
        long a = lin6(LIN_SYS_MMAP, 0, 8192, LIN_PROT_READ | LIN_PROT_WRITE,
                      LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS, -1, 0);
        int ok = 0;
        if (a > 0)
        {
            volatile char *m = (volatile char *)a;
            m[0] = 'a';
            m[8191] = 'z';
            ok = (m[0] == 'a' && m[8191] == 'z') && lin(LIN_SYS_MUNMAP, a, 8192, 0) == 0;
        }
        if (!ok)
            (void)SAY("LINUX: mmap FAIL\n");
    }

    /* Identity calls: Linux must never hand back 0 or a negative pid. */
    if (lin(LIN_SYS_GETPID, 0, 0, 0) > 0)
        (void)SAY("LINUX: getpid ok\n");
    else
        (void)SAY("LINUX: getpid FAIL\n");

    if (lin(LIN_SYS_GETUID, 0, 0, 0) == 0)
        (void)SAY("LINUX: getuid ok\n");
    else
        (void)SAY("LINUX: getuid FAIL\n");

    /* brk(0) reports the break the loader installed; a grow request maps real
     * zeroed frames, so the new page must be writable and read-back correct -
     * a return value alone would not prove the mapping exists (the demo would
     * fault instead, which is the point of writing to both ends of the page). */
    {
        long cur = lin(LIN_SYS_BRK, 0, 0, 0);
        long aligned = (cur + 4095L) & ~4095L;
        long grew = lin(LIN_SYS_BRK, aligned + 4096L, 0, 0);
        volatile char *p = (volatile char *)aligned;
        int ok = 0;
        if (cur != 0 && grew == aligned + 4096L)
        {
            p[0] = 'A';
            p[4095] = 'Z';
            ok = (p[0] == 'A' && p[4095] == 'Z');
        }
        if (ok)
            (void)SAY("LINUX: brk grow ok\n");
        else
            (void)SAY("LINUX: brk grow FAIL\n");
    }

    /* ---- the startup shim: what libc asks before main() ----
     * Grouped because a binary that fails any of these dies before it prints
     * anything, so "all four answered" is the property worth asserting. */
    {
        long tid = lin(LIN_SYS_SET_TID_ADDRESS, (long)&demo_bss, 0, 0);
        long robust = lin(LIN_SYS_SET_ROBUST_LIST, (long)&demo_bss, 24, 0);
        long mask = lin(LIN_SYS_RT_SIGPROCMASK, 0 /* SIG_BLOCK */, 0, 0);
        long ids = (lin(LIN_SYS_GETEUID, 0, 0, 0) == 0) + (lin(LIN_SYS_GETGID, 0, 0, 0) == 0) +
                   (lin(LIN_SYS_GETEGID, 0, 0, 0) == 0);
        if (tid > 0 && robust == 0 && mask == 0 && ids == 3)
            (void)SAY("LINUX: startup shim ok\n");
        else
            (void)SAY("LINUX: startup shim FAIL\n");
    }

    /* uname: sysname is the string programs branch on, machine selects their
     * own code paths - so both are checked here, not just the return code. */
    if (lin(LIN_SYS_UNAME, (long)demo_uts, LIN_UTS_BYTES, 0) == 0 && same(demo_uts, "Linux") &&
        same(demo_uts + 4 * LIN_UTS_FIELD_LEN, "riscv64"))
        (void)SAY("LINUX: uname ok\n");
    else
        (void)SAY("LINUX: uname FAIL\n");

    /* mprotect: a mapped, page-aligned range is accepted (protection is not
     * enforced - the caps model already decided what this thread may touch),
     * an unmapped one is -ENOMEM like Linux. */
    {
        long mapped = lin(LIN_SYS_MPROTECT, (long)&demo_bss & ~4095L, 4096, 1 /* READ */);
        long unmapped = lin(LIN_SYS_MPROTECT, 0x90000000L, 4096, 1);
        if (mapped == 0 && unmapped == -LIN_ENOMEM)
            (void)SAY("LINUX: mprotect ok\n");
        else
            (void)SAY("LINUX: mprotect FAIL\n");
    }

    /* Signals: SIG_IGN is a state (honoured by never raising one), a real
     * handler is refused with -ENOSYS so the program learns it has no signal
     * delivery instead of installing a callback that can never run. */
    {
        long ignored, handler;
        demo_sa[0] = 1; /* SIG_IGN */
        ignored = lin(LIN_SYS_RT_SIGACTION, 15 /* SIGTERM */, (long)demo_sa, 0);
        demo_sa[0] = 0x1000; /* a handler address */
        handler = lin(LIN_SYS_RT_SIGACTION, 15, (long)demo_sa, 0);
        if (ignored == 0 && handler == -LIN_ENOSYS)
            (void)SAY("LINUX: signals ok\n");
        else
            (void)SAY("LINUX: signals FAIL\n");
    }

    /* clock_gettime: MONOTONIC is real (the scheduler's own counter), and the
     * arithmetic is checked - a wrong divisor gives a plausible-looking but
     * wrong time, which no return code would reveal. REALTIME is refused and
     * must not touch the buffer: Linux does not write on error, so a program
     * that ignores the return code still cannot act on a fabricated date. */
    {
        long wall, mono, res;
        demo_ts[0] = 0;
        demo_ts[1] = 0;
        wall = lin(LIN_SYS_CLOCK_GETTIME, LIN_CLOCK_REALTIME, (long)demo_ts, 0);
        if (wall != -LIN_ENOSYS || demo_ts[0] != 0 || demo_ts[1] != 0)
            (void)SAY("LINUX: clock FAIL\n");
        mono = lin(LIN_SYS_CLOCK_GETTIME, LIN_CLOCK_MONOTONIC, (long)demo_ts, 0);
        res = lin(LIN_SYS_CLOCK_GETRES, LIN_CLOCK_MONOTONIC, (long)demo_res, 0);
        if (mono == 0 && demo_ts[0] < 86400 && demo_ts[1] < 1000000000UL && res == 0 &&
            demo_res[1] == LIN_CLOCK_RES_NS)
            (void)SAY("LINUX: clock ok\n");
        else
            (void)SAY("LINUX: clock FAIL\n");
    }

    /* sched_yield: routed to the kernel's own yield (see linux_abi.c - sepc is
     * advanced before the switch, or the thread would re-run the ecall). The
     * return value is the only part a program can observe. */
    if (lin(LIN_SYS_SCHED_YIELD, 0, 0, 0) == 0)
        (void)SAY("LINUX: yield ok\n");
    else
        (void)SAY("LINUX: yield FAIL\n");

    /* prlimit64: the numbers are the kernel's real bounds (NTHREADS, the user
     * window, the descriptor table), and a set attempt is -EPERM - there is
     * no privileged process here that could raise a limit. */
    {
        long q = lin4(LIN_SYS_PRLIMIT64, 0, LIN_RLIMIT_NOFILE, 0, (long)demo_rl);
        long as = lin4(LIN_SYS_PRLIMIT64, 0, LIN_RLIMIT_AS, 0, (long)demo_rl_as);
        long set = lin4(LIN_SYS_PRLIMIT64, 0, LIN_RLIMIT_NOFILE, (long)demo_rl, 0);
        if (q == 0 && demo_rl[0] == LIN_RLIMIT_NOFILE_VAL && demo_rl[1] == LIN_RLIMIT_NOFILE_VAL && as == 0 &&
            demo_rl_as[0] == LIN_RLIMIT_AS_VAL && demo_rl_as[1] == LIN_RLIMIT_AS_VAL && set == -LIN_EPERM)
            (void)SAY("LINUX: rlimit ok\n");
        else
            (void)SAY("LINUX: rlimit FAIL\n");
    }

    /* An untranslated number must come back as -ENOSYS, not as a hang: that
     * is what lets real programs probe for features (Linux has done exactly
     * this for every extension since 2.6). getrandom(278) is deliberately
     * left out: there is no CSPRNG behind it, and a fabricated answer would
     * be worse than an honest refusal. */
    if (lin(278, 0, 0, 0) == -LIN_ENOSYS)
        (void)SAY("LINUX: enosys ok\n");
    else
        (void)SAY("LINUX: enosys FAIL\n");

    return 0;
}
