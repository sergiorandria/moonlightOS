/*
 * main_syscalls.h - signals, clocks, yield, rlimit and ENOSYS checks.
 *
 * Verbatim split from linuxdemo/main.c; included only inside linux_main in main.c.
 */
#ifndef LINUXDEMO_MAIN_SYSCALLS_H
#define LINUXDEMO_MAIN_SYSCALLS_H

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

#endif /* LINUXDEMO_MAIN_SYSCALLS_H */
