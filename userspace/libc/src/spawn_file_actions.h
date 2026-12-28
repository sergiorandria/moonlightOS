/*
 * spawn_file_actions.h - file-action table initialization and appenders.
 *
 * Verbatim split from spawn.c; included only by spawn.c in the
 * libc single-TU build. Not standalone: shares spawn attribute and
 * file-action types from spawn headers in this TU.
 */
#ifndef LIBC_SPAWN_FILE_ACTIONS_H
#define LIBC_SPAWN_FILE_ACTIONS_H

int posix_spawn_file_actions_init(posix_spawn_file_actions_t *f) {
    if (!f) {
        errno = EINVAL;
        return EINVAL;
    }
    memset(f, 0, sizeof(*f));
    return 0;
}

int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *f) {
    if (!f) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

static int ml_fa_add(posix_spawn_file_actions_t *f, int op, int fd,
                     int fd2) {
    if (!f || f->fd_n >= 16) {
        errno = EINVAL;
        return EINVAL;
    }
    f->fd_op[f->fd_n] = op;
    f->fd_fd[f->fd_n] = fd;
    f->fd_map[f->fd_n] = fd2;
    f->fd_flags[f->fd_n] = 0;
    f->fd_path[f->fd_n][0] = '\0';
    f->fd_n++;
    return 0;
}

int posix_spawn_file_actions_addopen(posix_spawn_file_actions_t *f,
                                     int fd, const char *path, int flags,
                                     mode_t mode) {
    size_t n;
    (void)mode;
    if (!f || !path) {
        errno = EINVAL;
        return EINVAL;
    }
    n = strlen(path);
    if (n >= 64) {
        errno = ENAMETOOLONG;
        return ENAMETOOLONG;
    }
    if (ml_fa_add(f, 1, fd, 0) != 0) return EINVAL;
    f->fd_flags[f->fd_n - 1] = flags;
    memcpy(f->fd_path[f->fd_n - 1], path, n + 1);
    return 0;
}

int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *f,
                                      int fd) {
    return ml_fa_add(f, 2, fd, 0);
}

int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *f,
                                     int old, int newf) {
    return ml_fa_add(f, 3, old, newf);
}

#endif /* LIBC_SPAWN_FILE_ACTIONS_H */
