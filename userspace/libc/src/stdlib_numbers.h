/*
 * stdlib_numbers.h - integer parsing, conversions and div helpers.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_NUMBERS_H
#define LIBC_STDLIB_NUMBERS_H

/* ---- numbers ---- */

int atoi(const char *s) { return (int)strtol(s, 0, 10); }

long atol(const char *s) { return strtol(s, 0, 10); }

static int ml_isxdigit(int c) {
    return isxdigit(c);
}

/* Shared magnitude parser for strtol/strtoul. endptr follows the
 * no-conversion rule (original string); overflow clamps at `limit`
 * with ERANGE (the caller maps the clamp to its range). */
static unsigned long long ml_strtou(const char *s, char **end, int base,
                                    unsigned long long limit, int *negp) {
    const char *orig = s;
    unsigned long long acc = 0;
    int neg = 0, any = 0, overflow = 0;
    while (isspace((unsigned char)*s)) s++;
    if (*s == '-') {
        neg = 1;
        s++;
    } else if (*s == '+') {
        s++;
    }
    if (base == 0) {
        if (*s == '0' && (s[1] == 'x' || s[1] == 'X')) {
            /* Hex iff a hex digit follows; else plain "0" ("0x"
             * leaves end after the zero, like base 16). */
            if (ml_isxdigit(s[2])) {
                base = 16;
                s += 2;
            } else {
                base = 8;
            }
        } else if (*s == '0') {
            base = 8;
        } else {
            base = 10;
        }
    } else if (base < 2 || base > 36) {
        if (end) *end = (char *)orig;
        if (negp) *negp = neg;
        errno = EINVAL;
        return 0;
    } else if (base == 16 && *s == '0' && (s[1] == 'x' || s[1] == 'X')) {
        if (ml_isxdigit(s[2])) s += 2;
    }
    for (;; s++) {
        int d;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'z') d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'Z') d = *s - 'A' + 10;
        else break;
        if (d >= base) break;
        any = 1;
        if (!overflow) {
            if (acc > (limit - (unsigned long long)d) /
                          (unsigned long long)base) {
                overflow = 1;
            } else {
                acc = acc * (unsigned long long)base +
                      (unsigned long long)d;
            }
        }
    }
    if (!any) {
        if (end) *end = (char *)orig;
        if (negp) *negp = neg;
        return 0;
    }
    if (end) *end = (char *)s;
    if (negp) *negp = neg;
    if (overflow) {
        errno = ERANGE;
        return limit;
    }
    return acc;
}

long strtol(const char *s, char **end, int base) {
    /* Wide limit (LONG_MAX+1): exact LONG_MIN parses cleanly, anything
     * past it overflows in the helper with ERANGE already set. */
    int neg = 0;
    unsigned long long mag = ml_strtou(
        s, end, base, (unsigned long long)LONG_MAX + 1, &neg);
    if (neg) {
        if (mag == (unsigned long long)LONG_MAX + 1) return LONG_MIN;
        return -(long)mag;
    }
    if (mag > (unsigned long long)LONG_MAX) {
        errno = ERANGE; /* defensive: helper clamps first */
        return LONG_MAX;
    }
    return (long)mag;
}

unsigned long strtoul(const char *s, char **end, int base) {
    int neg = 0;
    unsigned long long mag =
        ml_strtou(s, end, base, ULONG_MAX, &neg);
    if (mag == ULONG_MAX && errno == ERANGE) return ULONG_MAX;
    /* Standard negation-then-wrap for a leading '-'. */
    if (neg) mag = 0u - mag;
    return (unsigned long)mag;
}

long long strtoll(const char *s, char **end, int base) {
    /* LP64: long is 64 bits, so strtol is already the full range. */
    return (long long)strtol(s, end, base);
}

unsigned long long strtoull(const char *s, char **end, int base) {
    return (unsigned long long)strtoul(s, end, base);
}

long long atoll(const char *s) { return strtoll(s, 0, 10); }

intmax_t strtoimax(const char *s, char **end, int base) {
    return (intmax_t)strtol(s, end, base);
}

uintmax_t strtoumax(const char *s, char **end, int base) {
    return (uintmax_t)strtoul(s, end, base);
}

intmax_t imaxabs(intmax_t x) { return x < 0 ? -x : x; }

imaxdiv_t imaxdiv(intmax_t n, intmax_t d) {
    imaxdiv_t r;
    r.quot = n / d;
    r.rem = n % d;
    return r;
}


#endif /* LIBC_STDLIB_NUMBERS_H */
