/*
 * main_basic.h - hello, writev, mmap and identity checks.
 *
 * Verbatim split from linuxdemo/main.c; included only inside linux_main in main.c.
 */
#ifndef LINUXDEMO_MAIN_BASIC_H
#define LINUXDEMO_MAIN_BASIC_H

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

#endif /* LINUXDEMO_MAIN_BASIC_H */
