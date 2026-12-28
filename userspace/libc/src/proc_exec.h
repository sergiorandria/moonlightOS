/*
 * proc_exec.h - fork, clone and exec family.
 *
 * Verbatim split from proc.c; included only by proc.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * environment and process state defined in earlier unity headers.
 */
#ifndef LIBC_PROC_EXEC_H
#define LIBC_PROC_EXEC_H

int fork(void) {
    long r;
    __ml_atfork_prepare();
    r = __ml_call6(LX_SYS_clone, 17, 0, 0, 0, 0, 0);
    if (r == 0) __ml_atfork_child();
    else if (r > 0) __ml_atfork_parent();
    return (int)__ml_ret(r);
}

int vfork(void) {
    long r;
    __ml_atfork_prepare();
    r = __ml_call6(LX_SYS_clone, LX_CLONE_VFORK | LX_CLONE_VM | 17, 0,
                   0, 0, 0, 0);
    if (r == 0) __ml_atfork_child();
    else if (r > 0) __ml_atfork_parent();
    return (int)__ml_ret(r);
}

long clone(unsigned long flags, void *stack, int *ptid, void *tls,
           int *ctid) {
    long r = __ml_call6(LX_SYS_clone, (long)flags, (long)stack,
                        (long)ptid, (long)tls, (long)ctid, 0);
    return __ml_ret(r);
}

int execve(const char *path, char *const argv[], char *const envp[]) {
    long r;
    (void)argv;
    (void)envp; /* _start synthesizes argc/argv; environ is inherited */
    if (!path) {
        errno = EFAULT;
        return -1;
    }
    r = __ml_call6(LX_SYS_execve, (long)path, (long)argv, (long)envp, 0,
                   0, 0);
    __ml_ret(r);
    return -1; /* success never returns */
}

int execv(const char *path, char *const argv[]) {
    return execve(path, argv, environ);
}

static int ml_exec_path(const char *file, char *const argv[],
                        char *const envp[]) {
    /* PATH search (execvp/execlp): slash means direct, else try
     * each colon component with a bounded buffer. */
    const char *path = getenv("PATH");
    char cand[256];
    size_t i;
    if (!file) {
        errno = ENOENT;
        return -1;
    }
    if (strchr(file, '/')) return execve(file, argv, envp);
    if (!path || !*path) path = "/bin:/usr/bin";
    for (;;) {
        size_t n = 0;
        while (*path && *path != ':') {
            if (n + 1 < sizeof(cand)) cand[n++] = *path;
            path++;
        }
        if (*path == ':') path++;
        if (n > 0) {
            if (n + 1 + strlen(file) >= sizeof(cand)) {
                errno = ENAMETOOLONG;
                return -1;
            }
            cand[n++] = '/';
            for (i = 0; file[i]; i++) cand[n++] = file[i];
            cand[n] = '\0';
            execve(cand, argv, envp);
            if (errno != ENOENT) return -1;
        }
        if (!*path) break;
    }
    errno = ENOENT;
    return -1;
}

int execvp(const char *file, char *const argv[]) {
    return ml_exec_path(file, argv, environ);
}

int execvpe(const char *file, char *const argv[], char *const envp[]) {
    const char *old_path;
    char *path_copy = 0;
    if (!file || !argv) {
        errno = file ? EINVAL : ENOENT;
        return -1;
    }
    if (strchr(file, '/')) return execve(file, argv, envp);
    /* PATH search honoring the caller's envp, not environ. */
    old_path = 0;
    if (envp) {
        int i;
        for (i = 0; envp[i]; i++) {
            if (strncmp(envp[i], "PATH=", 5) == 0) {
                old_path = envp[i] + 5;
                break;
            }
        }
    }
    if (!old_path) old_path = getenv("PATH");
    if (!old_path || !*old_path) old_path = "/bin:/usr/bin";
    path_copy = strdup(old_path);
    if (!path_copy) return -1;
    {
        char *save = 0, *dir, cand[256];
        size_t i;
        for (dir = strtok_r(path_copy, ":", &save); dir;
             dir = strtok_r(0, ":", &save)) {
            size_t n = strlen(dir);
            if (n == 0 || n + 1 + strlen(file) >= sizeof(cand)) continue;
            memcpy(cand, dir, n);
            cand[n] = '/';
            for (i = 0; file[i] && n + 1 + i < sizeof(cand); i++)
                cand[n + 1 + i] = file[i];
            cand[n + 1 + i] = '\0';
            execve(cand, argv, envp);
            if (errno != ENOENT) {
                free(path_copy);
                return -1;
            }
        }
    }
    free(path_copy);
    errno = ENOENT;
    return -1;
}

int execl(const char *path, const char *arg, ...) {
    va_list ap;
    char *argv[16];
    int i = 0;
    va_start(ap, arg);
    while (i < 15) {
        const char *a = (i == 0) ? arg : va_arg(ap, const char *);
        argv[i++] = (char *)a;
        if (!a) break;
    }
    argv[15] = 0;
    va_end(ap);
    return execve(path, argv, environ);
}

int execlp(const char *file, const char *arg, ...) {
    va_list ap;
    char *argv[16];
    int i = 0;
    va_start(ap, arg);
    while (i < 15) {
        const char *a = (i == 0) ? arg : va_arg(ap, const char *);
        argv[i++] = (char *)a;
        if (!a) break;
    }
    argv[15] = 0;
    va_end(ap);
    return execvp(file, argv);
}

int execle(const char *path, const char *arg, ...) {
    va_list ap;
    char *argv[16];
    char *const *envp;
    int i = 0;
    va_start(ap, arg);
    while (i < 15) {
        const char *a = (i == 0) ? arg : va_arg(ap, const char *);
        argv[i++] = (char *)a;
        if (!a) break;
    }
    argv[15] = 0;
    envp = va_arg(ap, char *const *);
    va_end(ap);
    return execve(path, argv, envp);
}

#endif /* LIBC_PROC_EXEC_H */
