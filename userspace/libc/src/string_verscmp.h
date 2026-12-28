/*
 * string_verscmp.h - GNU/BSD version compare and caseless search.
 *
 * Verbatim split from string.c; included only by string.c in the
 * libc single-TU build. Not standalone: shares no mutable state,
 * only the declarations from string.h and stdlib.h.
 */
#ifndef LIBC_STRING_VERSCMP_H
#define LIBC_STRING_VERSCMP_H

static int ml_todigit(int c) {
    return c >= '0' && c <= '9' ? c - '0' : -1;
}

/* strverscmp: numeric runs compare by magnitude (leading zeros make
 * the longer run larger only past the zero prefix, glibc rules). */
int strverscmp(const char *a, const char *b) {
    while (*a && *b) {
        int da = ml_todigit(*a) >= 0, db = ml_todigit(*b) >= 0;
        if (da && db) {
            /* Skip leading zeros on both sides. */
            while (*a == '0') a++;
            while (*b == '0') b++;
            {
                const char *pa = a, *pb = b;
                size_t na = 0, nb = 0;
                while (ml_todigit(*pa) >= 0) {
                    pa++;
                    na++;
                }
                while (ml_todigit(*pb) >= 0) {
                    pb++;
                    nb++;
                }
                if (na != nb) return na < nb ? -1 : 1;
                while (na > 0) {
                    if (*a != *b)
                        return (unsigned char)*a < (unsigned char)*b
                                   ? -1
                                   : 1;
                    a++;
                    b++;
                    na--;
                }
            }
        } else {
            if (*a != *b)
                return (unsigned char)*a < (unsigned char)*b ? -1 : 1;
            a++;
            b++;
        }
    }
    if (*a) return 1;
    if (*b) return -1;
    return 0;
}

char *strcasestr(const char *h, const char *n) {
    size_t nl;
    if (!h || !n) return 0;
    nl = strlen(n);
    if (nl == 0) return (char *)h;
    while (*h) {
        size_t i;
        for (i = 0; i < nl; i++) {
            int hc = (unsigned char)h[i], nc = (unsigned char)n[i];
            if (hc >= 'A' && hc <= 'Z') hc += 32;
            if (nc >= 'A' && nc <= 'Z') nc += 32;
            if (hc != nc) break;
        }
        if (i == nl) return (char *)h;
        h++;
    }
    return 0;
}

#endif /* LIBC_STRING_VERSCMP_H */
