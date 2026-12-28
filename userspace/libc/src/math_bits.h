/*
 * math_bits.h - IEEE-754 bit access, constants and classification.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_BITS_H
#define LIBC_MATH_BITS_H

/* ---- bit access (memcpy: no aliasing, endianness-free getters) ---- */

static uint64_t ml_d2u(double x) {
    uint64_t u;
    memcpy(&u, &x, 8);
    return u;
}

static double ml_u2d(uint64_t u) {
    double x;
    memcpy(&x, &u, 8);
    return x;
}

static uint32_t ml_f2u(float x) {
    uint32_t u;
    memcpy(&u, &x, 4);
    return u;
}

static float ml_u2f(uint32_t u) {
    float x;
    memcpy(&x, &u, 4);
    return x;
}

#define ML_D_EXP_MASK 0x7FF0000000000000ull
#define ML_D_FRAC_MASK 0x000FFFFFFFFFFFFFull

/* ---- constants ---- */

static const double ML_PI = M_PI;
static const double ML_PI_2 = M_PI_2;
static const double ML_PI_4 = M_PI_4;
static const double ML_2_PI = M_2_PI;
static const double ML_LN2 = M_LN2;
static const double ML_LN2HI = 0.69314718055994529;
static const double ML_LN2LO = 2.3190468138462996e-17;
static const double ML_LOG2E = M_LOG2E;

/* ---- classification ---- */

int __ml_isnan(double x) {
    uint64_t u = ml_d2u(x);
    return (u & ML_D_EXP_MASK) == ML_D_EXP_MASK && (u & ML_D_FRAC_MASK) != 0;
}

int __ml_isnanf(float x) {
    uint32_t u = ml_f2u(x);
    return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu) != 0;
}

int __ml_isinf(double x) {
    uint64_t u = ml_d2u(x);
    return (u & ~0x8000000000000000ull) == ML_D_EXP_MASK;
}

int __ml_isinff(float x) {
    uint32_t u = ml_f2u(x);
    return (u & ~0x80000000u) == 0x7F800000u;
}

int __ml_isfinite(double x) {
    return (ml_d2u(x) & ML_D_EXP_MASK) != ML_D_EXP_MASK;
}

int __ml_isfinitef(float x) {
    return (ml_f2u(x) & 0x7F800000u) != 0x7F800000u;
}

int __ml_isnormal(double x) {
    uint64_t e = ml_d2u(x) & ML_D_EXP_MASK;
    return e != 0 && e != ML_D_EXP_MASK;
}

int __ml_isnormalf(float x) {
    uint32_t e = ml_f2u(x) & 0x7F800000u;
    return e != 0 && e != 0x7F800000u;
}

int __ml_signbit(double x) { return (ml_d2u(x) >> 63) != 0; }

int __ml_signbitf(float x) { return (ml_f2u(x) >> 31) != 0; }

int __ml_fpclassify(double x) {
    uint64_t u = ml_d2u(x), e = u & ML_D_EXP_MASK, f = u & ML_D_FRAC_MASK;
    if (e == ML_D_EXP_MASK) return f ? FP_NAN : FP_INFINITE;
    if (e == 0) return f ? FP_SUBNORMAL : FP_ZERO;
    return FP_NORMAL;
}

int __ml_fpclassifyf(float x) {
    uint32_t u = ml_f2u(x), e = u & 0x7F800000u, f = u & 0x007FFFFFu;
    if (e == 0x7F800000u) return f ? FP_NAN : FP_INFINITE;
    if (e == 0) return f ? FP_SUBNORMAL : FP_ZERO;
    return FP_NORMAL;
}


#endif /* LIBC_MATH_BITS_H */
