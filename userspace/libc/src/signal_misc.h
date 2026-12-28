/*
 * signal_misc.h - pthread_sigmask and signal description printing.
 *
 * Verbatim split from signal.c; included only by signal.c in the
 * libc single-TU build. Not standalone: shares handler table and
 * signal masks defined in earlier unity headers.
 */
#ifndef LIBC_SIGNAL_MISC_H
#define LIBC_SIGNAL_MISC_H

/* ---- psignal / psiginfo / pthread_sigmask ---- */

#include <stdio.h>

int pthread_sigmask(int how, const sigset_t *set, sigset_t *old) {
    return sigprocmask(how, set, old);
}

void psignal(int sig, const char *msg) {
    const char *desc = strsignal(sig);
    if (msg && *msg) dprintf(2, "%s: %s\n", msg, desc ? desc : "Unknown signal");
    else dprintf(2, "%s\n", desc ? desc : "Unknown signal");
}

void psiginfo(const siginfo_t *info, const char *msg) {
    psignal(info ? info->si_signo : 0, msg);
}

#endif /* LIBC_SIGNAL_MISC_H */
