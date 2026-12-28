/*
 * sock_names.h - connect, getsockname and getpeername wrappers.
 *
 * Verbatim split from sock.c; included only by sock.c in the libc
 * single-TU build. Not standalone: shares syscall helpers declared
 * in sock.c and the BSD wrappers defined in earlier unity headers.
 */
#ifndef LIBC_SOCK_NAMES_H
#define LIBC_SOCK_NAMES_H

int connect(int fd, const struct sockaddr *addr, socklen_t len) {
    long r;
    if (!addr) {
        errno = EFAULT;
        return -1;
    }
    r = __ml_call6(LX_SYS_connect, (long)fd, (long)addr, (long)len, 0,
                   0, 0);
    return (int)__ml_ret(r);
}

int getsockname(int fd, struct sockaddr *addr, socklen_t *len) {
    long r;
    unsigned alen;
    if (!addr || !len) {
        errno = EFAULT;
        return -1;
    }
    alen = *len;
    r = __ml_call6(LX_SYS_getsockname, (long)fd, (long)addr, (long)&alen,
                   0, 0, 0);
    if (__ml_ret(r) != 0) return -1;
    *len = alen;
    return 0;
}

int getpeername(int fd, struct sockaddr *addr, socklen_t *len) {
    long r;
    unsigned alen;
    if (!addr || !len) {
        errno = EFAULT;
        return -1;
    }
    alen = *len;
    r = __ml_call6(LX_SYS_getpeername, (long)fd, (long)addr,
                   (long)&alen, 0, 0, 0);
    if (__ml_ret(r) != 0) return -1;
    *len = alen;
    return 0;
}

#endif /* LIBC_SOCK_NAMES_H */
