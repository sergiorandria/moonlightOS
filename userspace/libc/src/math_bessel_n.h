/*
 * math_bessel_n.h - Bessel Jn and Yn.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_BESSEL_N_H
#define LIBC_MATH_BESSEL_N_H

/* ---- Jn / Yn ---- */

double jn(int n, double x) {
    /* Miller backward recurrence (stable for all n, x > 0). */
    double *b;
    int N, k, nn = n < 0 ? -n : n;
    double norm, v;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return 0.0;
    if (x == 0.0) return nn == 0 ? 1.0 : 0.0;
    if (nn == 0) return j0(x);
    if (nn == 1) return x < 0.0 ? -j1(-x) : j1(x);
    {
        double ax = x < 0.0 ? -x : x;
        N = nn + (int)ax + 20;
        if (N < nn + 20) N = nn + 20;
        b = malloc(sizeof(double) * (size_t)(N + 3));
        if (!b) {
            errno = ENOMEM;
            return NAN;
        }
        b[N + 2] = 0.0;
        b[N + 1] = 1.0;
        for (k = N + 1; k >= 1; k--)
            b[k - 1] = (2.0 * k / ax) * b[k] - b[k + 1];
        norm = b[0];
        for (k = 2; k <= N; k += 2) norm += 2.0 * b[k];
        v = b[nn] / norm;
        free(b);
        if (x < 0.0 && (nn & 1)) v = -v;
        return v;
    }
}

float jnf(int n, float x) { return (float)jn(n, (double)x); }

double yn(int n, double x) {
    /* Upward recurrence is stable for Y; seed from Y0/Y1. */
    int nn = n < 0 ? -n : n;
    double y0v, y1v, yp, yc;
    int k;
    if (__ml_isnan(x) || x <= 0.0) {
        if (x == 0.0) return -HUGE_VAL;
        errno = EDOM;
        return NAN;
    }
    if (!__ml_isfinite(x)) return 0.0;
    if (nn == 0) return y0(x);
    if (nn == 1) return y1(x);
    y0v = y0(x);
    y1v = y1(x);
    yp = y0v;
    yc = y1v;
    for (k = 1; k < nn; k++) {
        double yn1 = (2.0 * k / x) * yc - yp;
        yp = yc;
        yc = yn1;
    }
    {
        double v = yc;
        if (n < 0 && (nn & 1)) v = -v;
        return v;
    }
}

float ynf(int n, float x) { return (float)yn(n, (double)x); }

#endif /* LIBC_MATH_BESSEL_N_H */
