/*
 * string_posix.h - POSIX/BSD extras.
 *
 * Verbatim split from string.c; included only by string.c in the
 * libc single-TU build. Not standalone: shares no mutable state,
 * only the declarations from string.h and stdlib.h.
 */
#ifndef LIBC_STRING_POSIX_H
#define LIBC_STRING_POSIX_H

/* ---- POSIX/BSD extras (pure, real) ---- */

char *strsep(char **sp, const char *delim) {
    char *s, *p;
    if (!sp || !*sp) return 0;
    s = *sp;
    p = s + strcspn(s, delim ? delim : "");
    if (*p) {
        *p = '\0';
        *sp = p + 1;
    } else {
        *sp = 0;
    }
    return s;
}

void *memccpy(void *d, const void *s, int c, size_t n) {
    unsigned char *dd = d;
    const unsigned char *ss = s;
    while (n--) {
        *dd = *ss;
        if (*ss == (unsigned char)c) return dd + 1;
        dd++;
        ss++;
    }
    return 0;
}

char *stpcpy(char *d, const char *s) {
    while ((*d = *s)) {
        d++;
        s++;
    }
    return d;
}

char *stpncpy(char *d, const char *s, size_t n) {
    size_t sl = strnlen(s, n), i;
    for (i = 0; i < sl; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = '\0';
    /* NUL fit (sl < n) -> point at it; else d + n. */
    return d + sl;
}

char *strsignal(int sig) {
    /* Matches signal.h numbers; unknown -> "Unknown signal". */
    static const char *const ml_signames[] = {
        "Unknown signal", "Hangup", "Interrupt", "Quit",
        "Illegal instruction", "Trace/breakpoint trap", "Aborted",
        "Bus error", "Floating point exception", "Killed", "User defined 1",
        "Segmentation fault", "User defined 2", "Broken pipe",
        "Alarm clock", "Terminated", "Unknown signal", "Child exited",
        "Continued", "Stopped (signal)", "Stopped", "Stopped (tty input)",
        "Stopped (tty output)", "Urgent I/O", "CPU limit", "File size limit",
        "Virtual timer", "Profiling timer", "Window changed", "I/O possible",
        "Power failure", "Bad system call"};
    if (sig < 0 ||
        sig >= (int)(sizeof(ml_signames) / sizeof(ml_signames[0])))
        return (char *)"Unknown signal";
    return (char *)ml_signames[sig];
}

/* ---- GNU/BSD extras ---- */

void *memrchr(const void *s, int c, size_t n) {
    const unsigned char *p = s;
    while (n > 0) {
        n--;
        if (p[n] == (unsigned char)c) return (void *)(p + n);
    }
    return 0;
}

#endif /* LIBC_STRING_POSIX_H */
