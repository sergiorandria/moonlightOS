/*
 * proc_session.h - process group and session queries.
 *
 * Verbatim split from proc.c; included only by proc.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * environment and process state defined in earlier unity headers.
 */
#ifndef LIBC_PROC_SESSION_H
#define LIBC_PROC_SESSION_H

/* ---- sessions: one group/session per thread (real, trivial) ---- */

int getpgrp(void) { return getpid(); }

int getpgid(int pid) {
    int me = getpid();
    if (pid != 0 && pid != me) {
        errno = ESRCH;
        return -1;
    }
    return me;
}

int setpgid(int pid, int pgid) {
    int me = getpid();
    if (pid != 0 && pid != me) {
        errno = ESRCH;
        return -1;
    }
    if (pgid != 0 && pgid != me) {
        errno = EPERM;
        return -1;
    }
    return 0;
}

int setsid(void) { return getpid(); }

#endif /* LIBC_PROC_SESSION_H */
