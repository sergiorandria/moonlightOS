/*
 * math_basic.h - copysign, min/max, fma and nextafter.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_BASIC_H
#define LIBC_MATH_BASIC_H

/* ---- basic ---- */

double fabs(double x) { return ml_u2d(ml_d2u(x) & ~0x8000000000000000ull); }

float fabsf(float x) { return ml_u2f(ml_f2u(x) & ~0x80000000u); }

double copysign(double x, double y) {
    return ml_u2d((ml_d2u(x) & ~0x8000000000000000ull) |
                  (ml_d2u(y) & 0x8000000000000000ull));
}

float copysignf(float x, float y) {
    return ml_u2f((ml_f2u(x) & ~0x80000000u) | (ml_f2u(y) & 0x80000000u));
}

double fmax(double x, double y) {
    if (__ml_isnan(x)) return y;
    if (__ml_isnan(y)) return x;
    if (x == 0.0 && y == 0.0) return __ml_signbit(x) ? y : x;
    return x > y ? x : y;
}

float fmaxf(float x, float y) { return (float)fmax(x, y); }

double fmin(double x, double y) {
    if (__ml_isnan(x)) return y;
    if (__ml_isnan(y)) return x;
    if (x == 0.0 && y == 0.0) return __ml_signbit(x) ? x : y;
    return x < y ? x : y;
}

float fminf(float x, float y) { return (float)fmin(x, y); }

double fdim(double x, double y) {
    if (__ml_isnan(x) || __ml_isnan(y)) return NAN;
    return x > y ? x - y : 0.0;
}

float fdimf(float x, float y) { return (float)fdim(x, y); }

/* Dekker exact product + TwoSum: correctly rounded x*y+z. */
double fma(double x, double y, double z) {
    static const double ML_SPLIT = 134217729.0; /* 2^27+1 */
    double p, e1, e2, s, t, u1, u2, hi, lo;
    double c, xh, xl, yh, yl;
    if (__ml_isnan(x) || __ml_isnan(y) || __ml_isnan(z)) return NAN;
    if (!__ml_isfinite(x) || !__ml_isfinite(y)) {
        if ((x == 0.0 && !__ml_isfinite(y)) ||
            (y == 0.0 && !__ml_isfinite(x))) {
            errno = EDOM;
            return NAN;
        }
        if (__ml_isnan(z)) return NAN;
        return copysign(HUGE_VAL, x * y + z);
    }
    p = x * y;
    if (!__ml_isfinite(p)) return p + z;
    /* Veltkamp split of x and y. */
    c = ML_SPLIT * x;
    xh = c - (c - x);
    xl = x - xh;
    c = ML_SPLIT * y;
    yh = c - (c - y);
    yl = y - yh;
    e1 = p - xh * yh;
    e1 = e1 - xh * yl - xl * yh;
    e2 = xl * yl - e1; /* exact low word: p+e2 == x*y exactly */
    /* TwoSum(p+e2, z). */
    s = p + z;
    t = s - p;
    u1 = (p - (s - t)) + (z - t);
    u2 = e2 + u1;
    hi = s + u2;
    lo = u2 - (hi - s);
    (void)lo;
    return hi;
}

float fmaf(float x, float y, float z) {
    return (float)fma(x, y, z);
}

double nextafter(double x, double y) {
    uint64_t u;
    if (__ml_isnan(x) || __ml_isnan(y)) return NAN;
    if (x == y) return y;
    if (x == 0.0) {
        u = 1; /* smallest subnormal, signed toward y */
        if (y < 0.0) u |= 0x8000000000000000ull;
        return ml_u2d(u);
    }
    u = ml_d2u(x);
    if ((x < y) == (x > 0.0)) u++;
    else u--;
    return ml_u2d(u);
}

float nextafterf(float x, float y) {
    uint32_t u;
    if (__ml_isnanf(x) || __ml_isnanf(y)) return NAN;
    if (x == y) return y;
    if (x == 0.0f) {
        u = 1;
        if (y < 0.0f) u |= 0x80000000u;
        return ml_u2f(u);
    }
    u = ml_f2u(x);
    if ((x < y) == (x > 0.0f)) u++;
    else u--;
    return ml_u2f(u);
}


#endif /* LIBC_MATH_BASIC_H */
