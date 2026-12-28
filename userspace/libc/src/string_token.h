/*
 * string_token.h - strtok, strchrnul and memmem.
 *
 * Verbatim split from string.c; included only by string.c in the
 * libc single-TU build. Not standalone: shares no mutable state,
 * only the declarations from string.h and stdlib.h.
 */
#ifndef LIBC_STRING_TOKEN_H
#define LIBC_STRING_TOKEN_H

char *strtok_r(char *s, const char *delim, char **save) {
    char *p;
    if (s) *save = s;
    if (!*save) return 0;
    /* skip leading delimiters */
    p = *save + strspn(*save, delim);
    if (*p == '\0') {
        *save = 0;
        return 0;
    }
    s = p;
    p += strcspn(p, delim);
    if (*p == '\0') {
        *save = 0;
    } else {
        *p = '\0';
        *save = p + 1;
    }
    return s;
}

extern void **__ml_tls_ptr(void);

char *strtok(char *s, const char *delim) {
    /* Per-thread scan state: the libc runs real threads, so a global save
     * pointer let two strtok users corrupt each other's tokenisation. */
    return strtok_r(s, delim, (char **)__ml_tls_ptr());
}

char *strchrnul(const char *s, int c) {
    while (*s && *s != (char)c) s++;
    return (char *)s;
}

void *memmem(const void *h, size_t hn, const void *n, size_t nl) {
    const unsigned char *hh = h, *nn = n;
    size_t i;
    if (nl == 0) return (void *)hh;
    if (hn < nl) return 0;
    for (i = 0; i + nl <= hn; i++)
        if (hh[i] == nn[0] && memcmp(hh + i, nn, nl) == 0)
            return (void *)(hh + i);
    return 0;
}

#endif /* LIBC_STRING_TOKEN_H */
