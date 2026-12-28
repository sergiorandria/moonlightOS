/*
 * stdlib_strtod.h - floating-point parsing, abs/div and bsearch.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_STRTOD_H
#define LIBC_STDLIB_STRTOD_H

/* ---- strtod (decimal + inf/nan, ERANGE on overflow) ---- */

double strtod(const char *s, char **end) {
    static const double ml_pow10[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,
                                      1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                                      1e12, 1e13, 1e14, 1e15, 1e16, 1e17,
                                      1e18, 1e19, 1e20, 1e21, 1e22};
    const char *p = s;
    double v = 0.0;
    long long dec_exp = 0;
    int neg = 0, ndig = 0, any_nz = 0, expsign = 1;
    long long e = 0;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '-') {
        neg = 1;
        p++;
    } else if (*p == '+') {
        p++;
    }
    if ((p[0] == 'i' || p[0] == 'I') &&
        (p[1] == 'n' || p[1] == 'N') && (p[2] == 'f' || p[2] == 'F')) {
        p += 3;
        if ((p[0] == 'i' || p[0] == 'I') &&
            (p[1] == 'n' || p[1] == 'N') &&
            (p[2] == 'i' || p[2] == 'I') &&
            (p[3] == 't' || p[3] == 'T') &&
            (p[4] == 'y' || p[4] == 'Y'))
            p += 5;
        if (end) *end = (char *)p;
        return neg ? -HUGE_VAL : HUGE_VAL;
    }
    if ((p[0] == 'n' || p[0] == 'N') &&
        (p[1] == 'a' || p[1] == 'A') && (p[2] == 'n' || p[2] == 'N')) {
        p += 3;
        if (*p == '(') {
            /* nan(sequence): skip to the closing paren. */
            p++;
            while (*p && *p != ')') p++;
            if (*p == ')') p++;
        }
        if (end) *end = (char *)p;
        return NAN;
    }
    while (isdigit((unsigned char)*p)) {
        /* Keep 19 significant digits exactly; fold the rest into dec_exp
         * (a double holds ~15-17, so no precision is lost). */
        if (*p != '0') any_nz = 1;
        if (ndig < 19) {
            v = v * 10.0 + (*p - '0');
            ndig++;
        } else {
            dec_exp++;
        }
        p++;
    }
    if (*p == '.') {
        p++;
        while (isdigit((unsigned char)*p)) {
            if (*p != '0') any_nz = 1;
            if (ndig < 19) {
                v = v * 10.0 + (*p - '0');
                ndig++;
                dec_exp--;
            }
            /* extra digits past 19 vanish below double precision */
            p++;
        }
    }
    if (ndig == 0) {
        if (end) *end = (char *)s;
        return 0.0;
    }
    if (*p == 'e' || *p == 'E') {
        const char *q = p + 1;
        expsign = 1;
        if (*q == '-') {
            expsign = -1;
            q++;
        } else if (*q == '+') {
            q++;
        }
        if (isdigit((unsigned char)*q)) {
            p = q;
            e = 0;
            while (isdigit((unsigned char)*p)) {
                if (e < 1000000) e = e * 10 + (*p - '0');
                p++;
            }
            dec_exp += expsign * e;
        }
    }
    /* Scale by 10^dec_exp in 1e22-sized exact steps (22 < 2^53/10). */
    while (dec_exp >= 22) {
        v *= 1e22;
        dec_exp -= 22;
    }
    while (dec_exp <= -22) {
        v *= 1e-22;
        dec_exp += 22;
    }
    if (dec_exp > 0) v *= ml_pow10[dec_exp];
    else if (dec_exp < 0) v /= ml_pow10[-dec_exp];
    if (end) *end = (char *)p;
    if (v == HUGE_VAL || v == -HUGE_VAL) {
        errno = ERANGE;
        return neg ? -HUGE_VAL : HUGE_VAL;
    }
    /* Subnormal result (or flush to zero) reports ERANGE too; an all-zero
     * input is exact and does not. */
    if (any_nz && (v == 0.0 || (v < DBL_MIN && v > -DBL_MIN))) {
        errno = ERANGE;
    }
    return neg ? -v : v;
}

float strtof(const char *s, char **end) { return (float)strtod(s, end); }

long double strtold(const char *s, char **end) {
    /* No extended precision on this target: long double is double. */
    return (long double)strtod(s, end);
}

int abs(int x) { return x < 0 ? -x : x; }

long labs(long x) { return x < 0 ? -x : x; }

long long llabs(long long x) { return x < 0 ? -x : x; }

div_t div(int n, int d) {
    div_t r;
    r.quot = n / d;
    r.rem = n % d;
    return r;
}

ldiv_t ldiv(long n, long d) {
    ldiv_t r;
    r.quot = n / d;
    r.rem = n % d;
    return r;
}

lldiv_t lldiv(long long n, long long d) {
    lldiv_t r;
    r.quot = n / d;
    r.rem = n % d;
    return r;
}

void *bsearch(const void *key, const void *base, size_t n, size_t sz,
              int (*cmp)(const void *, const void *)) {
    const unsigned char *b = base;
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = cmp(key, b + mid * sz);
        if (c == 0) return (void *)(b + mid * sz);
        if (c < 0) hi = mid;
        else lo = mid + 1;
    }
    return 0;
}


#endif /* LIBC_STDLIB_STRTOD_H */
