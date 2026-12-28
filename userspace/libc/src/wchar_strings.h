/*
 * wchar_strings.h - wide string and wide memory operations.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_STRINGS_H
#define LIBC_WCHAR_STRINGS_H

/* ---- wide strings ---- */

size_t wcslen(const wchar_t *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

size_t wcsnlen(const wchar_t *s, size_t n) {
    size_t i = 0;
    while (i < n && s[i]) i++;
    return i;
}

wchar_t *wcscpy(wchar_t *d, const wchar_t *s) {
    wchar_t *r = d;
    while ((*d++ = *s++)) {}
    return r;
}

wchar_t *wcsncpy(wchar_t *d, const wchar_t *s, size_t n) {
    size_t i = 0;
    while (i < n && s[i]) {
        d[i] = s[i];
        i++;
    }
    while (i < n) d[i++] = 0;
    return d;
}

wchar_t *wcscat(wchar_t *d, const wchar_t *s) {
    wchar_t *r = d;
    while (*d) d++;
    while ((*d++ = *s++)) {}
    return r;
}

wchar_t *wcsncat(wchar_t *d, const wchar_t *s, size_t n) {
    wchar_t *r = d;
    while (*d) d++;
    while (n-- && *s) *d++ = *s++;
    *d = 0;
    return r;
}

int wcscmp(const wchar_t *a, const wchar_t *b) {
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a < *b ? -1 : *a > *b ? 1 : 0;
}

int wcsncmp(const wchar_t *a, const wchar_t *b, size_t n) {
    while (n > 0 && *a && *a == *b) {
        a++;
        b++;
        n--;
    }
    if (n == 0) return 0;
    return *a < *b ? -1 : *a > *b ? 1 : 0;
}

int wcscoll(const wchar_t *a, const wchar_t *b) { return wcscmp(a, b); }

size_t wcsxfrm(wchar_t *d, const wchar_t *s, size_t n) {
    size_t sl = wcslen(s);
    if (n > 0) {
        size_t c = sl < n - 1 ? sl : n - 1;
        wmemcpy(d, s, c);
        d[c] = 0;
    }
    return sl;
}

wchar_t *wcschr(const wchar_t *s, wchar_t c) {
    while (*s) {
        if (*s == c) return (wchar_t *)s;
        s++;
    }
    return c == 0 ? (wchar_t *)s : 0;
}

wchar_t *wcsrchr(const wchar_t *s, wchar_t c) {
    const wchar_t *last = 0;
    while (*s) {
        if (*s == c) last = s;
        s++;
    }
    if (c == 0) return (wchar_t *)s;
    return (wchar_t *)last;
}

wchar_t *wcsstr(const wchar_t *h, const wchar_t *n) {
    size_t nl = wcslen(n);
    if (nl == 0) return (wchar_t *)h;
    while (*h) {
        if (*h == *n && wcsncmp(h, n, nl) == 0) return (wchar_t *)h;
        h++;
    }
    return 0;
}

wchar_t *wcspbrk(const wchar_t *s, const wchar_t *acc) {
    while (*s) {
        if (wcschr(acc, *s)) return (wchar_t *)s;
        s++;
    }
    return 0;
}

size_t wcsspn(const wchar_t *s, const wchar_t *acc) {
    size_t n = 0;
    while (s[n] && wcschr(acc, s[n])) n++;
    return n;
}

size_t wcscspn(const wchar_t *s, const wchar_t *rej) {
    size_t n = 0;
    while (s[n] && !wcschr(rej, s[n])) n++;
    return n;
}

wchar_t *wcstok(wchar_t *s, const wchar_t *delim, wchar_t **save) {
    wchar_t *p;
    if (s) *save = s;
    if (!*save) return 0;
    p = *save + wcsspn(*save, delim);
    if (*p == 0) {
        *save = 0;
        return 0;
    }
    s = p;
    p += wcscspn(p, delim);
    if (*p == 0) {
        *save = 0;
    } else {
        *p = 0;
        *save = p + 1;
    }
    return s;
}

wchar_t *wcsdup(const wchar_t *s) {
    size_t n = wcslen(s) + 1;
    wchar_t *p = malloc(n * sizeof(wchar_t));
    if (p) wmemcpy(p, s, n);
    return p;
}

wchar_t *wmemcpy(wchar_t *d, const wchar_t *s, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) d[i] = s[i];
    return d;
}

wchar_t *wmemmove(wchar_t *d, const wchar_t *s, size_t n) {
    if (d == s || n == 0) return d;
    if (d < s) {
        size_t i;
        for (i = 0; i < n; i++) d[i] = s[i];
    } else {
        while (n--) d[n] = s[n];
    }
    return d;
}

wchar_t *wmemset(wchar_t *s, wchar_t c, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) s[i] = c;
    return s;
}

int wmemcmp(const wchar_t *a, const wchar_t *b, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}

wchar_t *wmemchr(const wchar_t *s, wchar_t c, size_t n) {
    size_t i;
    for (i = 0; i < n; i++)
        if (s[i] == c) return (wchar_t *)(s + i);
    return 0;
}


#endif /* LIBC_WCHAR_STRINGS_H */
