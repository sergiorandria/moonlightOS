/*
 * wchar_num.h - wide integer and floating-point parsing.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_NUM_H
#define LIBC_WCHAR_NUM_H

/* ---- wide number conversion: exact round trip through a narrow
 * buffer (wcs length is known, so sizing is exact, no truncation). ---- */

static char *ml_widen_to_narrow(const wchar_t *s) {
    size_t wl;
    char *nb;
    const wchar_t *p;
    mbstate_t st;
    if (!s) {
        errno = EINVAL;
        return 0;
    }
    wl = wcslen(s);
    nb = malloc(wl * MB_LEN_MAX + 1);
    p = s;
    memset(&st, 0, sizeof(st));
    if (!nb) {
        errno = ENOMEM;
        return 0;
    }
    if (wcsrtombs(nb, &p, wl * MB_LEN_MAX + 1, &st) == (size_t)-1) {
        free(nb);
        return 0; /* errno = EILSEQ from the codec */
    }
    return nb;
}

/* Wide offset matching narrow byte offset `off` in the conversion of `s`:
 * the number of leading wide chars whose UTF-8 form fits in `off` bytes. */
static size_t ml_narrow_off_to_wide(const wchar_t *s, size_t off) {
    size_t woff = 0, boff = 0;
    mbstate_t st;
    memset(&st, 0, sizeof(st));
    while (s[woff]) {
        char tmp[MB_LEN_MAX];
        size_t w = wcrtomb(tmp, s[woff], &st);
        if (w == (size_t)-1 || boff + w > off) break;
        boff += w;
        woff++;
    }
    return woff;
}

#define ML_WCS_NUM_BODY(narrow_fn, wtype)                                     \
    {                                                                        \
        char *nb, *nend = 0;                                                 \
        wtype v;                                                             \
        if (!s) {                                                            \
            if (end) *end = 0;                                               \
            return 0;                                                        \
        }                                                                    \
        nb = ml_widen_to_narrow(s);                                          \
        if (!nb) {                                                           \
            if (end) *end = (wchar_t *)s;                                    \
            return 0;                                                        \
        }                                                                    \
        v = narrow_fn(nb, &nend, base);                                      \
        if (end)                                                             \
            *end = (wchar_t *)(s +                                           \
                               ml_narrow_off_to_wide(                        \
                                   s, (size_t)(nend - nb)));                 \
        free(nb);                                                            \
        return v;                                                            \
    }

long wcstol(const wchar_t *s, wchar_t **end, int base) {
    ML_WCS_NUM_BODY(strtol, long)
}

unsigned long wcstoul(const wchar_t *s, wchar_t **end, int base) {
    ML_WCS_NUM_BODY(strtoul, unsigned long)
}

long long wcstoll(const wchar_t *s, wchar_t **end, int base) {
    char *nb, *nend = 0;
    long long v;
    if (!s) {
        if (end) *end = 0;
        return 0;
    }
    nb = ml_widen_to_narrow(s);
    if (!nb) {
        if (end) *end = (wchar_t *)s;
        return 0;
    }
    v = strtoll(nb, &nend, base);
    if (end)
        *end = (wchar_t *)(s + ml_narrow_off_to_wide(s, (size_t)(nend - nb)));
    free(nb);
    return v;
}

unsigned long long wcstoull(const wchar_t *s, wchar_t **end, int base) {
    char *nb, *nend = 0;
    unsigned long long v;
    if (!s) {
        if (end) *end = 0;
        return 0;
    }
    nb = ml_widen_to_narrow(s);
    if (!nb) {
        if (end) *end = (wchar_t *)s;
        return 0;
    }
    v = strtoull(nb, &nend, base);
    if (end)
        *end = (wchar_t *)(s + ml_narrow_off_to_wide(s, (size_t)(nend - nb)));
    free(nb);
    return v;
}

double wcstod(const wchar_t *s, wchar_t **end) {
    char *nb, *nend = 0;
    double v;
    if (!s) {
        if (end) *end = 0;
        return 0;
    }
    nb = ml_widen_to_narrow(s);
    if (!nb) {
        if (end) *end = (wchar_t *)s;
        return 0;
    }
    v = strtod(nb, &nend);
    if (end)
        *end = (wchar_t *)(s + ml_narrow_off_to_wide(s, (size_t)(nend - nb)));
    free(nb);
    return v;
}

float wcstof(const wchar_t *s, wchar_t **end) {
    return (float)wcstod(s, end);
}

long double wcstold(const wchar_t *s, wchar_t **end) {
    return (long double)wcstod(s, end);
}


#endif /* LIBC_WCHAR_NUM_H */
