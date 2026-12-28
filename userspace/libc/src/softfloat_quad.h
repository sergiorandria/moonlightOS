/*
 * softfloat_quad.h - exact double and quad conversion helpers.
 *
 * Verbatim split from softfloat.c; included only by softfloat.c in
 * the libc single-TU build. Not standalone: shares IEEE-754 pack and
 * unpack helpers defined in earlier unity headers.
 */
#ifndef LIBC_SOFTFLOAT_QUAD_H
#define LIBC_SOFTFLOAT_QUAD_H

/* ---- quad converts (exact for all double values) ---- */

typedef struct {
    uint64_t lo;
    uint64_t hi;
} ml_tf_t;

long double __extenddftf2(double a) {
    uint64_t u = ((ml_du_t){.d = a}).u;
    volatile ml_tf_t t;
    long double ld;
    int s = (int)(u >> 63);
    int dexp = (int)((u >> 52) & 0x7FF);
    uint64_t dman = u & 0xFFFFFFFFFFFFFull;
    ml_tf_t v;
    if (dexp == 0x7FF) {
        v.hi = ((uint64_t)s << 63) | ((uint64_t)0x7FFF << 48) |
               (dman ? (1ull << 47) : 0);
        v.lo = dman << 60;
    } else if (dexp == 0 && dman == 0) {
        v.hi = (uint64_t)s << 63;
        v.lo = 0;
    } else {
        int exp;
        uint64_t man = dman;
        if (dexp == 0) {
            exp = -1022;
            while ((man & (1ull << 52)) == 0) {
                man <<= 1;
                exp--;
            }
            man &= 0xFFFFFFFFFFFFFull;
        } else {
            exp = dexp - 1023;
        }
        v.hi = ((uint64_t)s << 63) |
               ((uint64_t)(exp + 16383) << 48) | (man >> 4);
        v.lo = man << 60;
    }
    t = v;
    __builtin_memcpy(&ld, (const void *)&t, 16);
    return ld;
}

double __trunctfdf2(long double a) {
    /* Quad -> double with the live rounding mode (exact when the
     * quad came from a double). */
    ml_tf_t t;
    uint64_t hi, lo, h48;
    int s, qexp, exp, mode = ml_mode();
    uint64_t m52, extra, m;
    __builtin_memcpy(&t, &a, 16);
    hi = t.hi;
    lo = t.lo;
    s = (int)(hi >> 63);
    qexp = (int)((hi >> 48) & 0x7FFF);
    h48 = hi & 0xFFFFFFFFFFFFull;
    if (qexp == 0x7FFF) {
        if ((h48 | lo) == 0)
            return (ml_du_t){.u = ((uint64_t)s << 63) | ML_D_INF}
                .d;
        return (ml_du_t){.u = ML_D_NAN}.d;
    }
    if (qexp == 0 && h48 == 0 && lo == 0)
        return (ml_du_t){.u = (uint64_t)s << 63}.d;
    exp = qexp - 16383;
    if (qexp == 0) {
        /* Subnormal quad: normalize the 112-bit fraction. */
        __uint128_t f = ((__uint128_t)h48 << 64) | lo;
        exp = -16382;
        while ((f >> 111) == 0) {
            f <<= 1;
            exp--;
        }
        h48 = (uint64_t)(f >> 64) & 0xFFFFFFFFFFFFull;
        lo = (uint64_t)f;
        m52 = (h48 << 4) | (lo >> 60);
        extra = lo & ((1ull << 60) - 1);
    } else {
        m52 = (h48 << 4) | (lo >> 60);
        extra = lo & ((1ull << 60) - 1);
        m52 |= 0; /* hidden bit added below */
    }
    {
        uint64_t guard = (extra >> 59) & 1;
        uint64_t round = (extra >> 58) & 1;
        uint64_t sticky = extra & ((1ull << 58) - 1) ? 1 : 0;
        m = (((m52 | (qexp == 0 ? 0 : (1ull << 52)))) << 3) |
            (guard << 2) | (round << 1) | sticky;
        return (ml_du_t){.u = ml_pack_d(s, exp, m, mode)}.d;
    }
}

#endif /* LIBC_SOFTFLOAT_QUAD_H */
