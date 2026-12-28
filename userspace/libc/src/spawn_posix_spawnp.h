/*
 * spawn_posix_spawnp.h - PATH-searching posix_spawnp wrapper.
 *
 * Verbatim split from spawn.c; included only by spawn.c in the
 * libc single-TU build. Not standalone: shares spawn attribute and
 * file-action types from spawn headers in this TU.
 */
#ifndef LIBC_SPAWN_POSIX_SPAWNP_H
#define LIBC_SPAWN_POSIX_SPAWNP_H

int posix_spawnp(pid_t *pid, const char *file,
                 const posix_spawn_file_actions_t *fa,
                 const posix_spawnattr_t *attr, char *const argv[],
                 char *const envp[]) {
    const char *path;
    char cand[256];
    pid_t p;
    int r;
    if (!file) {
        errno = EINVAL;
        return EINVAL;
    }
    if (strchr(file, '/')) return posix_spawn(pid, file, fa, attr, argv,
                                              envp);
    path = getenv("PATH");
    if (!path || !*path) path = "/bin:/usr/bin";
    for (;;) {
        size_t n = 0;
        while (*path && *path != ':') {
            if (n + 1 < sizeof(cand)) cand[n++] = *path;
            path++;
        }
        if (*path == ':') path++;
        if (n > 0) {
            size_t i;
            if (n + 1 + strlen(file) < sizeof(cand)) {
                cand[n++] = '/';
                for (i = 0; file[i]; i++) cand[n++] = file[i];
                cand[n] = '\0';
                r = posix_spawn(&p, cand, fa, attr, argv, envp);
                if (r == 0) {
                    if (pid) *pid = p;
                    return 0;
                }
                if (r != ENOENT) return r;
            }
        }
        if (!*path) break;
    }
    return ENOENT;
}

#endif /* LIBC_SPAWN_POSIX_SPAWNP_H */
