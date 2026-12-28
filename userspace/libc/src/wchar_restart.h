/*
 * wchar_restart.h - bounded restartable multibyte conversions.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_RESTART_H
#define LIBC_WCHAR_RESTART_H

/* ---- bounded restartable conversion ---- */

size_t mbsnrtowcs(wchar_t *dst, const char **src, size_t nmc, size_t n,
                  mbstate_t *ps) {
    static mbstate_t ml_internal;
    mbstate_t *st = ps ? ps : &ml_internal;
    const char *p;
    size_t count = 0;
    if (!src || !*src) {
        errno = EINVAL;
        return (size_t)-1;
    }
    p = *src;
    while (nmc > 0) {
        wchar_t wc;
        size_t avail = nmc < MB_LEN_MAX ? nmc : MB_LEN_MAX, r;
        if (dst && count >= n) break;
        r = mbrtowc(&wc, p, avail, st);
        if (r == (size_t)-1) return (size_t)-1;
        if (r == (size_t)-2) break; /* truncated tail: stop, keep *src */
        if (r == 0) {
            if (dst && count < n) dst[count] = 0;
            *src = 0;
            return count;
        }
        if (dst) dst[count] = wc;
        count++;
        p += r;
        nmc -= r;
    }
    *src = p;
    return count;
}

size_t wcsnrtombs(char *dst, const wchar_t **src, size_t nwc, size_t n,
                  mbstate_t *ps) {
    static mbstate_t ml_internal;
    mbstate_t *st = ps ? ps : &ml_internal;
    const wchar_t *p;
    size_t count = 0;
    char tmp[MB_LEN_MAX];
    if (!src || !*src) {
        errno = EINVAL;
        return (size_t)-1;
    }
    p = *src;
    while (nwc > 0 && *p) {
        size_t r = wcrtomb(tmp, *p, st), i;
        if (r == (size_t)-1) return (size_t)-1;
        if (dst && count + r > n) break;
        if (dst) {
            for (i = 0; i < r; i++) dst[count + i] = tmp[i];
        }
        count += r;
        p++;
        nwc--;
    }
    if (*p == 0) {
        if (dst && count < n) dst[count] = '\0';
        *src = 0;
    } else {
        *src = p;
    }
    return count;
}


#endif /* LIBC_WCHAR_RESTART_H */
