/*
 * sock_msg.h - iovec-walking sendmsg and recvmsg wrappers.
 *
 * Verbatim split from sock.c; included only by sock.c in the libc
 * single-TU build. Not standalone: shares syscall helpers declared
 * in sock.c and the BSD wrappers defined in earlier unity headers.
 */
#ifndef LIBC_SOCK_MSG_H
#define LIBC_SOCK_MSG_H

ssize_t sendmsg(int fd, const struct msghdr *m, int flags) {
    size_t total = 0, i;
    if (!m) {
        errno = EFAULT;
        return -1;
    }
    for (i = 0; i < m->msg_iovlen; i++) {
        ssize_t r = sendto(fd, m->msg_iov[i].iov_base,
                           m->msg_iov[i].iov_len, flags, m->msg_name,
                           m->msg_namelen);
        if (r < 0) return total > 0 ? (ssize_t)total : -1;
        total += (size_t)r;
        if ((size_t)r < m->msg_iov[i].iov_len) break;
    }
    return (ssize_t)total;
}

ssize_t recvmsg(int fd, struct msghdr *m, int flags) {
    size_t total = 0, i;
    if (!m) {
        errno = EFAULT;
        return -1;
    }
    for (i = 0; i < m->msg_iovlen; i++) {
        ssize_t r;
        if (i == 0)
            r = recvfrom(fd, m->msg_iov[i].iov_base,
                         m->msg_iov[i].iov_len, flags, m->msg_name,
                         m->msg_namelen ? &m->msg_namelen : 0);
        else
            r = recv(fd, m->msg_iov[i].iov_base,
                     m->msg_iov[i].iov_len, flags);
        if (r < 0) return total > 0 ? (ssize_t)total : -1;
        total += (size_t)r;
        if ((size_t)r < m->msg_iov[i].iov_len) break;
        if ((size_t)r == 0) break;
    }
    return (ssize_t)total;
}

#endif /* LIBC_SOCK_MSG_H */
