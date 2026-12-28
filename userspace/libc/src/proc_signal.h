/*
 * proc_signal.h - signal sending helpers and atfork weak hooks.
 *
 * Verbatim split from proc.c; included only by proc.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * environment and process state defined in earlier unity headers.
 */
#ifndef LIBC_PROC_SIGNAL_H
#define LIBC_PROC_SIGNAL_H

long __ml_ret(long r);

int kill(int pid, int sig) {
    long r;
    if (sig < 0 || sig >= NSIG) {
        errno = EINVAL;
        return -1;
    }
    r = __ml_raw6(LX_SYS_kill, (long)pid, (long)sig, 0, 0, 0, 0);
    return (int)__ml_ret(r);
}

int killpg(int grp, int sig) {
    /* Single process group per thread (getpgrp == getpid): only our
     * own group exists. */
    if (grp != 0 && grp != getpid()) {
        errno = ESRCH;
        return -1;
    }
    return kill(grp == 0 ? getpid() : grp, sig);
}

int tgkill(int tgid, int tid, int sig) {
    long r;
    if (sig < 0 || sig >= NSIG) {
        errno = EINVAL;
        return -1;
    }
    r = __ml_raw6(LX_SYS_tgkill, (long)tgid, (long)tid, (long)sig, 0, 0,
                  0);
    return (int)__ml_ret(r);
}

/* atfork hooks (strong definitions live in pthread.c; these weak
 * no-ops keep proc.c linkable without it). */
__attribute__((weak)) void __ml_atfork_prepare(void) {}
__attribute__((weak)) void __ml_atfork_parent(void) {}
__attribute__((weak)) void __ml_atfork_child(void) {}

#endif /* LIBC_PROC_SIGNAL_H */
