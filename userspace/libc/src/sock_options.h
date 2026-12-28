/*
 * sock_options.h - socket options and shutdown wrappers.
 *
 * Verbatim split from sock.c; included only by sock.c in the libc
 * single-TU build. Not standalone: shares syscall helpers declared
 * in sock.c and the BSD wrappers defined in earlier unity headers.
 */
#ifndef LIBC_SOCK_OPTIONS_H
#define LIBC_SOCK_OPTIONS_H

int setsockopt(int fd, int level, int name, const void *val,
               socklen_t len) {
    long r = __ml_call6(LX_SYS_setsockopt, (long)fd, (long)level,
                        (long)name, (long)val, (long)len, 0);
    return (int)__ml_ret(r);
}

int getsockopt(int fd, int level, int name, void *val, socklen_t *len) {
    long r;
    unsigned optlen;
    if (!val || !len) {
        errno = EFAULT;
        return -1;
    }
    optlen = *len;
    r = __ml_call6(LX_SYS_getsockopt, (long)fd, (long)level,
                   (long)name, (long)val, (long)&optlen, 0);
    if (__ml_ret(r) != 0) return -1;
    *len = optlen;
    return 0;
}

int shutdown(int fd, int how) {
    long r = __ml_call6(LX_SYS_shutdown, (long)fd, (long)how, 0, 0, 0,
                        0);
    return (int)__ml_ret(r);
}

#endif /* LIBC_SOCK_OPTIONS_H */
