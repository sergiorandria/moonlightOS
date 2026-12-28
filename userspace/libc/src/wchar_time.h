/*
 * wchar_time.h - wcsftime via the narrow time engine.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_TIME_H
#define LIBC_WCHAR_TIME_H

/* ---- wcsftime via the narrow engine ---- */

size_t wcsftime(wchar_t *s, size_t n, const wchar_t *fmt,
                const struct tm *tm) {
    /* Narrow the format (ASCII directives), run strftime, widen back. */
    char nfmt[256];
    char out[512];
    size_t r, i = 0, wi = 0;
    mbstate_t st;
    if (!s || !fmt || !tm || n == 0) return 0;
    while (fmt[i] && i < sizeof(nfmt) - 1) {
        if (fmt[i] >= 0x80) {
            char tmp[MB_LEN_MAX];
            size_t k, q;
            memset(&st, 0, sizeof(st));
            q = wcrtomb(tmp, fmt[i], &st);
            if (q == (size_t)-1 || i + q >= sizeof(nfmt) - 1) return 0;
            for (k = 0; k < q; k++) nfmt[i++] = tmp[k];
            continue;
        }
        nfmt[i] = (char)fmt[i];
        i++;
    }
    nfmt[i] = '\0';
    r = strftime(out, sizeof(out), nfmt, tm);
    if (r == 0) return 0;
    memset(&st, 0, sizeof(st));
    {
        const char *p = out;
        while (*p && wi + 1 < n) {
            wchar_t wc;
            size_t q = mbrtowc(&wc, p, MB_LEN_MAX, &st);
            if (q == (size_t)-1 || q == (size_t)-2 || q == 0) break;
            s[wi++] = wc;
            p += q;
        }
        s[wi] = 0;
    }
    return wi;
}


#endif /* LIBC_WCHAR_TIME_H */
