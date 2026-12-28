/*
 * wchar_case.h - wide case-insensitive comparison.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_CASE_H
#define LIBC_WCHAR_CASE_H

/* ---- wide case-insensitive compare (Latin-1 aware, like towlower) ---- */

static wchar_t ml_wlow(wchar_t c) { return (wchar_t)towlower((wint_t)c); }

int wcscasecmp(const wchar_t *a, const wchar_t *b) {
    if (!a || !b) return (a == b) ? 0 : (a ? 1 : -1);
    while (*a && ml_wlow(*a) == ml_wlow(*b)) {
        a++;
        b++;
    }
    return (int)ml_wlow(*a) - (int)ml_wlow(*b);
}

int wcsncasecmp(const wchar_t *a, const wchar_t *b, size_t n) {
    size_t i;
    if (n == 0) return 0;
    if (!a || !b) return (a == b) ? 0 : (a ? 1 : -1);
    for (i = 0; i < n; i++) {
        if (!a[i] || ml_wlow(a[i]) != ml_wlow(b[i]))
            return (int)ml_wlow(a[i]) - (int)ml_wlow(b[i]);
        if (!b[i]) break;
    }
    return 0;
}


#endif /* LIBC_WCHAR_CASE_H */
