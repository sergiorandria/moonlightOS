/*
 * proc_wait.h - wait family and siginfo translation.
 *
 * Verbatim split from proc.c; included only by proc.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * environment and process state defined in earlier unity headers.
 */
#ifndef LIBC_PROC_WAIT_H
#define LIBC_PROC_WAIT_H

int wait(int *status) { return waitpid(-1, status, 0); }

int waitpid(int pid, int *status, int options) {
    long r;
    /* waitpid-only options: WNOWAIT/WEXITED/WSTOPPED belong to
     * waitid (Linux rejects them here with EINVAL). WUNTRACED and
     * WCONTINUED are accepted (no job control: never match, but
     * valid). pid 0 / <-1 are group forms (single group per
     * thread); pid < -1 with -pid != self matches nothing, which
     * the kernel reports as ECHILD. */
    if (options & ~(WNOHANG | WUNTRACED | WCONTINUED)) {
        errno = EINVAL;
        return -1;
    }
    if (pid == 0) pid = -1; /* own group == self: any child */
    r = __ml_call6(LX_SYS_wait4, (long)pid, (long)status,
                   (long)options, 0, 0, 0);
    return (int)__ml_ret(r);
}

int wait3(int *status, int options, struct rusage *rusage) {
    int r = waitpid(-1, status, options);
    if (r >= 0 && rusage) {
        /* No per-child accounting on this target (documented):
         * report real zeros. */
        memset(rusage, 0, sizeof(*rusage));
    }
    return r;
}

int wait4(int pid, int *status, int options, struct rusage *rusage) {
    long r;
    if (options & ~(WNOHANG | WUNTRACED | WCONTINUED)) {
        errno = EINVAL;
        return -1;
    }
    if (pid == 0) pid = -1;
    r = __ml_call6(LX_SYS_wait4, (long)pid, (long)status,
                   (long)options, 0, 0, 0);
    r = __ml_ret(r);
    if (r >= 0 && rusage) memset(rusage, 0, sizeof(*rusage));
    return (int)r;
}

int waitid(idtype_t idtype, id_t id, siginfo_t *infop, int options) {
    int pid, status = 0, r;
    unsigned kopt = 0;
    if (idtype < P_ALL || idtype > P_PIDFD ||
        (options & ~(WNOHANG | WUNTRACED | WCONTINUED | WEXITED |
                     WSTOPPED | WNOWAIT))) {
        errno = EINVAL;
        return -1;
    }
    if (idtype == P_PIDFD) { /* no pidfds on this target */
        errno = EINVAL;
        return -1;
    }
    /* Exactly one state selector is required (Linux EINVAL). */
    if (!(options & (WEXITED | WSTOPPED | WCONTINUED))) {
        errno = EINVAL;
        return -1;
    }
    if (idtype == P_ALL) {
        if (id != 0) { /* Linux: P_ALL takes no id */
            errno = EINVAL;
            return -1;
        }
        pid = -1;
    } else if (idtype == P_PID) {
        if (id <= 0) {
            errno = EINVAL;
            return -1;
        }
        pid = (int)id;
    } else { /* P_PGID */
        if (id < 0) {
            errno = EINVAL;
            return -1;
        }
        pid = id == 0 ? 0 : -(int)id;
    }
    /* Only exited children exist (no job control): a wait without
     * WEXITED can never match. WNOHANG reports "no change" with a
     * zeroed siginfo (si_pid 0); blocking would hang forever, so
     * report the same (stop events never occur). */
    if (!(options & WEXITED)) {
        if (infop) memset(infop, 0, sizeof(*infop));
        return 0;
    }
    if (options & WNOHANG) kopt |= WNOHANG;
    if (options & WNOWAIT) kopt |= LX_WNOWAIT;
    /* WUNTRACED/WCONTINUED/WSTOPPED/WEXITED need no kernel bits:
     * accepted above, no stopped/continued states exist. */
    r = (int)__ml_ret(__ml_call6(LX_SYS_wait4, (long)pid, (long)&status,
                                 (long)kopt, 0, 0, 0));
    if (r == -1 && errno == EAGAIN && (options & WNOHANG)) {
        /* Translate: kernel EAGAIN == "would block". waitpid leaks
         * the raw EAGAIN too, but waitid's contract is "return 0
         * with si_pid 0 when nothing changed". */
        if (infop) memset(infop, 0, sizeof(*infop));
        return 0;
    }
    if (r < 0) return -1;
    if (infop) {
        memset(infop, 0, sizeof(*infop));
        infop->si_signo = SIGCHLD;
        infop->si_errno = 0;
        infop->si_value.sigchld_pid = r;
        if (WIFEXITED(status)) {
            infop->si_code = CLD_EXITED;
            infop->si_value.sival_int = WEXITSTATUS(status);
        } else if (WIFSIGNALED(status)) {
            infop->si_code = CLD_KILLED;
            infop->si_value.sival_int = WTERMSIG(status);
        } else if (WIFSTOPPED(status)) {
            infop->si_code = CLD_STOPPED;
            infop->si_value.sival_int = WSTOPSIG(status);
        } else {
            infop->si_code = CLD_CONTINUED;
        }
    }
    return 0;
}

#endif /* LIBC_PROC_WAIT_H */
