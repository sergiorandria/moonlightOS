/*
 * math_scale.h - frexp, ldexp, modf, scalbn and ilogb.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_SCALE_H
#define LIBC_MATH_SCALE_H

/* ---- frexp / ldexp / modf / scalbn / ilogb / logb (exact) ---- */

double frexp(double x, int *e) {
    uint64_t u = ml_d2u(x);
    int exp = (int)((u & ML_D_EXP_MASK) >> 52) - 1022;
    if (!__ml_isfinite(x) || x == 0.0) {
        if (e) *e = 0;
        return x;
    }
    if (((u & ML_D_EXP_MASK) >> 52) == 0) {
        /* Subnormal: scale up, then compensate. */
        double s = x * 4503599627370496.0; /* 2^52 */
        int ee = 0;
        double m = frexp(s, &ee);
        if (e) *e = ee - 52;
        return m;
    }
    u = (u & ~ML_D_EXP_MASK) | (1022ull << 52);
    if (e) *e = exp;
    return ml_u2d(u);
}

float frexpf(float x, int *e) {
    double m;
    int ee = 0;
    if (!__ml_isfinitef(x) || x == 0.0f) {
        if (e) *e = 0;
        return x;
    }
    m = frexp((double)x, &ee);
    if (e) *e = ee;
    return (float)m;
}

double ldexp(double x, int e) {
    uint64_t u;
    int E = 0, En;
    uint64_t sign;
    if (!__ml_isfinite(x) || x == 0.0) return x;
    (void)frexp(x, &E); /* x = m * 2^E, m in [0.5,1) */
    En = E + e;
    sign = ml_d2u(x) & 0x8000000000000000ull;
    if (En >= 1024) {
        errno = ERANGE;
        return copysign(HUGE_VAL, x);
    }
    if (En < -1074) {
        errno = ERANGE;
        return copysign(0.0, x);
    }
    if (En >= -1021) {
        u = ml_d2u(x);
        u = sign | ((uint64_t)(En + 1022) << 52) |
            (u & ML_D_FRAC_MASK); /* m already in [0.5,1): keep frac */
        /* Bit form of m has exponent field 1022 (0.1xxx binary, i.e.
         * 1.xxx x 2^-1); the result is 1.xxx x 2^(En-1), so the field
         * is En-1+1023 = En+1022. En >= -1021 keeps it >= 1 (normal;
         * En = -1022 with m < 1 is always subnormal, handled below). */
        return ml_u2d(u);
    }
    /* Subnormal result: x = M * 2^(En-53) with M the 53-bit mantissa
     * (leading 1 included); encode F = value * 2^1074 = M >> (53-s)
     * with round-to-nearest-even, s = En + 1074 in [0,52]. */
    {
        uint64_t M =
            0x0010000000000000ull | (ml_d2u(x) & ML_D_FRAC_MASK);
        int s = En + 1074, sh = 53 - s;
        uint64_t F = M >> sh;
        uint64_t rem = M & ((sh >= 64) ? ~0ull : ((sh == 0) ? 0 : ((1ull << sh) - 1ull)));
        uint64_t half = (sh == 0) ? 0 : (1ull << (sh - 1));
        if (sh > 0 && (rem > half || (rem == half && (F & 1)))) F++;
        if (F >= 0x0010000000000000ull) {
            /* Rounded up to the smallest normal (2^-1022). */
            return ml_u2d(sign | (1ull << 52));
        }
        if (F == 0) errno = ERANGE;
        return ml_u2d(sign | F);
    }
}

float ldexpf(float x, int e) { return (float)ldexp(x, e); }

double modf(double x, double *i) {
    double t = trunc(x);
    if (i) *i = t;
    if (!__ml_isfinite(x)) return 0.0;
    return copysign(x - t, x);
}

float modff(float x, float *i) {
    double ii = 0.0, f = modf(x, &ii);
    if (i) *i = (float)ii;
    return (float)f;
}

double scalbn(double x, int n) { return ldexp(x, n); }

float scalbnf(float x, int n) { return (float)ldexp(x, n); }

int ilogb(double x) {
    int e = 0;
    if (__ml_isnan(x)) return -2147483647 - 1;
    if (__ml_isinf(x)) return 2147483647;
    if (x == 0.0) return -2147483647 - 1;
    (void)frexp(fabs(x), &e);
    return e - 1;
}

int ilogbf(float x) { return ilogb(x); }

double logb(double x) {
    if (__ml_isnan(x)) return x;
    if (__ml_isinf(x)) return HUGE_VAL;
    if (x == 0.0) return -HUGE_VAL;
    return (double)ilogb(x);
}

float logbf(float x) { return (float)logb(x); }


#endif /* LIBC_MATH_SCALE_H */
