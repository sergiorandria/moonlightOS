/*
 * calc_arith.h - fixed-point decimal arithmetic.
 *
 * Verbatim split from calc.h; included only by that header. Not
 * standalone: shares the value model, layout and arithmetic helpers
 * defined in earlier unity headers.
 */
#ifndef CALC_ARITH_H
#define CALC_ARITH_H

/* ---- arithmetic -------------------------------------------------------- */

static inline int64_t calc_pow10(int n)
{
    int64_t p = 1;
    while (n-- > 0) /* bound: CALC_DEC_MAX */
        p *= 10;
    return p;
}

/* Drop decimals past CALC_DEC_MAX, rounding half away from zero, and clamp
 * to the mantissa bound. Returns 0 on overflow (caller sets the error). */
static inline int calc_normalize(calc_num_t *v)
{
    while (v->dec > CALC_DEC_MAX)
    {
        int64_t q = v->mant / 10;
        int64_t r = v->mant % 10;
        if (r >= 5 || r <= -5)
            q += (v->mant < 0) ? -1 : 1;
        v->mant = q;
        v->dec--;
    }
    while (v->dec > 0 && v->mant != 0 && (v->mant % 10) == 0)
    {
        v->mant /= 10;
        v->dec--;
    }
    if (v->mant > CALC_MANT_MAX || v->mant < -CALC_MANT_MAX)
        return 0;
    return 1;
}

/* a + b (sign = sgn). Caller guarantees the mantissas fit. */
static inline int calc_add_into(calc_num_t *out, const calc_num_t *a, const calc_num_t *b, int sgn)
{
    int dec = (a->dec > b->dec) ? a->dec : b->dec;
    int64_t am = a->mant, bm = b->mant;
    int i;
    for (i = a->dec; i < dec; i++) /* bound: CALC_DEC_MAX */
        am *= 10;
    for (i = b->dec; i < dec; i++) /* bound: CALC_DEC_MAX */
        bm *= 10;
    out->mant = am + (sgn < 0 ? -bm : bm);
    out->dec = (int8_t)dec;
    return calc_normalize(out);
}

static inline int64_t calc_abs64(int64_t v) { return v < 0 ? -v : v; }

/* Scale `m` (decimal shift d) down until |m| * |other| cannot wrap int64,
 * dropping the same number of decimals: the truncation a calculator makes
 * when the product cannot keep every digit. */
static inline void calc_fit_product(int64_t *m, int *d, int64_t other)
{
    int64_t lim = 9223372036854775807LL / (calc_abs64(other) ? calc_abs64(other) : 1);
    while (calc_abs64(*m) > lim && *m != 0 && *d > -CALC_DIGITS)
    {
        *m /= 10;
        (*d)--;
    }
}

/* binary op on two normalised values; 1 = ok */
static inline int calc_apply(calc_num_t *out, const calc_num_t *a, const calc_num_t *b, int op)
{
    if (op == CALC_OP_ADD || op == CALC_OP_SUB)
        return calc_add_into(out, a, b, op == CALC_OP_SUB ? -1 : 1);

    if (op == CALC_OP_MUL)
    {
        int64_t m = a->mant, o = b->mant;
        int d = a->dec + b->dec;
        if (m != 0 && o != 0)
        {
            calc_fit_product(&m, &d, o);
            calc_fit_product(&o, &d, m);
            out->mant = m * o;
        }
        else
            out->mant = 0;
        out->dec = (int8_t)((d < 0) ? 0 : (d > 64 ? 64 : d));
        /* d < 0 cannot happen: both dec >= 0. */
        return calc_normalize(out);
    }

    if (op == CALC_OP_DIV)
    {
        if (b->mant == 0)
            return 0; /* caller reports "Cannot divide by zero." */
        /* numerator scaled up until it fills the mantissa: long division
         * with the decimal point placed by counting the shifts. */
        {
            int64_t num = a->mant;
            int64_t den = b->mant;
            int shift = 0;
            int d;
            /* Scale the numerator until it fills the mantissa, so the
             * quotient carries as many significant digits as fit. */
            while (calc_abs64(num) != 0 && calc_abs64(num) <= CALC_MANT_MAX / 10 &&
                   shift < CALC_DIGITS + CALC_DEC_MAX)
            {
                num *= 10;
                shift++;
            }
            out->mant = num / den;
            d = shift + a->dec - b->dec;
            if (d < 0)
            {
                /* result needs whole-number scaling: multiply back */
                while (d < 0 && calc_abs64(out->mant) < CALC_MANT_MAX / 10)
                {
                    out->mant *= 10;
                    d++;
                }
            }
            out->dec = (int8_t)((d < 0) ? 0 : (d > 64 ? 64 : d));
            return calc_normalize(out);
        }
    }
    return 0;
}

#endif /* CALC_ARITH_H */
