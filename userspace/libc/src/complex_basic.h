/*
 * complex_basic.h - real/imag accessors, conjugation, magnitude, phase and projection.
 *
 * Verbatim split from complex.c; included only by complex.c in the
 * libc single-TU build. Not standalone: shares helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_COMPLEX_BASIC_H
#define LIBC_COMPLEX_BASIC_H

/* ---- real/imag/conj ---- */

double creal(double complex z) {
    double r = z;
    return r;
}

double cimag(double complex z) {
    double i = __builtin_cimag(z);
    return i;
}

float crealf(float complex z) {
    float r = z;
    return r;
}

float cimagf(float complex z) {
    float i = __builtin_cimag(z);
    return i;
}

long double creall(long double complex z) { return creal(z); }
long double cimagl(long double complex z) { return cimag(z); }

double complex conj(double complex z) { return ~z; }
float complex conjf(float complex z) { return ~z; }
long double complex conjl(long double complex z) { return conj(z); }

/* ---- magnitude / phase / projection ---- */

double cabs(double complex z) { return ml_cabs_d(creal(z), cimag(z)); }
float cabsf(float complex z) {
    return hypotf(crealf(z), cimagf(z));
}
long double cabsl(long double complex z) { return cabs(z); }

double carg(double complex z) { return atan2(cimag(z), creal(z)); }
float cargf(float complex z) { return atan2f(cimagf(z), crealf(z)); }
long double cargl(long double complex z) { return carg(z); }

double complex cproj(double complex z) {
    double re = creal(z), im = cimag(z);
    if (isinf(re) || isinf(im)) {
        double inf = HUGE_VAL;
        double rim = copysign(0.0, im);
        return inf + rim * I;
    }
    return z;
}

float complex cprojf(float complex z) {
    float re = crealf(z), im = cimagf(z);
    if (isinf(re) || isinf(im)) {
        float rim = copysignf(0.0f, im);
        return HUGE_VALF + rim * I;
    }
    return z;
}

long double complex cprojl(long double complex z) { return cproj(z); }

#endif /* LIBC_COMPLEX_BASIC_H */
