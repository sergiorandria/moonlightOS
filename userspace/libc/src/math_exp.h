/*
 * math_exp.h - exponential, logarithmic and power functions.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_EXP_H
#define LIBC_MATH_EXP_H

/* ---- exp / log core ---- */

/* exp(r) for |r| <= ln2/2, Horner on the Taylor series to r^12
 * (truncation error < 1e-16 there). */
static double ml_exp_small(double r) {
    static const double c[] = {
        1.0,
        1.0,
        0.5,
        0.16666666666666666,
        0.041666666666666664,
        0.008333333333333333,
        0.001388888888888889,
        0.0001984126984126984,
        0.0000248015873015873,
        2.7557319223985893e-06,
        2.505210838544172e-07,
        2.08767569878681e-08,
        1.6059043836821613e-09,
    };
    double t = c[12];
    int i;
    for (i = 11; i >= 0; i--) t = c[i] + r * t;
    return t;
}

double exp(double x) {
    double k, r;
    if (__ml_isnan(x)) return x;
    if (x >= 709.782712893384) {
        errno = ERANGE;
        return HUGE_VAL;
    }
    if (x <= -745.1332191019412) {
        errno = ERANGE;
        return 0.0;
    }
    k = rint(x * ML_LOG2E);
    r = x - k * ML_LN2HI - k * ML_LN2LO;
    return ldexp(ml_exp_small(r), (int)k);
}

float expf(float x) { return (float)exp(x); }

double exp2(double x) {
    double n = floor(x), f = x - n;
    if (__ml_isnan(x)) return x;
    if (x >= 1024.0) {
        errno = ERANGE;
        return HUGE_VAL;
    }
    if (x <= -1075.0) {
        errno = ERANGE;
        return 0.0;
    }
    return ldexp(exp(f * ML_LN2), (int)n);
}

float exp2f(float x) { return (float)exp2(x); }

double expm1(double x) {
    double ax = fabs(x);
    if (__ml_isnan(x)) return x;
    if (x >= 709.782712893384) {
        errno = ERANGE;
        return HUGE_VAL;
    }
    if (ax < 1e-5) {
        /* Series: x + x^2/2 + x^3/6 + x^4/24 + x^5/120. */
        return x * (1.0 + x * (0.5 + x * (0.16666666666666666 +
                                          x * (0.041666666666666664 +
                                               x * 0.008333333333333333))));
    }
    return exp(x) - 1.0;
}

float expm1f(float x) { return (float)expm1(x); }

/* log(m) for m in [0.5,1): atanh series in y=(m-1)/(m+1), |y|<=1/3. */
static double ml_log_mant(double m) {
    double y = (m - 1.0) / (m + 1.0), y2 = y * y;
    double s = y * (1.0 +
                    y2 * (0.3333333333333333 +
                          y2 * (0.2 +
                                y2 * (0.14285714285714285 +
                                      y2 * (0.1111111111111111 +
                                            y2 * (0.09090909090909091 +
                                                  y2 * (0.07692307692307693 +
                                                        y2 * 0.06666666666666667)))))));
    return 2.0 * s;
}

double log(double x) {
    int e = 0;
    double m;
    if (__ml_isnan(x) || x < 0.0) {
        if (__ml_isnan(x)) return x;
        errno = EDOM;
        return NAN;
    }
    if (x == 0.0) {
        errno = ERANGE;
        return -HUGE_VAL;
    }
    if (!__ml_isfinite(x)) return x;
    m = frexp(x, &e);
    /* frexp gives [0.5,1); shift to [sqrt(.5),sqrt(2)) for a tiny y. */
    if (m < 0.7071067811865476) {
        m *= 2.0;
        e--;
    }
    return ml_log_mant(m) + (double)e * ML_LN2;
}

float logf(float x) { return (float)log(x); }

double log2(double x) {
    int e = 0;
    double m;
    if (__ml_isnan(x) || x < 0.0) {
        if (__ml_isnan(x)) return x;
        errno = EDOM;
        return NAN;
    }
    if (x == 0.0) {
        errno = ERANGE;
        return -HUGE_VAL;
    }
    if (!__ml_isfinite(x)) return x;
    m = frexp(x, &e);
    if (m < 0.7071067811865476) {
        m *= 2.0;
        e--;
    }
    /* m in [0.707,1.414): the atanh series converges for any m > 0. */
    return ml_log_mant(m) * ML_LOG2E + (double)e;
}

float log2f(float x) { return (float)log2(x); }

double log10(double x) {
    static const double ML_LN10 = M_LN10;
    if (__ml_isnan(x) || x < 0.0) {
        if (__ml_isnan(x)) return x;
        errno = EDOM;
        return NAN;
    }
    if (x == 0.0) {
        errno = ERANGE;
        return -HUGE_VAL;
    }
    if (!__ml_isfinite(x)) return x;
    return log(x) / ML_LN10;
}

float log10f(float x) { return (float)log10(x); }

double log1p(double x) {
    if (__ml_isnan(x)) return x;
    if (x < -1.0) {
        errno = EDOM;
        return NAN;
    }
    if (x == -1.0) {
        errno = ERANGE;
        return -HUGE_VAL;
    }
    if (!__ml_isfinite(x)) return x;
    if (fabs(x) < 1e-4) {
        /* Series with the x^2/2 correction kept explicit. */
        return x * (1.0 - x * (0.5 - x * (0.3333333333333333 -
                                          x * (0.25 - x * 0.2))));
    }
    return log(1.0 + x);
}

float log1pf(float x) { return (float)log1p(x); }

double pow(double x, double y) {
    int yint = 0;
    double yi = 0.0;
    if (__ml_isnan(y)) return y;
    if (__ml_isnan(x)) return x;
    if (y == 0.0) return 1.0;
    if (x == 1.0) return 1.0;
    if (!__ml_isfinite(y)) {
        double ax = fabs(x);
        if (ax == 1.0) return 1.0;
        if (y > 0.0) return ax > 1.0 ? HUGE_VAL : 0.0;
        return ax > 1.0 ? 0.0 : HUGE_VAL;
    }
    if (!__ml_isfinite(x)) {
        if (x > 0.0) return y > 0.0 ? HUGE_VAL : 0.0;
        /* (-Inf)^y: sign by parity when y is integral. */
        yi = rint(y);
        if (y != yi) {
            errno = EDOM;
            return NAN;
        }
        yint = ((long long)yi & 1) != 0;
        if (y > 0.0) return yint ? -HUGE_VAL : HUGE_VAL;
        return yint ? -0.0 : 0.0;
    }
    if (x == 0.0) {
        if (y > 0.0) {
            /* pow(-0, odd integer) is -0, otherwise +0. */
            if (__ml_signbit(x) && fabs(y) < 9007199254740992.0) {
                double yi = rint(y);
                if (y == yi && ((long long)yi & 1)) return x;
            }
            return 0.0;
        }
        errno = ERANGE;
        return HUGE_VAL;
    }
    if (x < 0.0) {
        yi = rint(y);
        if (y != yi) {
            errno = EDOM;
            return NAN;
        }
        yint = ((long long)yi & 1) != 0;
        {
            double r = exp(y * log(-x));
            return yint ? -r : r;
        }
    }
    {
        double r = exp(y * log(x));
        if (!__ml_isfinite(r) && __ml_isfinite(y) && __ml_isfinite(x))
            errno = ERANGE;
        return r;
    }
}

float powf(float x, float y) { return (float)pow(x, y); }


#endif /* LIBC_MATH_EXP_H */
