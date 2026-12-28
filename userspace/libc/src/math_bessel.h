/*
 * math_bessel.h - Bessel J0, J1, Y0 and Y1.
 *
 * Verbatim split from math.c; included only by math.c in the libc
 * single-TU build. Not standalone: shares constants and bit helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_MATH_BESSEL_H
#define LIBC_MATH_BESSEL_H

/* ---- Bessel J0/J1 (A&S 9.4.1/9.4.3/9.4.4/9.4.6, |err| < 2e-7) ---- */

static double ml_j0_small(double x) {
    double y = (x / 3.0) * (x / 3.0);
    return 1.0 +
           y * (-2.2499997 +
                y * (1.2656208 +
                     y * (-0.3163866 +
                          y * (0.0444479 +
                               y * (-0.0039444 + y * 0.0002100)))));
}

static void ml_j0_asym(double x, double *f0, double *th0) {
    double z = 3.0 / x;
    *f0 = 0.79788456 - 0.00000077 * z - 0.00552740 * z * z -
          0.00009512 * z * z * z + 0.00137237 * z * z * z * z -
          0.00072805 * z * z * z * z * z +
          0.00014476 * z * z * z * z * z * z;
    *th0 = x - 0.78539816 - 0.04166397 * z - 0.00003954 * z * z -
           0.00262573 * z * z * z + 0.00054125 * z * z * z * z +
           0.00029333 * z * z * z * z * z -
           0.00013558 * z * z * z * z * z * z;
}

double j0(double x) {
    double ax = fabs(x), f0, th0;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return 0.0;
    if (ax < 3.0) return ml_j0_small(x);
    ml_j0_asym(ax, &f0, &th0);
    return f0 * cos(th0) / sqrt(ax);
}

float j0f(float x) { return (float)j0((double)x); }

static double ml_j1_small(double x) {
    double y = (x / 3.0) * (x / 3.0);
    return x * (0.5 +
                y * (-0.56249985 +
                     y * (0.21093573 +
                          y * (-0.03954289 +
                               y * (0.00443319 +
                                    y * (-0.00031761 +
                                         y * 0.00001109))))));
}

static void ml_j1_asym(double x, double *f1, double *th1) {
    double z = 3.0 / x;
    *f1 = 0.79788456 + 0.00000156 * z + 0.01659667 * z * z +
          0.00017105 * z * z * z - 0.00249511 * z * z * z * z +
          0.00113653 * z * z * z * z * z -
          0.00020033 * z * z * z * z * z * z;
    *th1 = x - 2.35619449 + 0.12499612 * z + 0.00005650 * z * z -
           0.00637879 * z * z * z + 0.00074348 * z * z * z * z +
           0.00079824 * z * z * z * z * z -
           0.00029166 * z * z * z * z * z * z;
}

double j1(double x) {
    double ax = fabs(x), f1, th1, v;
    if (__ml_isnan(x)) return x;
    if (!__ml_isfinite(x)) return 0.0;
    if (ax < 3.0) return ml_j1_small(x);
    ml_j1_asym(ax, &f1, &th1);
    v = f1 * cos(th1) / sqrt(ax);
    return x < 0.0 ? -v : v;
}

float j1f(float x) { return (float)j1((double)x); }

/* ---- Y0 (A&S 9.4.2/9.4.3) ---- */

double y0(double x) {
    double f0, th0;
    if (__ml_isnan(x)) return x;
    if (x <= 0.0) {
        if (x == 0.0) return -HUGE_VAL;
        errno = EDOM;
        return NAN;
    }
    if (!__ml_isfinite(x)) return 0.0;
    if (x < 3.0) {
        double y = (x / 3.0) * (x / 3.0);
        return (2.0 / M_PI) * (log(x / 2.0) + 0.57721566) *
                   ml_j0_small(x) +
               0.36746691 +
               y * (0.60559366 +
                    y * (-0.74350384 +
                         y * (0.25300117 +
                              y * (-0.04261214 +
                                   y * (0.00427916 +
                                        y * -0.00024846)))));
    }
    ml_j0_asym(x, &f0, &th0);
    return f0 * sin(th0) / sqrt(x);
}

float y0f(float x) { return (float)y0((double)x); }

/* ---- Y1: asymptotic for x>=3, DLMF 10.8.2 series below ---- */

double y1(double x) {
    double f1, th1;
    if (__ml_isnan(x)) return x;
    if (x <= 0.0) {
        if (x == 0.0) return -HUGE_VAL;
        errno = EDOM;
        return NAN;
    }
    if (!__ml_isfinite(x)) return 0.0;
    if (x >= 3.0) {
        ml_j1_asym(x, &f1, &th1);
        return f1 * sin(th1) / sqrt(x);
    }
    {
        /* Y1 = -2/(pi x) + (2/pi)(ln(x/2)+g)J1(x)
         *      - (x/2pi) sum_{k>=0} (-1)^k (Hk+H{k+1}) z^k/(k!(k+1)!),
         * z = (x/2)^2. 25 terms converge to ~1e-14 here. */
        static const double g = 0.5772156649015329;
        double z = (x / 2.0) * (x / 2.0), term = 1.0, sum = 1.0, hk = 0.0;
        double fact = 1.0, fact1 = 1.0;
        int k;
        for (k = 1; k < 25; k++) {
            hk += 1.0 / k; /* now H_k */
            fact *= k;
            fact1 *= (k + 1);
            term *= -z;
            sum += term * (hk + hk + 1.0 / (k + 1)) / (fact * fact1);
        }
        (void)fact1;
        return -2.0 / (M_PI * x) +
               (2.0 / M_PI) * (log(x / 2.0) + g) * ml_j1_small(x) -
               (x / (2.0 * M_PI)) * sum;
    }
}

float y1f(float x) { return (float)y1((double)x); }


#endif /* LIBC_MATH_BESSEL_H */
