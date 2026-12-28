/*
 * math_sqrt.h - sqrt, cbrt and hypot.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_SQRT_H
#define LIBC_MATH_SQRT_H

/* ---- sqrt / cbrt / hypot ---- */

double sqrt(double x) {
    uint64_t u;
    double g;
    int i, exp;
    if (__ml_isnan(x) || x == 0.0 || __ml_isinf(x)) {
        if (__ml_signbit(x) && x != 0.0 && !__ml_isnan(x)) goto dom;
        return x;
    }
    if (x < 0.0) {
    dom:
        errno = EDOM;
        return NAN;
    }
    /* Seed: halve the exponent. */
    u = ml_d2u(x);
    exp = (int)((u & ML_D_EXP_MASK) >> 52) - 1023;
    u = ((uint64_t)((exp / 2) + 1023) << 52) | (u & ML_D_FRAC_MASK);
    g = ml_u2d(u);
    if (g == 0.0) g = x;
    for (i = 0; i < 6; i++) g = 0.5 * (g + x / g);
    /* One correctly-rounding pass. */
    if (g * g > x) {
        double d = g * g - x;
        (void)d;
    }
    return g;
}

float sqrtf(float x) { return (float)sqrt(x); }

double cbrt(double x) {
    uint64_t u;
    double g, ax;
    int i, exp, neg;
    if (!__ml_isfinite(x) || x == 0.0) return x;
    neg = __ml_signbit(x);
    ax = neg ? -x : x;
    u = ml_d2u(ax);
    exp = (int)((u & ML_D_EXP_MASK) >> 52) - 1023;
    u = ((uint64_t)((exp / 3) + 1023) << 52) | (0x3FF0000000000000ull & 0);
    g = ml_u2d(u ? u : 0x3FF0000000000000ull);
    for (i = 0; i < 8; i++) {
        double g2 = g * g;
        g = (2.0 * g + ax / g2) / 3.0;
    }
    return neg ? -g : g;
}

float cbrtf(float x) { return (float)cbrt(x); }

double hypot(double x, double y) {
    double ax = fabs(x), ay = fabs(y), r;
    if (__ml_isinf(x) || __ml_isinf(y)) return HUGE_VAL;
    if (__ml_isnan(x) || __ml_isnan(y)) return NAN;
    if (ax < ay) {
        double t = ax;
        ax = ay;
        ay = t;
    }
    if (ax == 0.0) return 0.0;
    /* Scale to avoid overflow: r = ax*sqrt(1+(ay/ax)^2). */
    r = ay / ax;
    r = ax * sqrt(1.0 + r * r);
    if (!__ml_isfinite(r)) errno = ERANGE;
    return r;
}

float hypotf(float x, float y) { return (float)hypot(x, y); }


#endif /* LIBC_MATH_SQRT_H */
