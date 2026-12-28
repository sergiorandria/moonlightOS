/*
 * host_x86_64_dispatch.h - stat special case and translated syscall dispatch.
 *
 * Verbatim split from host_x86_64.c; included only by host_x86_64.c
 * inside the x86_64 host gate. Not standalone: shares stat layout,
 * syscall helper and number translation in this TU.
 */
#ifndef LIBC_HOST_X86_64_DISPATCH_H
#define LIBC_HOST_X86_64_DISPATCH_H

long __ml_host_raw6(long nr, long a0, long a1, long a2, long a3, long a4,
                    long a5)
{
    long hnr;

    /* The one structural mismatch: rv64 struct stat is 128 bytes, the
     * x86_64 kernel struct is 144.  Convert in both directions. */
    if (nr == LX_SYS_newfstatat || nr == LX_SYS_fstat) {
        struct host_stat hs;
        long r = (nr == LX_SYS_newfstatat)
                     ? host_syscall6(262, a0, a1, (long)&hs, a3, 0, 0)
                     : host_syscall6(5, a0, (long)&hs, 0, 0, 0, 0);
        if (r == 0) copy_stat((lx_stat_t *)a2, &hs);
        return r;
    }

    hnr = host_nr(nr);
    if (hnr < 0) return -LX_ENOSYS;
    return host_syscall6(hnr, a0, a1, a2, a3, a4, a5);
}

#endif /* LIBC_HOST_X86_64_DISPATCH_H */
