/*
 * softfloat_compare.h - double comparisons and float-to-integer conversions.
 *
 * Verbatim split from softfloat.c; included only by softfloat.c in
 * the libc single-TU build. Not standalone: shares IEEE-754 pack and
 * unpack helpers defined in earlier unity headers.
 */
#ifndef LIBC_SOFTFLOAT_COMPARE_H
#define LIBC_SOFTFLOAT_COMPARE_H

/* Comparisons: 1 true / 0 false (NaN false, except !=). */
static int ml_d_cmp(uint64_t au, uint64_t bu) {
    /* Returns -1/0/1, or 2 if unordered. */
    if (ml_d_isnan(au) || ml_d_isnan(bu)) return 2;
    if (au == bu) return 0;
    {
        int sa = (int)(au >> 63), sb = (int)(bu >> 63);
        if (sa != sb) return sa ? -1 : 1;
        if ((au & 0x7FFFFFFFFFFFFFFFull) >
            (bu & 0x7FFFFFFFFFFFFFFFull))
            return sa ? -1 : 1;
        return sa ? 1 : -1;
    }
}

int __eqdf2(double a, double b) {
    uint64_t au = ((ml_du_t){.d = a}).u, bu = ((ml_du_t){.d = b}).u;
    if (ml_d_isnan(au) || ml_d_isnan(bu)) return 1; /* != semantics
                                                      for branch use */
    /* +0 == -0. */
    if ((au << 1) == 0 && (bu << 1) == 0) return 0;
    return au == bu ? 0 : 1;
}

int __nedf2(double a, double b) {
    return __eqdf2(a, b) ? 1 : 0;
}

int __gtdf2(double a, double b) {
    return ml_d_cmp(((ml_du_t){.d = a}).u,
                    ((ml_du_t){.d = b}).u) > 0;
}

int __gedf2(double a, double b) {
    int c = ml_d_cmp(((ml_du_t){.d = a}).u,
                     ((ml_du_t){.d = b}).u);
    return c >= 0 && c != 2;
}

int __ltdf2(double a, double b) {
    return ml_d_cmp(((ml_du_t){.d = a}).u,
                    ((ml_du_t){.d = b}).u) < 0;
}

int __ledf2(double a, double b) {
    int c = ml_d_cmp(((ml_du_t){.d = a}).u,
                     ((ml_du_t){.d = b}).u);
    return (c <= 0 && c != 2);
}

int __unorddf2(double a, double b) {
    return ml_d_cmp(((ml_du_t){.d = a}).u,
                    ((ml_du_t){.d = b}).u) == 2;
}

/* Conversions. */
int __fixdfsi(double a) {
    uint64_t u = ((ml_du_t){.d = a}).u;
    int sign = (int)(u >> 63), exp;
    uint64_t mant;
    ml_unpack_d(u, &sign, &exp, &mant);
    if (ml_d_isnan(u)) return 0;
    if (exp < 0) return 0;
    if (exp >= 31) return sign ? INT_MIN : INT_MAX;
    mant >>= 52 - exp;
    if (sign) {
        if (mant > 0x80000000ull) return INT_MIN;
        return -(int)mant;
    }
    return (int)mant;
}

long __fixdfdi(double a) {
    uint64_t u = ((ml_du_t){.d = a}).u;
    int sign = (int)(u >> 63), exp;
    uint64_t mant;
    ml_unpack_d(u, &sign, &exp, &mant);
    if (ml_d_isnan(u)) return 0;
    if (exp < 0) return 0;
    if (exp >= 63) return sign ? LONG_MIN : LONG_MAX;
    mant >>= 52 - exp;
    if (sign) {
        if (mant > 0x8000000000000000ull) return LONG_MIN;
        return -(long)mant;
    }
    return (long)mant;
}

unsigned __fixunsdfsi(double a) {
    long v = __fixdfdi(a);
    if (v < 0) return 0;
    if ((unsigned long)v > UINT_MAX) return UINT_MAX;
    return (unsigned)v;
}

unsigned long __fixunsdfdi(double a) {
    uint64_t u = ((ml_du_t){.d = a}).u;
    int sign = (int)(u >> 63), exp;
    uint64_t mant;
    ml_unpack_d(u, &sign, &exp, &mant);
    if (sign || ml_d_isnan(u) || exp < 0) return 0;
    if (exp >= 64) return ULONG_MAX;
    return mant >> (52 - exp);
}

#endif /* LIBC_SOFTFLOAT_COMPARE_H */
