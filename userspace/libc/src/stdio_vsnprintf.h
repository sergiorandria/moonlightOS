/*
 * stdio_vsnprintf.h - vsnprintf, allocation-backed and fd-backed formatted output.
 *
 * Verbatim split from stdio.c; included only by stdio.c in the libc
 * single-TU build. Not standalone: shares FILE internals and helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDIO_VSNPRINTF_H
#define LIBC_STDIO_VSNPRINTF_H

int vsnprintf(char *s, size_t n, const char *fmt, va_list ap) {
    __ML_OUT o = {s, n, 0};
    if (n > 0) s[0] = '\0';
    if (!fmt) return -1;
    while (*fmt) {
        if (*fmt != '%') {
            __ml_emit(&o, *fmt++);
            continue;
        }
        fmt++;
        {
            int flags = 0, width = 0, prec = -1, len = 0; /* len:0 none 1 l 2 ll/z */
            int done = 0;
            while (!done) {
                if (*fmt == '-') {
                    flags |= 1;
                    fmt++;
                } else if (*fmt == '0') {
                    flags |= 2;
                    fmt++;
                } else if (*fmt == '+') {
                    flags |= 8;
                    fmt++;
                } else if (*fmt == ' ') {
                    flags |= 16;
                    fmt++;
                } else if (*fmt == '#') {
                    flags |= 4;
                    fmt++;
                } else {
                    done = 1;
                }
            }
            if (*fmt == '*') {
                width = va_arg(ap, int);
                fmt++;
            } else {
                while (*fmt >= '0' && *fmt <= '9')
                    width = width * 10 + (*fmt++ - '0');
            }
            if (*fmt == '.') {
                fmt++;
                prec = 0;
                if (*fmt == '*') {
                    prec = va_arg(ap, int);
                    fmt++;
                } else {
                    while (*fmt >= '0' && *fmt <= '9')
                        prec = prec * 10 + (*fmt++ - '0');
                }
            }
            if (*fmt == 'l') {
                fmt++;
                len = 1;
                if (*fmt == 'l') {
                    fmt++;
                    len = 2;
                }
            } else if (*fmt == 'z' || *fmt == 't') {
                fmt++;
                len = 2;
            } else if (*fmt == 'h') {
                fmt++; /* promoted anyway */
                if (*fmt == 'h') fmt++;
            }
            switch (*fmt) {
            case 'd':
            case 'i': {
                long long v = (len == 2) ? va_arg(ap, long long)
                              : (len == 1) ? va_arg(ap, long)
                                           : va_arg(ap, int);
                __ml_num(&o, (unsigned long long)v, 10, "0123456789",
                         width, prec, flags | 32);
                break;
            }
            case 'u': {
                unsigned long long v =
                    (len == 2)   ? va_arg(ap, unsigned long long)
                    : (len == 1) ? va_arg(ap, unsigned long)
                                 : va_arg(ap, unsigned);
                __ml_num(&o, v, 10, "0123456789", width, prec, flags);
                break;
            }
            case 'x':
            case 'X': {
                unsigned long long v =
                    (len == 2)   ? va_arg(ap, unsigned long long)
                    : (len == 1) ? va_arg(ap, unsigned long)
                                 : va_arg(ap, unsigned);
                __ml_num(&o, v, 16,
                         *fmt == 'x' ? "0123456789abcdef"
                                     : "0123456789ABCDEF",
                         width, prec, flags);
                break;
            }
            case 'o': {
                unsigned long long v =
                    (len == 2)   ? va_arg(ap, unsigned long long)
                    : (len == 1) ? va_arg(ap, unsigned long)
                                 : va_arg(ap, unsigned);
                __ml_num(&o, v, 8, "0123456789", width, prec, flags);
                break;
            }
            case 'p': {
                void *v = va_arg(ap, void *);
                __ml_emitn(&o, "0x", 2);
                __ml_num(&o, (unsigned long)v, 16, "0123456789abcdef", 0,
                         -1, 0);
                break;
            }
            case 'c': {
                int i;
                if (len == 1) {
                    /* %lc: wide char -> UTF-8, width-padded. */
                    wint_t wc = va_arg(ap, wint_t);
                    char mb[MB_LEN_MAX];
                    mbstate_t st;
                    size_t r;
                    memset(&st, 0, sizeof(st));
                    r = wcrtomb(mb, (wchar_t)wc, &st);
                    if (r == (size_t)-1) {
                        mb[0] = '?';
                        r = 1;
                    }
                    if (!(flags & 1))
                        for (i = (int)r; i < width; i++)
                            __ml_emit(&o, ' ');
                    __ml_emitn(&o, mb, r);
                    if (flags & 1)
                        for (i = (int)r; i < width; i++)
                            __ml_emit(&o, ' ');
                    break;
                }
                {
                    int c = va_arg(ap, int);
                    if (!(flags & 1))
                        for (i = 1; i < width; i++) __ml_emit(&o, ' ');
                    __ml_emit(&o, (char)c);
                    if (flags & 1)
                        for (i = 1; i < width; i++) __ml_emit(&o, ' ');
                }
                break;
            }
            case 's': {
                if (len == 1) {
                    /* %ls: wide string -> UTF-8. Width counts wide
                     * chars (minimum), precision caps output BYTES
                     * without splitting a char (documented). */
                    const wchar_t *wstr = va_arg(ap, const wchar_t *);
                    size_t wlen = 0, blen = 0, wi;
                    int i, pad;
                    mbstate_t st;
                    char *mb;
                    if (!wstr) wstr = L"(null)";
                    memset(&st, 0, sizeof(st));
                    while (wstr[wlen]) wlen++;
                    mb = malloc(wlen * MB_LEN_MAX + 1);
                    if (mb) {
                        for (wi = 0; wi < wlen; wi++) {
                            char tmp[MB_LEN_MAX];
                            size_t r = wcrtomb(tmp, wstr[wi], &st);
                            size_t k;
                            if (r == (size_t)-1) {
                                tmp[0] = '?';
                                r = 1;
                                memset(&st, 0, sizeof(st));
                            }
                            if (prec >= 0 && blen + r > (size_t)prec)
                                break;
                            for (k = 0; k < r; k++) mb[blen++] = tmp[k];
                        }
                        pad = width - (int)(wi < wlen ? wi : wlen);
                        if (pad < 0) pad = 0;
                        if (!(flags & 1))
                            for (i = 0; i < pad; i++) __ml_emit(&o, ' ');
                        __ml_emitn(&o, mb, blen);
                        if (flags & 1)
                            for (i = 0; i < pad; i++) __ml_emit(&o, ' ');
                        free(mb);
                    }
                    break;
                }
                {
                    const char *str = va_arg(ap, const char *);
                    size_t sl, i;
                    int pad;
                    if (!str) str = "(null)";
                    sl = strlen(str);
                    if (prec >= 0 && (size_t)prec < sl) sl = (size_t)prec;
                    pad = width - (int)sl;
                    if (pad < 0) pad = 0;
                    if (!(flags & 1))
                        for (i = 0; i < (size_t)pad; i++)
                            __ml_emit(&o, ' ');
                    __ml_emitn(&o, str, sl);
                    if (flags & 1)
                        for (i = 0; i < (size_t)pad; i++)
                            __ml_emit(&o, ' ');
                }
                break;
            }
            case 'f':
            case 'F':
            case 'e':
            case 'E':
            case 'g':
            case 'G':
            case 'a':
            case 'A': {
                double v = va_arg(ap, double);
                ml_fp_format(&o, v, *fmt, width, prec, flags);
                break;
            }
            case 'm': {
                /* glibc: current errno string. */
                const char *str = strerror(errno);
                size_t sl;
                int pad, i;
                if (!str) str = "";
                sl = strlen(str);
                if (prec >= 0 && (size_t)prec < sl) sl = (size_t)prec;
                pad = width - (int)sl;
                if (pad < 0) pad = 0;
                if (!(flags & 1))
                    for (i = 0; i < pad; i++) __ml_emit(&o, ' ');
                __ml_emitn(&o, str, sl);
                if (flags & 1)
                    for (i = 0; i < pad; i++) __ml_emit(&o, ' ');
                break;
            }
            case 'n': {
                /* Store the count so far (never fails). */
                if (len == 2) *va_arg(ap, long long *) = (long long)o.len;
                else if (len == 1) *va_arg(ap, long *) = (long)o.len;
                else if (*fmt == 'n') {
                    /* bare %n: int (length modifiers h/hh/ etc. use
                     * the matching width below). */
                    *va_arg(ap, int *) = (int)o.len;
                }
                break;
            }
            case 'C':
            case 'S': {
                /* %C = %lc, %S = %ls (glibc compatibility). */
                if (*fmt == 'C') {
                    wint_t wc = va_arg(ap, wint_t);
                    char mb[MB_LEN_MAX];
                    mbstate_t st;
                    size_t r;
                    int k;
                    memset(&st, 0, sizeof(st));
                    r = wcrtomb(mb, (wchar_t)wc, &st);
                    if (r == (size_t)-1) {
                        mb[0] = '?';
                        r = 1;
                    }
                    if (!(flags & 1))
                        for (k = (int)r; k < width; k++)
                            __ml_emit(&o, ' ');
                    __ml_emitn(&o, mb, r);
                    if (flags & 1)
                        for (k = (int)r; k < width; k++)
                            __ml_emit(&o, ' ');
                } else {
                    const wchar_t *wstr = va_arg(ap, const wchar_t *);
                    size_t wlen = 0, blen = 0, wi;
                    int k, pad;
                    mbstate_t st;
                    char *mb;
                    if (!wstr) wstr = L"(null)";
                    memset(&st, 0, sizeof(st));
                    while (wstr[wlen]) wlen++;
                    mb = malloc(wlen * MB_LEN_MAX + 1);
                    if (mb) {
                        for (wi = 0; wi < wlen; wi++) {
                            char tmp[MB_LEN_MAX];
                            size_t r = wcrtomb(tmp, wstr[wi], &st);
                            size_t t;
                            if (r == (size_t)-1) {
                                tmp[0] = '?';
                                r = 1;
                                memset(&st, 0, sizeof(st));
                            }
                            if (prec >= 0 && blen + r > (size_t)prec)
                                break;
                            for (t = 0; t < r; t++) mb[blen++] = tmp[t];
                        }
                        pad = width - (int)(wi < wlen ? wi : wlen);
                        if (pad < 0) pad = 0;
                        if (!(flags & 1))
                            for (k = 0; k < pad; k++)
                                __ml_emit(&o, ' ');
                        __ml_emitn(&o, mb, blen);
                        if (flags & 1)
                            for (k = 0; k < pad; k++)
                                __ml_emit(&o, ' ');
                        free(mb);
                    }
                }
                break;
            }
            case '%':
                __ml_emit(&o, '%');
                break;
            default:
                /* Unknown specifier: echo literally (never drop input). */
                __ml_emit(&o, '%');
                if (*fmt) __ml_emit(&o, *fmt);
                break;
            }
            if (*fmt) fmt++;
        }
    }
    if (o.cap > 0) o.buf[o.len < o.cap ? o.len : o.cap - 1] = '\0';
    if (o.len > (size_t)0x7fffffff) return -1;
    return (int)o.len;
}

int snprintf(char *s, size_t n, const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(s, n, fmt, ap);
    va_end(ap);
    return r;
}

int sprintf(char *s, const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    /* vsnprintf has no bound here, like the standard sprintf: the
     * caller must size the buffer (documented). */
    r = vsnprintf(s, (size_t)-1, fmt, ap);
    va_end(ap);
    return r;
}

int vasprintf(char **sp, const char *fmt, va_list ap) {
    va_list aq;
    int n;
    char *p;
    if (!sp) return -1;
    *sp = 0;
    va_copy(aq, ap);
    n = vsnprintf(0, 0, fmt, aq);
    va_end(aq);
    if (n < 0) return -1;
    p = malloc((size_t)n + 1);
    if (!p) return -1;
    if (vsnprintf(p, (size_t)n + 1, fmt, ap) < 0) {
        free(p);
        return -1;
    }
    *sp = p;
    return n;
}

int asprintf(char **sp, const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vasprintf(sp, fmt, ap);
    va_end(ap);
    return r;
}

int vdprintf(int fd, const char *fmt, va_list ap) {
    char buf[1024];
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    long off = 0;
    if (n < 0) return n;
    if (n > (int)sizeof(buf) - 1) n = sizeof(buf) - 1;
    while (off < n) {
        long w = write(fd, buf + off, (size_t)(n - off));
        if (w <= 0) return -1;
        off += w;
    }
    return n;
}

int dprintf(int fd, const char *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vdprintf(fd, fmt, ap);
    va_end(ap);
    return r;
}

#endif /* LIBC_STDIO_VSNPRINTF_H */
