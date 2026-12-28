/*
 * stdlib_misc.h - getsubopt and l64a/a64l.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_MISC_H
#define LIBC_STDLIB_MISC_H

/* ---- getsubopt (comma-separated suboptions) ---- */

int getsubopt(char **optionp, char *const *tokens, char **valuep) {
    char *s, *v;
    int i;
    if (!optionp || !*optionp || !tokens || !valuep) {
        errno = EINVAL;
        return -1;
    }
    s = *optionp;
    /* Skip leading blanks/commas (robust against ",,"). */
    while (*s == ' ' || *s == '\t' || *s == ',') s++;
    if (!*s) {
        *optionp = s;
        *valuep = 0;
        return -1;
    }
    *optionp = s;
    /* Token ends at ',' or '='. */
    v = 0;
    {
        char *p = s;
        while (*p && *p != ',' && *p != '=') p++;
        if (*p == '=') {
            *p = '\0';
            v = p + 1;
            p = v;
            while (*p && *p != ',') p++;
        }
        if (*p == ',') {
            *p = '\0';
            *optionp = p + 1;
        } else {
            *optionp = p;
        }
    }
    *valuep = v;
    for (i = 0; tokens[i]; i++)
        if (strcmp(s, tokens[i]) == 0) return i;
    return -1;
}

/* ---- l64a/a64l (POSIX base-64 long conversion) ---- */

static const char ml_a64[] =
    "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

char *l64a(long v) {
    static char buf[7];
    unsigned long u = (unsigned long)v;
    int i = 0;
    if (v < 0) {
        errno = EINVAL;
        return 0;
    }
    if (u == 0) {
        buf[0] = '\0';
        return buf;
    }
    while (u && i < 6) {
        buf[i++] = ml_a64[u & 63];
        u >>= 6;
    }
    buf[i] = '\0';
    return buf;
}

long a64l(const char *s) {
    long v = 0;
    int shift = 0;
    if (!s) return 0;
    while (*s && shift < 32) {
        const char *p = strchr(ml_a64, *s);
        if (!p) break;
        v |= (long)(p - ml_a64) << shift;
        shift += 6;
        s++;
    }
    return v;
}


#endif /* LIBC_STDLIB_MISC_H */
