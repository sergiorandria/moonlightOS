/*
 * sock_accept.h - accept and accept4 wrappers.
 *
 * Verbatim split from sock.c; included only by sock.c in the libc
 * single-TU build. Not standalone: shares syscall helpers declared
 * in sock.c and the BSD wrappers defined in earlier unity headers.
 */
#ifndef LIBC_SOCK_ACCEPT_H
#define LIBC_SOCK_ACCEPT_H

int accept(int fd, struct sockaddr *addr, socklen_t *len) {
    return accept4(fd, addr, len, 0);
}

int accept4(int fd, struct sockaddr *addr, socklen_t *len, int flags) {
    long r;
    unsigned alen = 0;
    if (flags & ~(SOCK_NONBLOCK | SOCK_CLOEXEC)) {
        errno = EINVAL;
        return -1;
    }
    if (addr && (!len || *len < sizeof(addr->sa_family))) {
        if (len && *len < sizeof(addr->sa_family)) {
            errno = EINVAL;
            return -1;
        }
    }
    if (len) alen = *len;
    r = __ml_call6(LX_SYS_accept, (long)fd, (long)addr,
                   (long)(addr ? &alen : 0), 0, 0, 0);
    if (__ml_ret(r) != 0) return -1;
    if (len) *len = alen;
    return (int)r;
}

#endif /* LIBC_SOCK_ACCEPT_H */
