/*
 * string_copy.h - bounded copy, wipe, collation and dup helpers.
 *
 * Verbatim split from string.c; included only by string.c in the
 * libc single-TU build. Not standalone: shares no mutable state,
 * only the declarations from string.h and stdlib.h.
 */
#ifndef LIBC_STRING_COPY_H
#define LIBC_STRING_COPY_H

size_t strlcpy(char *d, const char *s, size_t n) {
    size_t sl = strlen(s);
    if (n > 0) {
        size_t c = sl < n - 1 ? sl : n - 1;
        memcpy(d, s, c);
        d[c] = '\0';
    }
    return sl;
}

size_t strlcat(char *d, const char *s, size_t n) {
    size_t dl = strnlen(d, n), sl = strlen(s);
    if (dl == n) return n + sl;
    strlcpy(d + dl, s, n - dl);
    return dl + sl;
}

void explicit_bzero(void *s, size_t n) {
    /* Volatile so the wipe is never optimized away (key material). */
    volatile unsigned char *p = s;
    while (n--) *p++ = 0;
}

int strcoll(const char *a, const char *b) { return strcmp(a, b); }

size_t strxfrm(char *d, const char *s, size_t n) {
    size_t sl = strlen(s);
    if (n > 0) strlcpy(d, s, n);
    return sl;
}

char *strndup(const char *s, size_t n) {
    size_t l = strnlen(s, n);
    char *p = malloc(l + 1);
    if (p) {
        memcpy(p, s, l);
        p[l] = '\0';
    }
    return p;
}

#endif /* LIBC_STRING_COPY_H */
