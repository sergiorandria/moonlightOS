/*
 * math_round.h - rounding, fmod, remainder and remquo.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_ROUND_H
#define LIBC_MATH_ROUND_H

/* ---- rounding / remainder (exact bit logic) ---- */

static double ml_round_int(double x, int mode) {
    /* mode: 0 floor, 1 ceil, 2 trunc, 3 round-half-away, 4 round-half-even */
    uint64_t u = ml_d2u(x);
    int exp = (int)((u & ML_D_EXP_MASK) >> 52) - 1023;
    uint64_t frac;
    if (exp < 0) {
        /* |x| < 1: result is -1/0/+1 or signed zero. */
        if (x == 0.0) return x;
        switch (mode) {
        case 0:
            return (u >> 63) ? -1.0 : 0.0;
        case 1:
            return (u >> 63) ? -0.0 : 1.0;
        case 2:
            return copysign(0.0, x);
        default: {
            double a = fabs(x);
            /* Half-away (3) rounds 0.5 up; half-even (4) rounds 0.5 to
             * zero (0 is even). */
            int up = (a > 0.5) || (a == 0.5 && mode == 3);
            if (!up) return copysign(0.0, x);
            return (u >> 63) ? -1.0 : 1.0;
        }
        }
    }
    if (exp >= 52) return x; /* already integral (or NaN/Inf: no-op) */
    frac = u & ((((uint64_t)1 << (52 - exp)) - 1));
    if (frac == 0) return x;
    switch (mode) {
    case 0:
        if (!(u >> 63)) u &= ~((((uint64_t)1 << (52 - exp)) - 1));
        else u += ((uint64_t)1 << (52 - exp)) - frac;
        break;
    case 1:
        if ((u >> 63)) u &= ~((((uint64_t)1 << (52 - exp)) - 1));
        else u += ((uint64_t)1 << (52 - exp)) - frac;
        break;
    case 2:
        u &= ~((((uint64_t)1 << (52 - exp)) - 1));
        break;
    default: {
        /* Round to nearest; half goes away (3) or to even (4). */
        uint64_t half = (uint64_t)1 << (51 - exp);
        uint64_t mask = (((uint64_t)1 << (52 - exp)) - 1);
        uint64_t trunc_u = u & ~mask;
        if (frac > half || (frac == half &&
                            (mode == 3 || (trunc_u & (mask + 1))))) {
            trunc_u += mask + 1;
        }
        u = trunc_u;
        break;
    }
    }
    return ml_u2d(u);
}

double floor(double x) {
    if (!__ml_isfinite(x)) return x;
    return ml_round_int(x, 0);
}

float floorf(float x) { return (float)floor(x); }

double ceil(double x) {
    if (!__ml_isfinite(x)) return x;
    return ml_round_int(x, 1);
}

float ceilf(float x) { return (float)ceil(x); }

double trunc(double x) {
    if (!__ml_isfinite(x)) return x;
    return ml_round_int(x, 2);
}

float truncf(float x) { return (float)trunc(x); }

double round(double x) {
    if (!__ml_isfinite(x)) return x;
    return ml_round_int(x, 3);
}

float roundf(float x) { return (float)round(x); }

long lround(double x) {
    double r = round(x);
    if (!__ml_isfinite(r) || r > 9223372036854775807.0 ||
        r < -9223372036854775808.0) {
        errno = EDOM;
        return r > 0 ? 9223372036854775807l : -9223372036854775807l - 1;
    }
    return (long)r;
}

long lroundf(float x) { return lround(x); }

long long llround(double x) { return (long long)lround(x); }

long long llroundf(float x) { return (long long)lround(x); }

double rint(double x) {
    if (!__ml_isfinite(x)) return x;
    return ml_round_int(x, 4);
}

float rintf(float x) { return (float)rint(x); }

double nearbyint(double x) { return rint(x); }

float nearbyintf(float x) { return (float)rint(x); }

double fmod(double x, double y) {
    double q, r;
    if (__ml_isnan(x) || __ml_isnan(y) || !__ml_isfinite(x) || y == 0.0) {
        if (__ml_isnan(x) || __ml_isnan(y)) return NAN;
        errno = EDOM;
        return NAN;
    }
    if (!__ml_isfinite(y)) return x;
    if (x == 0.0) return x;
    q = trunc(x / y);
    r = x - q * y;
    /* One correction pass: the quotient may be off by one ulp. */
    if (fabs(r) >= fabs(y)) {
        q = trunc(r / y);
        r -= q * y;
    }
    return copysign(r == 0.0 ? 0.0 : r, x);
}

float fmodf(float x, float y) { return (float)fmod(x, y); }

double remainder(double x, double y) {
    double q, r;
    if (__ml_isnan(x) || __ml_isnan(y) || !__ml_isfinite(x) || y == 0.0) {
        if (__ml_isnan(x) || __ml_isnan(y)) return NAN;
        errno = EDOM;
        return NAN;
    }
    if (!__ml_isfinite(y)) return x;
    q = rint(x / y);
    r = x - q * y;
    if (fabs(r) >= fabs(y)) {
        q = rint(r / y);
        r -= q * y;
    }
    return r;
}

float remainderf(float x, float y) { return (float)remainder(x, y); }

double remquo(double x, double y, int *quo) {
    double q, r;
    long long qi;
    if (__ml_isnan(x) || __ml_isnan(y) || !__ml_isfinite(x) || y == 0.0) {
        if (quo) *quo = 0;
        if (__ml_isnan(x) || __ml_isnan(y)) return NAN;
        errno = EDOM;
        return NAN;
    }
    if (!__ml_isfinite(y)) {
        if (quo) *quo = 0;
        return x;
    }
    q = rint(x / y);
    r = x - q * y;
    if (fabs(r) >= fabs(y)) {
        double q2 = rint(r / y);
        r -= q2 * y;
        q += q2;
    }
    if (quo) {
        /* Low 3 bits of the integral quotient, signed like x/y. */
        qi = !__ml_isfinite(q) ? 0 : (long long)q;
        *quo = (int)(qi & 7);
        if (__ml_signbit(x * y)) *quo = -*quo;
    }
    return r;
}

float remquof(float x, float y, int *quo) {
    return (float)remquo(x, y, quo);
}


#endif /* LIBC_MATH_ROUND_H */
