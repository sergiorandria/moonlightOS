/*
 * complex_helpers.h - compiler-rt complex helpers and magnitude helper.
 *
 * Verbatim split from complex.c; included only by complex.c in the
 * libc single-TU build. Not standalone: shares helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_COMPLEX_HELPERS_H
#define LIBC_COMPLEX_HELPERS_H

/* Compiler-rt complex helpers (freestanding rv64 has no libgcc:
 * float/double _Complex multiply/divide lower to these). Real
 * arithmetic, Annex-G NaN/Inf propagation via the underlying
 * float/double ops. */
float complex __mulsc3(float a, float b, float c, float d) {
    return (a * c - b * d) + (a * d + b * c) * I;
}

float complex __divsc3(float a, float b, float c, float d) {
    float den = c * c + d * d;
    if (den == 0.0f) return (NAN + NAN * I);
    return ((a * c + b * d) / den) + ((b * c - a * d) / den) * I;
}

double complex __muldc3(double a, double b, double c, double d) {
    return (a * c - b * d) + (a * d + b * c) * I;
}

double complex __divdc3(double a, double b, double c, double d) {
    double den = c * c + d * d;
    if (den == 0.0) return (NAN + NAN * I);
    return ((a * c + b * d) / den) + ((b * c - a * d) / den) * I;
}

static double ml_cabs_d(double re, double im) { return hypot(re, im); }

#endif /* LIBC_COMPLEX_HELPERS_H */
