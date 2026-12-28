/*
 * complex_exp.h - exponential, logarithm, square root and power functions.
 *
 * Verbatim split from complex.c; included only by complex.c in the
 * libc single-TU build. Not standalone: shares helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_COMPLEX_EXP_H
#define LIBC_COMPLEX_EXP_H

/* ---- exp / log / sqrt / pow ---- */

double complex cexp(double complex z) {
    double re = creal(z), im = cimag(z);
    double e = exp(re);
    return e * cos(im) + e * sin(im) * I;
}

float complex cexpf(float complex z) {
    float re = crealf(z), im = cimagf(z);
    float e = expf(re);
    return e * cosf(im) + e * sinf(im) * I;
}

long double complex cexpl(long double complex z) { return cexp(z); }

double complex clog(double complex z) {
    double re = creal(z), im = cimag(z);
    return log(ml_cabs_d(re, im)) + atan2(im, re) * I;
}

float complex clogf(float complex z) {
    float re = crealf(z), im = cimagf(z);
    return logf(hypotf(re, im)) + atan2f(im, re) * I;
}

long double complex clogl(long double complex z) { return clog(z); }

double complex csqrt(double complex z) {
    double re = creal(z), im = cimag(z);
    /* C99 G.5.5: sqrt(-0 + 0i) etc. preserve signed zero via atan2. */
    if (im == 0.0) {
        if (re >= 0.0) {
            double r = sqrt(re);
            return r + copysign(0.0, im) * I;
        }
        return copysign(0.0, im) + sqrt(-re) * I;
    }
    if (re == 0.0) {
        double r = sqrt(fabs(im) / 2.0);
        if (im > 0.0) return r + r * I;
        return r - r * I;
    }
    {
        double m = ml_cabs_d(re, im);
        double t = sqrt((m + fabs(re)) / 2.0);
        double u = im / (2.0 * t);
        if (re > 0.0) return t + u * I;
        if (im >= 0.0) return fabs(u) + t * I;
        return fabs(u) - t * I;
    }
}

float complex csqrtf(float complex z) {
    float re = crealf(z), im = cimagf(z);
    if (im == 0.0f) {
        if (re >= 0.0f) {
            float r = sqrtf(re);
            return r + copysignf(0.0f, im) * I;
        }
        return copysignf(0.0f, im) + sqrtf(-re) * I;
    }
    if (re == 0.0f) {
        float r = sqrtf(fabsf(im) / 2.0f);
        if (im > 0.0f) return r + r * I;
        return r - r * I;
    }
    {
        float m = hypotf(re, im);
        float t = sqrtf((m + fabsf(re)) / 2.0f);
        float u = im / (2.0f * t);
        if (re > 0.0f) return t + u * I;
        if (im >= 0.0f) return fabsf(u) + t * I;
        return fabsf(u) - t * I;
    }
}

long double complex csqrtl(long double complex z) { return csqrt(z); }

double complex cpow(double complex x, double complex y) {
    double xr = creal(x), xi = cimag(x);
    double yr = creal(y), yi = cimag(y);
    /* Integer-exponent fast path (exact, pole-free). */
    if (xi == 0.0 && yi == 0.0) return pow(xr, yr) + 0.0 * I;
    if (yi == 0.0 && yr == (double)(long long)yr && fabs(yr) < 128.0) {
        long long n = (long long)yr;
        int neg = n < 0;
        double complex acc = 1.0 + 0.0 * I;
        double complex base = x;
        unsigned long long k = neg ? (unsigned long long)(-n)
                                   : (unsigned long long)n;
        while (k) {
            if (k & 1ULL) acc *= base;
            base *= base;
            k >>= 1;
        }
        if (neg) acc = 1.0 / acc;
        return acc;
    }
    if (xr == 0.0 && xi == 0.0) {
        if (yr > 0.0 && yi == 0.0) return 0.0 + 0.0 * I;
        /* 0^0 = 1, poles/NaN propagate per Annex G. */
        if (yr == 0.0 && yi == 0.0) return 1.0 + 0.0 * I;
        return (NAN + NAN * I);
    }
    return cexp(y * clog(x));
}

float complex cpowf(float complex x, float complex y) {
    double complex xd = (double)crealf(x) + (double)cimagf(x) * I;
    double complex yd = (double)crealf(y) + (double)cimagf(y) * I;
    double complex r = cpow(xd, yd);
    return (float)creal(r) + (float)cimag(r) * I;
}

long double complex cpowl(long double complex x, long double complex y) {
    return cpow(x, y);
}

#endif /* LIBC_COMPLEX_EXP_H */
