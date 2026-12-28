/*
 * math_nan.h - NaN payload and combined sincos.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_NAN_H
#define LIBC_MATH_NAN_H

/* ---- nan ---- */

double nan(const char *s) {
    uint64_t u = 0x7FF8000000000000ull;
    if (s && *s) {
        /* Optional hex payload ("0x..."): fold into the mantissa. */
        const char *p = s;
        unsigned long long v = 0;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
        while (*p) {
            int d;
            if (*p >= '0' && *p <= '9') d = *p - '0';
            else if (*p >= 'a' && *p <= 'f') d = *p - 'a' + 10;
            else if (*p >= 'A' && *p <= 'F') d = *p - 'A' + 10;
            else break;
            v = (v << 4) | (unsigned long long)d;
            p++;
        }
        if (v != 0) {
            u |= v & ML_D_FRAC_MASK;
            if ((u & ML_D_FRAC_MASK) == 0) u |= 1; /* stay NaN */
        }
    }
    return ml_u2d(u);
}

float nanf(const char *s) { return (float)nan(s); }

/* ---- sincos (shared reduction, one pass) ---- */

static void ml_sincos_both(double x, double *s, double *c) {
    int q;
    double r;
    if (fabs(x) < 1e6) {
        ml_sincos_red(x, &q, &r);
    } else {
        double y = fmod(x, 2.0 * ML_PI);
        ml_sincos_red(y, &q, &r);
    }
    switch (q) {
    case 0:
        *s = ml_sin_small(r);
        *c = ml_cos_small(r);
        break;
    case 1:
        *s = ml_cos_small(r);
        *c = -ml_sin_small(r);
        break;
    case 2:
        *s = -ml_sin_small(r);
        *c = -ml_cos_small(r);
        break;
    default:
        *s = -ml_cos_small(r);
        *c = ml_sin_small(r);
        break;
    }
}

void sincos(double x, double *s, double *c) {
    double ss, cc;
    if (!s || !c) {
        errno = EINVAL;
        return;
    }
    if (!__ml_isfinite(x)) {
        errno = EDOM;
        *s = *c = NAN;
        return;
    }
    if (x == 0.0) {
        *s = x;
        *c = 1.0;
        return;
    }
    ml_sincos_both(x, &ss, &cc);
    *s = ss;
    *c = cc;
}

void sincosf(float x, float *s, float *c) {
    double ss, cc;
    if (!s || !c) {
        errno = EINVAL;
        return;
    }
    sincos((double)x, &ss, &cc);
    *s = (float)ss;
    *c = (float)cc;
}


#endif /* LIBC_MATH_NAN_H */
