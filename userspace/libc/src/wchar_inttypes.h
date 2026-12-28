/*
 * wchar_inttypes.h - inttypes.h wide max-width converters.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_INTTYPES_H
#define LIBC_WCHAR_INTTYPES_H

/* ---- inttypes.h wide converters (exact, via the narrow core) ---- */

intmax_t wcstoimax(const wchar_t *s, wchar_t **end, int base) {
    char *nb, *nend = 0;
    intmax_t v;
    if (!s) {
        if (end) *end = 0;
        return 0;
    }
    nb = ml_widen_to_narrow(s);
    if (!nb) {
        if (end) *end = (wchar_t *)s;
        return 0;
    }
    v = strtoimax(nb, &nend, base);
    if (end)
        *end = (wchar_t *)(s + ml_narrow_off_to_wide(s, (size_t)(nend - nb)));
    free(nb);
    return v;
}

uintmax_t wcstoumax(const wchar_t *s, wchar_t **end, int base) {
    char *nb, *nend = 0;
    uintmax_t v;
    if (!s) {
        if (end) *end = 0;
        return 0;
    }
    nb = ml_widen_to_narrow(s);
    if (!nb) {
        if (end) *end = (wchar_t *)s;
        return 0;
    }
    v = strtoumax(nb, &nend, base);
    if (end)
        *end = (wchar_t *)(s + ml_narrow_off_to_wide(s, (size_t)(nend - nb)));
    free(nb);
    return v;
}


#endif /* LIBC_WCHAR_INTTYPES_H */
