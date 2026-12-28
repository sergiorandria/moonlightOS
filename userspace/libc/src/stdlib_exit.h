/*
 * stdlib_exit.h - atexit, exit, abort and assertion failure.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_EXIT_H
#define LIBC_STDLIB_EXIT_H

/* ---- exit ---- */

#define ML_ATEXIT_MAX 32
static void (*ml_atexit_fns[ML_ATEXIT_MAX])(void);
static int ml_atexit_n = 0;

int atexit(void (*fn)(void)) {
    if (!fn || ml_atexit_n >= ML_ATEXIT_MAX) return -1;
    ml_atexit_fns[ml_atexit_n++] = fn;
    return 0;
}

void _Exit(int code) {
    __ml_raw6(LX_SYS_exit_group, code, 0, 0, 0, 0, 0);
    for (;;) __ml_raw6(LX_SYS_exit_group, code, 0, 0, 0, 0, 0);
}

void exit(int code) {
    while (ml_atexit_n > 0) ml_atexit_fns[--ml_atexit_n]();
    _Exit(code);
}

void abort(void) {
    /* A SIGABRT handler runs first (raise honors the table); the
     * default disposition parks the thread with 128+SIGABRT = 134. */
    raise(SIGABRT);
    _Exit(134);
}

void __assert_fail(const char *expr, const char *file, int line) {
    const char *p;
    (void)p;
    write(2, "assert: ", 8);
    write(2, expr, strlen(expr));
    write(2, " at ", 4);
    write(2, file, strlen(file));
    write(2, "\n", 1);
    (void)line;
    abort();
}


#endif /* LIBC_STDLIB_EXIT_H */
