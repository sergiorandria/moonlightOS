/*
 * complex_trig.h - trigonometric and inverse trigonometric functions.
 *
 * Verbatim split from complex.c; included only by complex.c in the
 * libc single-TU build. Not standalone: shares helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_COMPLEX_TRIG_H
#define LIBC_COMPLEX_TRIG_H

/* ---- trig ---- */

double complex csin(double complex z) {
    double re = creal(z), im = cimag(z);
    return sin(re) * cosh(im) + cos(re) * sinh(im) * I;
}

float complex csinf(float complex z) {
    float re = crealf(z), im = cimagf(z);
    return sinf(re) * coshf(im) + cosf(re) * sinhf(im) * I;
}

long double complex csinl(long double complex z) { return csin(z); }

double complex ccos(double complex z) {
    double re = creal(z), im = cimag(z);
    return cos(re) * cosh(im) - sin(re) * sinh(im) * I;
}

float complex ccosf(float complex z) {
    float re = crealf(z), im = cimagf(z);
    return cosf(re) * coshf(im) - sinf(re) * sinhf(im) * I;
}

long double complex ccosl(long double complex z) { return ccos(z); }

double complex ctan(double complex z) {
    double complex s = csin(z), c = ccos(z);
    double cn = cabs(c);
    if (cn == 0.0) return NAN + NAN * I; /* pole */
    return s / c;
}

float complex ctanf(float complex z) {
    float complex s = csinf(z), c = ccosf(z);
    if (cabsf(c) == 0.0f) return NAN + NAN * I;
    return s / c;
}

long double complex ctanl(long double complex z) { return ctan(z); }

/* Inverse trig via log/sqrt identities (branch cuts per Annex G). */

double complex casin(double complex z) {
    double complex iz = -cimag(z) + creal(z) * I; /* i*z */
    return -1.0 * I * clog(iz + csqrt(1.0 - z * z));
}

float complex casinf(float complex z) {
    double complex zd = (double)crealf(z) + (double)cimagf(z) * I;
    double complex r = casin(zd);
    return (float)creal(r) + (float)cimag(r) * I;
}

long double complex casinl(long double complex z) { return casin(z); }

double complex cacos(double complex z) {
    return M_PI_2 - casin(z);
}

float complex cacosf(float complex z) {
    double complex zd = (double)crealf(z) + (double)cimagf(z) * I;
    double complex r = cacos(zd);
    return (float)creal(r) + (float)cimag(r) * I;
}

long double complex cacosl(long double complex z) { return cacos(z); }

double complex catan(double complex z) {
    double complex t = (1.0 + cimag(z)) - creal(z) * I; /* 1+i*z */
    double complex u = (1.0 - cimag(z)) + creal(z) * I; /* 1-i*z */
    return (clog(t) - clog(u)) * (0.5 * I);
}

float complex catanf(float complex z) {
    double complex zd = (double)crealf(z) + (double)cimagf(z) * I;
    double complex r = catan(zd);
    return (float)creal(r) + (float)cimag(r) * I;
}

long double complex catanl(long double complex z) { return catan(z); }

#endif /* LIBC_COMPLEX_TRIG_H */
