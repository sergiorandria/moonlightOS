/*
 * math_special.h - erf, erfc, lgamma and tgamma.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_SPECIAL_H
#define LIBC_MATH_SPECIAL_H

/* ---- erf / erfc / lgamma / tgamma ---- */

double erf(double x) {
    /* Abramowitz-Stegun 7.1.26 (|eps| <= 1.5e-7). */
    static const double a1 = 0.254829592, a2 = -0.284496736,
                        a3 = 1.421413741, a4 = -1.453152027, a5 = 1.061405429,
                        p = 0.3275911;
    double ax = fabs(x), t, y;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return copysign(1.0, x);
    t = 1.0 / (1.0 + p * ax);
    y = 1.0 - (((((a5 * t + a4) * t) + a3) * t + a2) * t + a1) * t *
                    exp(-ax * ax);
    return copysign(y, x);
}

float erff(float x) { return (float)erf(x); }

double erfc(double x) {
    static const double a1 = 0.254829592, a2 = -0.284496736,
                        a3 = 1.421413741, a4 = -1.453152027, a5 = 1.061405429,
                        p = 0.3275911;
    double ax, t, y;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return x > 0.0 ? 0.0 : 2.0;
    if (x >= 6.0) return 0.0; /* underflows the fit: true value < 3e-17 */
    if (x <= -6.0) return 2.0;
    ax = fabs(x);
    t = 1.0 / (1.0 + p * ax);
    y = (((((a5 * t + a4) * t) + a3) * t + a2) * t + a1) * t * exp(-ax * ax);
    return x >= 0.0 ? y : 2.0 - y;
}

float erfcf(float x) { return (float)erfc(x); }

/* Lanczos g=7, n=9 (Godfrey coefficients). */
static double ml_lanczos(double z) {
    static const double c[9] = {
        0.99999999999980993, 676.5203681218851, -1259.1392167224028,
        771.32342877765313, -176.61502916214059, 12.507343278686905,
        -0.13857109526572012, 9.9843695780195716e-6, 1.5056327351493116e-7};
    double a = c[0];
    int i;
    if (z < 0.5) {
        /* Reflection: Gamma(z)*Gamma(1-z) = pi/sin(pi*z). */
        return M_PI / (sin(M_PI * z) * ml_lanczos(1.0 - z));
    }
    z -= 1.0;
    for (i = 1; i < 9; i++) a += c[i] / (z + (double)i);
    {
        double t = z + 7.5;
        return 2.5066282746310005 * pow(t, z + 0.5) * exp(-t) * a;
    }
}

double lgamma(double x) {
    double ax;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return HUGE_VAL;
    if (x <= 0.0 && x == rint(x)) {
        errno = EDOM; /* pole at 0 and negative integers */
        return HUGE_VAL;
    }
    ax = fabs(ml_lanczos(x));
    return log(ax);
}

float lgammaf(float x) { return (float)lgamma(x); }

double tgamma(double x) {
    double r, fr;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return x > 0.0 ? HUGE_VAL : NAN;
    if (x == 0.0) {
        errno = EDOM;
        return copysign(HUGE_VAL, x);
    }
    if (x < 0.0) {
        fr = x - floor(x);
        if (fr == 0.0) {
            errno = EDOM; /* pole at negative integers */
            return HUGE_VAL;
        }
        /* Reflection through a positive argument (exact sign). */
        r = M_PI / (sin(M_PI * x) * exp(lgamma(1.0 - x)));
        if (!__ml_isfinite(r)) errno = ERANGE;
        return r;
    }
    r = ml_lanczos(x);
    if (!__ml_isfinite(r)) errno = ERANGE;
    return r;
}

float tgammaf(float x) { return (float)tgamma(x); }


#endif /* LIBC_MATH_SPECIAL_H */
