/*
 * string_search.h - memchr, length and search primitives.
 *
 * Verbatim split from string.c; included only by string.c in the
 * libc single-TU build. Not standalone: shares no mutable state,
 * only the declarations from string.h and stdlib.h.
 */
#ifndef LIBC_STRING_SEARCH_H
#define LIBC_STRING_SEARCH_H

void *memchr(const void *s, int c, size_t n) {
    const unsigned char *p = s;
    while (n--) {
        if (*p == (unsigned char)c) return (void *)p;
        p++;
    }
    return 0;
}

size_t strnlen(const char *s, size_t max) {
    size_t n = 0;
    while (n < max && s[n]) n++;
    return n;
}

char *strcpy(char *d, const char *s) {
    char *r = d;
    while ((*d++ = *s++)) {}
    return r;
}

char *strcat(char *d, const char *s) {
    char *r = d;
    while (*d) d++;
    while ((*d++ = *s++)) {}
    return r;
}

char *strncat(char *d, const char *s, size_t n) {
    char *r = d;
    while (*d) d++;
    while (n-- && *s) *d++ = *s++;
    *d = '\0';
    return r;
}

char *strchr(const char *s, int c) {
    while (*s) {
        if (*s == (char)c) return (char *)s;
        s++;
    }
    return c == 0 ? (char *)s : 0;
}

char *strrchr(const char *s, int c) {
    const char *last = 0;
    while (*s) {
        if (*s == (char)c) last = s;
        s++;
    }
    if (c == 0) return (char *)s;
    return (char *)last;
}

char *strstr(const char *h, const char *n) {
    size_t nl = strlen(n);
    if (nl == 0) return (char *)h;
    while (*h) {
        if (*h == *n && strncmp(h, n, nl) == 0) return (char *)h;
        h++;
    }
    return 0;
}

char *strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

size_t strspn(const char *s, const char *acc) {
    size_t n = 0;
    while (s[n] && strchr(acc, s[n])) n++;
    return n;
}

size_t strcspn(const char *s, const char *rej) {
    size_t n = 0;
    while (s[n] && !strchr(rej, s[n])) n++;
    return n;
}

char *strpbrk(const char *s, const char *acc) {
    while (*s) {
        if (strchr(acc, *s)) return (char *)s;
        s++;
    }
    return 0;
}

#endif /* LIBC_STRING_SEARCH_H */
