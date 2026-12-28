/*
 * proc_fd.h - pipe, dup and dup2 helpers.
 *
 * Verbatim split from proc.c; included only by proc.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * environment and process state defined in earlier unity headers.
 */
#ifndef LIBC_PROC_FD_H
#define LIBC_PROC_FD_H

int pipe(int fd2[2]) { return pipe2(fd2, 0); }

int pipe2(int fd2[2], int flags) {
    long r;
    if (!fd2) {
        errno = EFAULT;
        return -1;
    }
    if (flags & ~(O_NONBLOCK | O_CLOEXEC)) {
        errno = EINVAL;
        return -1;
    }
    r = __ml_call6(LX_SYS_pipe2, (long)fd2, (long)flags, 0, 0, 0, 0);
    return (int)__ml_ret(r);
}

int dup(int fd) {
    long r = __ml_call6(LX_SYS_dup, (long)fd, 0, 0, 0, 0, 0);
    return (int)__ml_ret(r);
}

int dup2(int oldfd, int newfd) {
    long r;
    if (newfd < 0) {
        errno = EBADF;
        return -1;
    }
    if (oldfd == newfd) {
        /* Validate oldfd (Linux succeeds only for a live fd). */
        r = __ml_call6(LX_SYS_fcntl, (long)oldfd, LX_F_GETFD, 0, 0, 0,
                       0);
        if (__ml_ret(r) != 0 && errno == EBADF) return -1;
        return newfd;
    }
    r = __ml_call6(LX_SYS_dup3, (long)oldfd, (long)newfd, 0, 0, 0, 0);
    return (int)__ml_ret(r);
}

int dup3(int oldfd, int newfd, int flags) {
    long r;
    if (flags & ~O_CLOEXEC) {
        errno = EINVAL;
        return -1;
    }
    if (oldfd == newfd) {
        errno = EINVAL;
        return -1;
    }
    r = __ml_call6(LX_SYS_dup3, (long)oldfd, (long)newfd, (long)flags, 0,
                   0, 0);
    return (int)__ml_ret(r);
}

#endif /* LIBC_PROC_FD_H */
