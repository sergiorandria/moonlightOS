/*
 * spawn_posix_spawn.h - vfork, child file actions, exec and parent error pipe.
 *
 * Verbatim split from spawn.c; included only by spawn.c in the
 * libc single-TU build. Not standalone: shares spawn attribute and
 * file-action types from spawn headers in this TU.
 */
#ifndef LIBC_SPAWN_POSIX_SPAWN_H
#define LIBC_SPAWN_POSIX_SPAWN_H

int posix_spawn(pid_t *pid, const char *path,
                const posix_spawn_file_actions_t *fa,
                const posix_spawnattr_t *attr, char *const argv[],
                char *const envp[]) {
    long c;
    int status_pipe[2];
    if (!path) {
        errno = EINVAL;
        return EINVAL;
    }
    /* Error pipe: child reports exec errno to the parent. */
    if (pipe(status_pipe) != 0) return errno;
    c = __ml_call6(LX_SYS_clone, LX_CLONE_VFORK | LX_CLONE_VM | 17, 0, 0,
                   0, 0, 0);
    if (__ml_ret(c) != 0 && c < 0) {
        int e = errno;
        close(status_pipe[0]);
        close(status_pipe[1]);
        errno = e;
        return e;
    }
    if (c == 0) {
        /* Child (vfork: parent sleeps until we exec/exit). */
        int i, e;
        close(status_pipe[0]);
        if (attr && (attr->flags & POSIX_SPAWN_SETSIGMASK))
            sigprocmask(SIG_SETMASK, &attr->mask, 0);
        if (fa) {
            for (i = 0; i < fa->fd_n; i++) {
                if (fa->fd_op[i] == 1) {
                    int nf =
                        open(fa->fd_path[i], fa->fd_flags[i], 0666);
                    if (nf < 0) {
                        e = errno;
                        write(status_pipe[1], &e, sizeof(e));
                        close(status_pipe[1]);
                        goto child_fail;
                    }
                    if (nf != fa->fd_fd[i]) {
                        dup2(nf, fa->fd_fd[i]);
                        close(nf);
                    }
                } else if (fa->fd_op[i] == 2) {
                    close(fa->fd_fd[i]);
                } else if (fa->fd_op[i] == 3) {
                    dup2(fa->fd_fd[i], fa->fd_map[i]);
                }
            }
        }
        execve(path, argv, envp ? envp : environ);
        e = errno;
        /* Report failure to the parent, then exit 127. */
        write(status_pipe[1], &e, sizeof(e));
        close(status_pipe[1]);
    child_fail: {
        long code = 127;
        __ml_raw6(LX_SYS_exit, code, 0, 0, 0, 0, 0);
        for (;;) {
        }
    }
    }
    /* Parent (resumed after child exec/exit). */
    {
        int e = 0;
        long n;
        close(status_pipe[1]);
        n = read(status_pipe[0], &e, sizeof(e));
        close(status_pipe[0]);
        if (n == sizeof(e)) {
            /* Child failed before exec: reap the 127 corpse. */
            int st;
            waitpid((int)c, &st, 0);
            errno = e;
            return e;
        }
        if (pid) *pid = (pid_t)c;
        return 0;
    }
}

#endif /* LIBC_SPAWN_POSIX_SPAWN_H */
