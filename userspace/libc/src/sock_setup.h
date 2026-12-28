/*
 * sock_setup.h - socket, socketpair, bind and listen wrappers.
 *
 * Verbatim split from sock.c; included only by sock.c in the libc
 * single-TU build. Not standalone: shares syscall helpers declared
 * in sock.c and the BSD wrappers defined in earlier unity headers.
 */
#ifndef LIBC_SOCK_SETUP_H
#define LIBC_SOCK_SETUP_H

int socket(int domain, int type, int proto) {
    long r = __ml_call6(LX_SYS_socket, (long)domain, (long)type,
                        (long)proto, 0, 0, 0);
    return (int)__ml_ret(r);
}

int socketpair(int domain, int type, int proto, int sv[2]) {
    long r;
    if (!sv) {
        errno = EFAULT;
        return -1;
    }
    r = __ml_call6(LX_SYS_socketpair, (long)domain, (long)type,
                   (long)proto, (long)sv, 0, 0);
    return (int)__ml_ret(r);
}

int bind(int fd, const struct sockaddr *addr, socklen_t len) {
    long r;
    if (!addr) {
        errno = EFAULT;
        return -1;
    }
    r = __ml_call6(LX_SYS_bind, (long)fd, (long)addr, (long)len, 0, 0,
                   0);
    return (int)__ml_ret(r);
}

int listen(int fd, int backlog) {
    long r = __ml_call6(LX_SYS_listen, (long)fd, (long)backlog, 0, 0, 0,
                        0);
    return (int)__ml_ret(r);
}

#endif /* LIBC_SOCK_SETUP_H */
