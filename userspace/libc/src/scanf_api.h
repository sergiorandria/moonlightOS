/*
 * scanf_api.h - string, file and stdin scanf wrappers.
 *
 * Verbatim split from scanf.c; included only by scanf.c in the libc
 * single-TU build.  * Not standalone: shares the input cursor, tokenizers and scan
 * engine defined in earlier unity headers.
 */
#ifndef LIBC_SCANF_API_H
#define LIBC_SCANF_API_H

int vsscanf(const char *s, const char *fmt, va_list ap) {
    ML_IN in;
    if (!s || !fmt) return EOF;
    in.f = 0;
    in.s = s;
    in.consumed = 0;
    in.failed = 0;
    return ml_scan(&in, fmt, ap);
}

int sscanf(const char *s, const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsscanf(s, fmt, ap);
    va_end(ap);
    return r;
}

int vfscanf(FILE *f, const char *fmt, va_list ap) {
    ML_IN in;
    if (!f || !fmt) return EOF;
    in.f = f;
    in.s = 0;
    in.consumed = 0;
    in.failed = 0;
    return ml_scan(&in, fmt, ap);
}

int fscanf(FILE *f, const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfscanf(f, fmt, ap);
    va_end(ap);
    return r;
}

int vscanf(const char *fmt, va_list ap) { return vfscanf(stdin, fmt, ap); }

int scanf(const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vscanf(fmt, ap);
    va_end(ap);
    return r;
}

#endif /* LIBC_SCANF_API_H */
