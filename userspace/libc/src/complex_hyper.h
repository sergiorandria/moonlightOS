/*
 * complex_hyper.h - hyperbolic and inverse hyperbolic functions.
 *
 * Verbatim split from complex.c; included only by complex.c in the
 * libc single-TU build. Not standalone: shares helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_COMPLEX_HYPER_H
#define LIBC_COMPLEX_HYPER_H

/* ---- hyperbolic ---- */

double complex csinh(double complex z) {
    double complex w = -1.0 * I * z;
    return csin(w) * I;
}

float complex csinhf(float complex z) {
    float complex w =
        (float)(-1.0) * I * z; /* -i*z in float precision */
    (void)w;
    {
        double complex zd =
            (double)crealf(z) + (double)cimagf(z) * I;
        double complex r = csinh(zd);
        return (float)creal(r) + (float)cimag(r) * I;
    }
}

long double complex csinhl(long double complex z) { return csinh(z); }

double complex ccosh(double complex z) {
    double re = creal(z), im = cimag(z);
    return cosh(re) * cos(im) + sinh(re) * sin(im) * I;
}

float complex ccoshf(float complex z) {
    float re = crealf(z), im = cimagf(z);
    return coshf(re) * cosf(im) + sinhf(re) * sinf(im) * I;
}

long double complex ccoshl(long double complex z) { return ccosh(z); }

double complex ctanh(double complex z) {
    double complex s = csinh(z), c = ccosh(z);
    if (cabs(c) == 0.0) return NAN + NAN * I;
    return s / c;
}

float complex ctanhf(float complex z) {
    double complex zd = (double)crealf(z) + (double)cimagf(z) * I;
    double complex r = ctanh(zd);
    return (float)creal(r) + (float)cimag(r) * I;
}

long double complex ctanhl(long double complex z) { return ctanh(z); }

/* Inverse hyperbolic via log/sqrt identities. */

double complex casinh(double complex z) {
    return clog(z + csqrt(z * z + 1.0));
}

float complex casinhf(float complex z) {
    double complex zd = (double)crealf(z) + (double)cimagf(z) * I;
    double complex r = casinh(zd);
    return (float)creal(r) + (float)cimag(r) * I;
}

long double complex casinhl(long double complex z) { return casinh(z); }

double complex cacosh(double complex z) {
    return clog(z + csqrt(z * z - 1.0));
}

float complex cacoshf(float complex z) {
    double complex zd = (double)crealf(z) + (double)cimagf(z) * I;
    double complex r = cacosh(zd);
    return (float)creal(r) + (float)cimag(r) * I;
}

long double complex cacoshl(long double complex z) { return cacosh(z); }

double complex catanh(double complex z) {
    return 0.5 * (clog(1.0 + z) - clog(1.0 - z));
}

float complex catanhf(float complex z) {
    double complex zd = (double)crealf(z) + (double)cimagf(z) * I;
    double complex r = catanh(zd);
    return (float)creal(r) + (float)cimag(r) * I;
}

long double complex catanhl(long double complex z) { return catanh(z); }

#endif /* LIBC_COMPLEX_HYPER_H */
