/*
 * math_gamma_ext.h - lgamma_r, gamma and BSD compatibility wrappers.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_GAMMA_EXT_H
#define LIBC_MATH_GAMMA_EXT_H

/* ---- lgamma_r / gamma / signgam ---- */

int signgam = 0;

double lgamma_r(double x, int *sign) {
    double v = lgamma(x);
    int s = 1;
    if (!__ml_isnan(x) && __ml_isfinite(x) && x < 0.0 &&
        x != rint(x)) {
        /* Gamma negative iff floor(-x) is odd. */
        double f = floor(-x);
        if (((long long)f & 1LL) != 0) s = -1;
    }
    if (sign) *sign = s;
    signgam = s;
    return v;
}

float lgammaf_r(float x, int *sign) {
    int s = 1;
    float v = lgammaf(x);
    if (!__ml_isnanf(x) && __ml_isfinitef(x) && x < 0.0f &&
        x != rintf(x)) {
        double f = floor(-(double)x);
        if (((long long)f & 1LL) != 0) s = -1;
    }
    if (sign) *sign = s;
    signgam = s;
    return v;
}

double gamma(double x) {
    int s = 1;
    double v = lgamma_r(x, &s);
    if (!__ml_isfinite(v)) return v;
    return s > 0 ? exp(v) : -exp(v);
}

/* ---- exp10 / pow10 ---- */

double exp10(double x) { return exp(x * M_LN10); }

float exp10f(float x) { return expf(x * (float)M_LN10); }

double pow10(double x) { return exp10(x); }

/* ---- scalb / drem (BSD) ---- */

double scalb(double x, double n) { return scalbn(x, (int)n); }

float scalbf(float x, float n) { return scalbnf(x, (int)n); }

double drem(double x, double y) { return remainder(x, y); }

float dremf(float x, float y) { return remainderf(x, y); }


#endif /* LIBC_MATH_GAMMA_EXT_H */
