/*
 * stdio_print.h - stdout/stderr FILE pointers and fd print helpers.
 *
 * Verbatim split from stdio.c; included only by stdio.c in the libc
 * single-TU build. Not standalone: shares FILE internals and helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDIO_PRINT_H
#define LIBC_STDIO_PRINT_H

/* ---- print to fds ---- */

static FILE __ml_stdin = {.fd = 0};
static FILE __ml_stdout = {.fd = 1};
static FILE __ml_stderr = {.fd = 2};
FILE *__stdin_ptr = &__ml_stdin;
FILE *__stdout_ptr = &__ml_stdout;
FILE *__stderr_ptr = &__ml_stderr;

/* Forward: memory-stream byte sink (defined below with the memstreams). */
static int ml_mem_putc(int c, FILE *f);
static void ml_wbuf_publish(FILE *f);

int vprintf(const char *fmt, va_list ap) {
    char buf[1024];
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    long off = 0;
    if (n < 0) return n;
    if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
    while (off < n) {
        long w = write(1, buf + off, (size_t)(n - off));
        if (w <= 0) return -1;
        off += w;
    }
    return n;
}

int printf(const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vprintf(fmt, ap);
    va_end(ap);
    return r;
}

int vfprintf(FILE *f, const char *fmt, va_list ap) {
    char *out = 0;
    int n, wrote;
    if (!f || !fmt) return -1;
    n = vasprintf(&out, fmt, ap);
    if (n < 0) return -1;
    wrote = (int)fwrite(out, 1, (size_t)n, f);
    free(out);
    if (wrote != n) {
        f->err = 1;
        return -1;
    }
    return n;
}

int fprintf(FILE *f, const char *fmt, ...) {
    va_list ap;
    int n;
    if (!f) return -1;
    va_start(ap, fmt);
    n = vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}

int puts(const char *s) {
    size_t n = strlen(s);
    if (write(1, s, n) < 0) return EOF;
    if (write(1, "\n", 1) < 0) return EOF;
    return 0;
}

int putchar(int c) {
    char ch = (char)c;
    return write(1, &ch, 1) == 1 ? c : EOF;
}

int fputs(const char *s, FILE *f) {
    size_t n;
    if (!f) return EOF;
    n = strlen(s);
    return write(f->fd, s, n) < 0 ? EOF : 0;
}

int fputc(int c, FILE *f) {
    char ch = (char)c;
    if (!f) return EOF;
    if (f->kind != 0) return ml_mem_putc(c, f);
    if (write(f->fd, &ch, 1) != 1) {
        f->err = 1;
        return EOF;
    }
    return c;
}

int putc(int c, FILE *f) { return fputc(c, f); }

#endif /* LIBC_STDIO_PRINT_H */
