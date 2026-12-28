/*
 * math_trig.h - trigonometric and hyperbolic functions.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_TRIG_H
#define LIBC_MATH_TRIG_H

/* ---- trigonometry ---- */

static void ml_sincos_red(double x, int *q, double *r) {
    /* Reduce x to r in [-pi/4,pi/4], quadrant q mod 4. */
    double n = rint(x * ML_2_PI * 0.5);
    int qi = (int)n;
    *q = qi & 3;
    *r = x - n * ML_PI_2;
    /* One refinement pass for |x| < 1e6 (cancels the bulk error). */
    if (fabs(x) < 1e6) *r = (x - n * 1.5707963267948966) - n * 6.123233995736766e-17;
}

/* sin(r), |r| <= pi/4, Taylor to r^13. */
static double ml_sin_small(double r) {
    double r2 = r * r;
    return r * (1.0 +
                r2 * (-0.16666666666666666 +
                      r2 * (0.008333333333333333 +
                            r2 * (-0.0001984126984126984 +
                                  r2 * (2.7557319223985893e-06 +
                                        r2 * (-2.505210838544172e-08 +
                                              r2 * 1.6059043836821613e-10))))));
}

/* cos(r), |r| <= pi/4, Taylor to r^12. */
static double ml_cos_small(double r) {
    double r2 = r * r;
    return 1.0 +
           r2 * (-0.5 +
                 r2 * (0.041666666666666664 +
                       r2 * (-0.001388888888888889 +
                             r2 * (0.0000248015873015873 +
                                   r2 * (-2.7557319223985893e-07 +
                                         r2 * 2.08767569878681e-09)))));
}

double sin(double x) {
    int q;
    double r;
    if (!__ml_isfinite(x)) {
        errno = EDOM;
        return NAN;
    }
    if (x == 0.0) return x;
    if (fabs(x) < 1e6) {
        ml_sincos_red(x, &q, &r);
        switch (q) {
        case 0:
            return ml_sin_small(r);
        case 1:
            return ml_cos_small(r);
        case 2:
            return -ml_sin_small(r);
        default:
            return -ml_cos_small(r);
        }
    }
    /* Huge: reduce with fmod first (bounded error, documented). */
    {
        double y = fmod(x, 2.0 * ML_PI);
        ml_sincos_red(y, &q, &r);
        switch (q) {
        case 0:
            return ml_sin_small(r);
        case 1:
            return ml_cos_small(r);
        case 2:
            return -ml_sin_small(r);
        default:
            return -ml_cos_small(r);
        }
    }
}

float sinf(float x) { return (float)sin(x); }

double cos(double x) {
    int q;
    double r;
    if (!__ml_isfinite(x)) {
        errno = EDOM;
        return NAN;
    }
    if (fabs(x) < 1e6) {
        ml_sincos_red(x, &q, &r);
        switch (q) {
        case 0:
            return ml_cos_small(r);
        case 1:
            return -ml_sin_small(r);
        case 2:
            return -ml_cos_small(r);
        default:
            return ml_sin_small(r);
        }
    }
    {
        double y = fmod(x, 2.0 * ML_PI);
        ml_sincos_red(y, &q, &r);
        switch (q) {
        case 0:
            return ml_cos_small(r);
        case 1:
            return -ml_sin_small(r);
        case 2:
            return -ml_cos_small(r);
        default:
            return ml_sin_small(r);
        }
    }
}

float cosf(float x) { return (float)cos(x); }

double tan(double x) {
    int q;
    double r, s, c;
    if (!__ml_isfinite(x)) {
        errno = EDOM;
        return NAN;
    }
    if (x == 0.0) return x;
    if (fabs(x) < 1e6) {
        ml_sincos_red(x, &q, &r);
        s = ml_sin_small(r);
        c = ml_cos_small(r);
        switch (q) {
        case 0:
            return s / c;
        case 1:
            return c / -s;
        case 2:
            return s / c;
        default:
            return c / -s;
        }
    }
    {
        double y = fmod(x, 2.0 * ML_PI);
        ml_sincos_red(y, &q, &r);
        s = ml_sin_small(r);
        c = ml_cos_small(r);
        switch (q) {
        case 0:
        case 2:
            return s / c;
        default:
            return c / -s;
        }
    }
}

float tanf(float x) { return (float)tan(x); }

/* atan(|x| <= 1) via two half-angle steps (arg <= 0.2) + Taylor to x^13. */
static double ml_atan_small(double x) {
    double x2 = x * x;
    return x * (1.0 +
                x2 * (-0.3333333333333333 +
                      x2 * (0.2 +
                            x2 * (-0.14285714285714285 +
                                  x2 * (0.1111111111111111 +
                                        x2 * (-0.09090909090909091 +
                                              x2 * 0.07692307692307693))))));
}

static double ml_atan_pos(double x) {
    int i;
    double r = x;
    for (i = 0; i < 2; i++) r = r / (1.0 + sqrt(1.0 + r * r));
    return 4.0 * ml_atan_small(r);
}

double atan(double x) {
    double ax = fabs(x);
    double r;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return copysign(ML_PI_2, x);
    if (ax <= 1.0) r = ml_atan_pos(ax);
    else r = ML_PI_2 - ml_atan_pos(1.0 / ax);
    return copysign(r, x);
}

float atanf(float x) { return (float)atan(x); }

double atan2(double y, double x) {
    if (__ml_isnan(x) || __ml_isnan(y)) return NAN;
    if (y == 0.0) return copysign(x >= 0.0 ? 0.0 : ML_PI, y);
    if (x == 0.0) return copysign(ML_PI_2, y);
    if (!__ml_isfinite(x) || !__ml_isfinite(y)) {
        if (__ml_isinf(y) && __ml_isinf(x)) {
            if (y > 0.0) return x > 0.0 ? ML_PI_4 : 3.0 * ML_PI_4;
            return x > 0.0 ? -ML_PI_4 : -3.0 * ML_PI_4;
        }
        if (__ml_isinf(y)) return copysign(ML_PI_2, y);
        return copysign(y >= 0.0 ? 0.0 : ML_PI, 1.0) == 0.0
                   ? (x > 0.0 ? 0.0 : ML_PI)
                   : (x > 0.0 ? 0.0 : copysign(ML_PI, y));
    }
    if (x > 0.0) return atan(y / x);
    if (y >= 0.0) return atan(y / x) + ML_PI;
    return atan(y / x) - ML_PI;
}

float atan2f(float y, float x) { return (float)atan2(y, x); }

double asin(double x) {
    double ax = fabs(x);
    double r;
    if (__ml_isnan(x)) return x;
    if (ax > 1.0) {
        errno = EDOM;
        return NAN;
    }
    if (ax == 1.0) return copysign(ML_PI_2, x);
    if (ax > 0.9) {
        /* Double-angle fallback: exact near +-1. */
        double t = sqrt((1.0 - ax) / 2.0);
        r = ML_PI_2 - 2.0 * atan(t / sqrt(1.0 - t * t));
    } else {
        r = atan(ax / sqrt(1.0 - ax * ax));
    }
    return copysign(r, x);
}

float asinf(float x) { return (float)asin(x); }

double acos(double x) {
    if (__ml_isnan(x)) return x;
    if (fabs(x) > 1.0) {
        errno = EDOM;
        return NAN;
    }
    return ML_PI_2 - asin(x);
}

float acosf(float x) { return (float)acos(x); }

double sinh(double x) {
    double ax = fabs(x), e;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return x;
    if (ax >= 710.0) {
        errno = ERANGE;
        return copysign(HUGE_VAL, x);
    }
    if (ax < 1e-9) return x;
    e = exp(ax);
    return copysign(0.5 * (e - 1.0 / e), x);
}

float sinhf(float x) { return (float)sinh(x); }

double cosh(double x) {
    double ax = fabs(x), e;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return HUGE_VAL;
    if (ax >= 710.0) {
        errno = ERANGE;
        return HUGE_VAL;
    }
    e = exp(ax);
    return 0.5 * (e + 1.0 / e);
}

float coshf(float x) { return (float)cosh(x); }

double tanh(double x) {
    double ax = fabs(x), e;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return copysign(1.0, x);
    if (ax < 1e-9) return x;
    if (ax >= 22.0) return copysign(1.0, x);
    e = exp(2.0 * ax);
    return copysign((e - 1.0) / (e + 1.0), x);
}

float tanhf(float x) { return (float)tanh(x); }

double asinh(double x) {
    double ax = fabs(x);
    if (__ml_isnan(x) || !__ml_isfinite(x)) return x;
    if (ax < 1e-8) return x;
    return copysign(log(ax + sqrt(ax * ax + 1.0)), x);
}

float asinhf(float x) { return (float)asinh(x); }

double acosh(double x) {
    if (__ml_isnan(x)) return x;
    if (x < 1.0) {
        errno = EDOM;
        return NAN;
    }
    if (!__ml_isfinite(x)) return x;
    return log(x + sqrt(x * x - 1.0));
}

float acoshf(float x) { return (float)acosh(x); }

double atanh(double x) {
    double ax = fabs(x);
    if (__ml_isnan(x)) return x;
    if (ax > 1.0) {
        errno = EDOM;
        return NAN;
    }
    if (ax == 1.0) {
        errno = ERANGE;
        return copysign(HUGE_VAL, x);
    }
    if (ax < 1e-8) return x;
    return copysign(0.5 * log((1.0 + ax) / (1.0 - ax)), x);
}

float atanhf(float x) { return (float)atanh(x); }


#endif /* LIBC_MATH_TRIG_H */
