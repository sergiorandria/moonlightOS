/*
 * wchar_printf.h - wide printf formatting via the narrow engine.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_PRINTF_H
#define LIBC_WCHAR_PRINTF_H


/* Wide-format printf: translate the wide format to narrow, run the
 * tested narrow engine, then deliver bytes (files) or wide chars
 * (swprintf). Translation is byte-exact except for bare %c/%s, which
 * take wide args in wide printf and become %lc/%ls: %lc/%ls/%hs/%hhs
 * pass through untouched (narrow-string forms keep narrow semantics),
 * literal text is re-encoded to UTF-8. */
/* Worst case per wide char: 4 UTF-8 bytes, plus one 'l' inserted per
 * directive; cap = 5*wl + 16 covers everything with no regrowth. */
static int ml_wfmt_putc(char *nb, size_t *o, size_t cap, char c) {
    if (*o + 1 >= cap) return -1;
    nb[(*o)++] = c;
    return 0;
}

#define ML_WPUT(c) do { if (ml_wfmt_putc(nb, &o, cap, (c)) != 0) { \
    free(nb); return -1; } } while (0)

static int ml_wfmt_to_narrow(char **out, const wchar_t *fmt) {
    size_t wl = wcslen(fmt), i, o = 0, cap = wl * 5 + 16;
    char *nb = malloc(cap);
    if (!nb) return -1;
    for (i = 0; fmt[i]; i++) {
        wchar_t w = fmt[i];
        if (w != '%') {
            if (w < 0x80) {
                ML_WPUT( (char)w);
            } else {
                char tmp[MB_LEN_MAX];
                mbstate_t st;
                size_t r, k;
                memset(&st, 0, sizeof(st));
                r = wcrtomb(tmp, w, &st);
                if (r == (size_t)-1) {
                    free(nb);
                    errno = EILSEQ;
                    return -1;
                }
                for (k = 0; k < r; k++) ML_WPUT( tmp[k]);
            }
            continue;
        }
        /* Directive: copy flags/width/precision verbatim, then decide
         * the length row for c/s. */
        {
            size_t j = i + 1;
            ML_WPUT( '%');
            while (fmt[j] == '-' || fmt[j] == '+' || fmt[j] == ' ' ||
                   fmt[j] == '#' || fmt[j] == '0')
                ML_WPUT( (char)fmt[j++]);
            if (fmt[j] == '*') {
                ML_WPUT( '*');
                j++;
            } else {
                while (fmt[j] >= '0' && fmt[j] <= '9')
                    ML_WPUT( (char)fmt[j++]);
            }
            if (fmt[j] == '.') {
                ML_WPUT( '.');
                j++;
                if (fmt[j] == '*') {
                    ML_WPUT( '*');
                    j++;
                } else {
                    while (fmt[j] >= '0' && fmt[j] <= '9')
                        ML_WPUT( (char)fmt[j++]);
                }
            }
            /* Length row (copied, except bare c/s get an l). */
            {
                int has_len = 0;
                if (fmt[j] == 'h' || fmt[j] == 'l') {
                    has_len = 1;
                    ML_WPUT( (char)fmt[j]);
                    if ((fmt[j] == 'h' && fmt[j + 1] == 'h') ||
                        (fmt[j] == 'l' && fmt[j + 1] == 'l')) {
                        ML_WPUT( (char)fmt[j + 1]);
                        j += 2;
                    } else {
                        j++;
                    }
                } else if (fmt[j] == 'j' || fmt[j] == 'z' ||
                           fmt[j] == 't' || fmt[j] == 'L') {
                    has_len = 1;
                    ML_WPUT( (char)fmt[j++]);
                }
                if ((fmt[j] == 'c' || fmt[j] == 's') && !has_len)
                    ML_WPUT( 'l');
                if (fmt[j]) {
                    if (fmt[j] < 0x80) ML_WPUT(
                                                   (char)fmt[j++]);
                    else {
                        /* Non-ASCII spec: copy UTF-8 bytes through;
                         * the narrow engine echoes unknown specs. */
                        char tmp[MB_LEN_MAX];
                        mbstate_t st;
                        size_t r, m;
                        memset(&st, 0, sizeof(st));
                        r = wcrtomb(tmp, fmt[j++], &st);
                        if (r == (size_t)-1) r = 0;
                        for (m = 0; m < r; m++)
                            ML_WPUT( tmp[m]);
                    }
                }
            }
            i = j - 1;
        }
    }
    ML_WPUT( '\0');
    *out = nb;
    return 0;
}

int vfwprintf(FILE *f, const wchar_t *fmt, va_list ap) {
    /* Narrow engine has no FILE+vprintf entry: format to a bounded
     * stack buffer in chunks via vsnprintf-like streaming. Reuse the
     * public path: vasprintf (heap, exact size) then fwrite. */
    char *nfmt = 0, *out = 0;
    int n, wrote;
    if (!f || !fmt) return -1;
    if (ml_wfmt_to_narrow(&nfmt, fmt) != 0) return -1;
    n = vasprintf(&out, nfmt, ap);
    free(nfmt);
    if (n < 0) return -1;
    wrote = (int)fwrite(out, 1, (size_t)n, f);
    free(out);
    return wrote == n ? n : -1;
}

int fwprintf(FILE *f, const wchar_t *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfwprintf(f, fmt, ap);
    va_end(ap);
    return r;
}

int vwprintf(const wchar_t *fmt, va_list ap) {
    return vfwprintf(stdout, fmt, ap);
}

int wprintf(const wchar_t *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vwprintf(fmt, ap);
    va_end(ap);
    return r;
}

int vswprintf(wchar_t *s, size_t n, const wchar_t *fmt, va_list ap) {
    char *nfmt = 0, *out = 0;
    int nb;
    if (!fmt) return -1;
    if (ml_wfmt_to_narrow(&nfmt, fmt) != 0) return -1;
    nb = vasprintf(&out, nfmt, ap);
    free(nfmt);
    if (nb < 0) return -1;
    /* Convert UTF-8 bytes back to wide, honoring the cap (C95: n
     * counts the NUL; truncation still returns the would-be count). */
    {
        const char *p = out;
        mbstate_t st;
        int total = 0;
        memset(&st, 0, sizeof(st));
        while (*p) {
            wchar_t wc;
            size_t r = mbrtowc(&wc, p, MB_LEN_MAX, &st);
            if (r == (size_t)-1 || r == (size_t)-2) break;
            if (r == 0) break;
            if (s && (size_t)total + 1 < n) s[total] = wc;
            total++;
            p += r;
        }
        if (s && n > 0) s[total < (int)n ? total : (int)n - 1] = 0;
        free(out);
        return total;
    }
}

int swprintf(wchar_t *s, size_t n, const wchar_t *fmt, ...) {
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vswprintf(s, n, fmt, ap);
    va_end(ap);
    return r;
}


#endif /* LIBC_WCHAR_PRINTF_H */
