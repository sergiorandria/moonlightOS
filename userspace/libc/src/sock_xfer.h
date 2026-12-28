/*
 * sock_xfer.h - send, recv, sendto and recvfrom wrappers.
 *
 * Verbatim split from sock.c; included only by sock.c in the libc
 * single-TU build. Not standalone: shares syscall helpers declared
 * in sock.c and the BSD wrappers defined in earlier unity headers.
 */
#ifndef LIBC_SOCK_XFER_H
#define LIBC_SOCK_XFER_H

ssize_t send(int fd, const void *buf, size_t n, int flags) {
    return sendto(fd, buf, n, flags, 0, 0);
}

ssize_t recv(int fd, void *buf, size_t n, int flags) {
    return recvfrom(fd, buf, n, flags, 0, 0);
}

ssize_t sendto(int fd, const void *buf, size_t n, int flags,
               const struct sockaddr *addr, socklen_t len) {
    long r = __ml_call6(LX_SYS_sendto, (long)fd, (long)buf, (long)n,
                        (long)flags, (long)addr, (long)len);
    return (ssize_t)__ml_ret(r);
}

ssize_t recvfrom(int fd, void *buf, size_t n, int flags,
                 struct sockaddr *addr, socklen_t *len) {
    long r;
    unsigned alen = 0;
    if (addr && len) alen = *len;
    r = __ml_call6(LX_SYS_recvfrom, (long)fd, (long)buf, (long)n,
                   (long)flags, (long)addr,
                   (long)((addr && len) ? &alen : 0));
    if (__ml_ret(r) < 0) return -1;
    if (addr && len) *len = alen;
    return (ssize_t)r;
}

#endif /* LIBC_SOCK_XFER_H */
