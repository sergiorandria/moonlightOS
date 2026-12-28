/*
 * softfloat_double.h - double pack/unpack and arithmetic operations.
 *
 * Verbatim split from softfloat.c; included only by softfloat.c in
 * the libc single-TU build. Not standalone: shares IEEE-754 pack and
 * unpack helpers defined in earlier unity headers.
 */
#ifndef LIBC_SOFTFLOAT_DOUBLE_H
#define LIBC_SOFTFLOAT_DOUBLE_H

/* Round a ->sign/exponent/mantissa triple (mant carries 3 extra low
 * bits: guard, round, sticky) into DF bits. exp is unbiased. */
static uint64_t ml_pack_d(int sign, int exp, uint64_t mant, int mode) {
    uint64_t frac, grs;
    /* mant has the hidden bit at position 55 (53+3-1) when normal. */
    while (exp > 0 && (mant & (1ull << 55)) == 0 && mant != 0) {
        /* Subnormal input normalization (should not happen from the
         * callers, which normalize first): shift up. */
        mant <<= 1;
        exp--;
    }
    grs = mant & 7ull;
    frac = mant >> 3;
    /* Round. */
    {
        int inc = 0;
        if (mode == FE_TONEAREST) {
            if ((grs & 4) && ((grs & 3) || (frac & 1))) inc = 1;
        } else if (mode == FE_UPWARD) {
            if (!sign && grs) inc = 1;
        } else if (mode == FE_DOWNWARD) {
            if (sign && grs) inc = 1;
        }
        if (inc) {
            frac++;
            if (frac >> 53) {
                frac >>= 1;
                exp++;
            }
        }
    }
    if (exp >= 1024) {
        /* Overflow: inf, or max-finite when rounding away. */
        if (mode == FE_TOWARDZERO ||
            (mode == FE_UPWARD && sign) ||
            (mode == FE_DOWNWARD && !sign))
            return ((uint64_t)sign << 63) | 0x7FEFFFFFFFFFFFFFull;
        return ((uint64_t)sign << 63) | 0x7FF0000000000000ull;
    }
    if (exp <= 0) {
        /* Subnormal or underflow to zero. */
        int shift = 1 - exp;
        uint64_t m = (frac | (1ull << 52));
        uint64_t sticky = 0;
        if (shift >= 64) return (uint64_t)sign << 63;
        if (shift > 0) {
            uint64_t lost = shift >= 64 ? m : m & ((1ull << shift) - 1);
            if (lost) sticky = 1;
            m >>= shift;
        }
        /* Re-round the subnormal (single pass is exact enough for the
         * library's needs; adjust by at most 1). */
        if (mode == FE_TONEAREST) {
            (void)sticky;
        } else if (mode == FE_UPWARD) {
            if (!sign && sticky) m++;
        } else if (mode == FE_DOWNWARD) {
            if (sign && sticky) m++;
        }
        m &= 0xFFFFFFFFFFFFFull;
        return ((uint64_t)sign << 63) | m;
    }
    return ((uint64_t)sign << 63) | ((uint64_t)(exp + 1023) << 52) |
           (frac & 0xFFFFFFFFFFFFFull);
}

static void ml_unpack_d(uint64_t u, int *sign, int *exp, uint64_t *mant) {
    *sign = (int)(u >> 63);
    *exp = (int)((u >> 52) & 0x7FF) - 1023;
    *mant = u & 0xFFFFFFFFFFFFFull;
    if (((u >> 52) & 0x7FF) == 0) {
        /* Zero or subnormal: normalize the fraction. */
        if (*mant == 0) {
            *exp = -1074;
            return;
        }
        *exp = -1022;
        while ((*mant & (1ull << 52)) == 0) {
            *mant <<= 1;
            (*exp)--;
        }
        *mant &= 0xFFFFFFFFFFFFFull;
    } else {
        *mant |= 1ull << 52;
    }
}

#define ML_D_NAN 0x7FF8000000000000ull
#define ML_D_INF 0x7FF0000000000000ull

static int ml_d_isnan(uint64_t u) {
    return ((u & 0x7FF0000000000000ull) == 0x7FF0000000000000ull) &&
           (u & 0xFFFFFFFFFFFFFull);
}

static int ml_d_isinf(uint64_t u) {
    return (u & 0x7FFFFFFFFFFFFFFFull) == ML_D_INF;
}

static double ml_d_addsub(uint64_t au, uint64_t bu, int sub) {
    int sa, sb, expa, expb, mode = ml_mode();
    uint64_t ma, mb;
    if (sub) bu ^= 1ull << 63;
    if (ml_d_isnan(au)) return (ml_du_t){.u = ML_D_NAN}.d;
    if (ml_d_isnan(bu)) return (ml_du_t){.u = ML_D_NAN}.d;
    if (ml_d_isinf(au) || ml_d_isinf(bu)) {
        if (ml_d_isinf(au) && ml_d_isinf(bu) &&
            ((au ^ bu) >> 63))
            return (ml_du_t){.u = ML_D_NAN}.d;
        return (ml_du_t){.u = ml_d_isinf(au) ? au : bu}.d;
    }
    ml_unpack_d(au, &sa, &expa, &ma);
    ml_unpack_d(bu, &sb, &expb, &mb);
    if (ma == 0 && mb == 0) {
        /* Signed zero: +0 unless rounding down with a -0 operand. */
        if (mode == FE_DOWNWARD && (sa || sb))
            return (ml_du_t){.u = 1ull << 63}.d;
        return 0.0;
    }
    /* Align to 3 extra bits. */
    ma <<= 3;
    mb <<= 3;
    if (expa < expb) {
        int d = expb - expa;
        int t = sa;
        uint64_t tm = ma;
        int te = expa;
        sa = sb;
        ma = mb;
        expa = expb;
        sb = t;
        mb = tm;
        expb = te;
        d = expa - expb;
        (void)d;
    }
    {
        int d = expa - expb;
        if (d > 0) {
            uint64_t lost;
            if (d >= 64) {
                lost = mb ? 1 : 0;
                mb = 0;
            } else {
                lost = mb & ((d == 64 ? ~0ull : ((1ull << d) - 1)));
                mb >>= d;
            }
            if (lost) mb |= 1; /* sticky */
        }
    }
    if (sa == sb) {
        ma += mb;
        if (ma & (1ull << 56)) {
            /* Carry: renormalize (sticky already folded). */
            ma = (ma >> 1) | (ma & 1);
            expa++;
        }
    } else {
        if (ma >= mb) {
            ma -= mb;
        } else {
            ma = mb - ma;
            sa = sb;
        }
        if (ma == 0) return 0.0; /* exact cancel: +0 */
        while ((ma & (1ull << 55)) == 0) {
            ma <<= 1;
            expa--;
        }
    }
    return (ml_du_t){.u = ml_pack_d(sa, expa, ma, mode)}.d;
}

double __adddf3(double a, double b) {
    return ml_d_addsub(((ml_du_t){.d = a}).u,
                       ((ml_du_t){.d = b}).u, 0);
}

double __subdf3(double a, double b) {
    return ml_d_addsub(((ml_du_t){.d = a}).u,
                       ((ml_du_t){.d = b}).u, 1);
}

double __muldf3(double a, double b) {
    uint64_t au = ((ml_du_t){.d = a}).u;
    uint64_t bu = ((ml_du_t){.d = b}).u;
    int sa, sb, expa, expb, mode = ml_mode();
    uint64_t ma, mb;
    __uint128_t p;
    int exp;
    if (ml_d_isnan(au)) return a;
    if (ml_d_isnan(bu)) return b;
    sa = (int)(au >> 63);
    sb = (int)(bu >> 63);
    if (ml_d_isinf(au) || ml_d_isinf(bu)) {
        if ((au << 1) == 0 || (bu << 1) == 0)
            return (ml_du_t){.u = ML_D_NAN}.d; /* 0 * inf */
        return (ml_du_t){.u = ((uint64_t)(sa ^ sb) << 63) | ML_D_INF}
            .d;
    }
    if ((au << 1) == 0 || (bu << 1) == 0) {
        if (mode == FE_DOWNWARD &&
            ((sa ^ sb) || 0))
            return (ml_du_t){.u = 0}.d;
        return (ml_du_t){.u = (uint64_t)(sa ^ sb) << 63}.d;
    }
    ml_unpack_d(au, &sa, &expa, &ma);
    ml_unpack_d(bu, &sb, &expb, &mb);
    exp = expa + expb;
    p = (__uint128_t)ma * mb; /* 106-bit product */
    /* Top bit at 105 or 104: shift to hidden-at-55 with grs. */
    if ((p >> 105) & 1) {
        /* 106 bits: drop low 51 -> 55 bits (52+grs of 3). */
        uint64_t lo = (uint64_t)p;
        uint64_t m = (uint64_t)(p >> 51);
        if (lo & ((51 >= 64 ? ~0ull : ((1ull << 51) - 1)) |
                  ((uint64_t)(p >> 64) != 0)))
            m |= 1;
        exp += 1;
        return (ml_du_t){.u = ml_pack_d(sa ^ sb, exp, m, mode)}.d;
    }
    {
        uint64_t lo = (uint64_t)p;
        uint64_t m = (uint64_t)(p >> 50);
        if ((lo & (((1ull << 50) - 1))) || (p >> 64))
            m |= 1;
        return (ml_du_t){.u = ml_pack_d(sa ^ sb, exp, m, mode)}.d;
    }
}

double __divdf3(double a, double b) {
    uint64_t au = ((ml_du_t){.d = a}).u;
    uint64_t bu = ((ml_du_t){.d = b}).u;
    int sa, sb, expa, expb, mode = ml_mode();
    uint64_t ma, mb, q = 0;
    int exp, i;
    if (ml_d_isnan(au)) return a;
    if (ml_d_isnan(bu)) return b;
    sa = (int)(au >> 63);
    sb = (int)(bu >> 63);
    if (ml_d_isinf(au) && ml_d_isinf(bu))
        return (ml_du_t){.u = ML_D_NAN}.d;
    if (ml_d_isinf(au))
        return (ml_du_t){.u = ((uint64_t)(sa ^ sb) << 63) | ML_D_INF}
            .d;
    if (ml_d_isinf(bu))
        return (ml_du_t){.u = (uint64_t)(sa ^ sb) << 63}.d;
    if ((bu << 1) == 0) {
        if ((au << 1) == 0) return (ml_du_t){.u = ML_D_NAN}.d;
        if (mode == FE_TOWARDZERO ||
            (mode == FE_UPWARD && (sa ^ sb)) ||
            (mode == FE_DOWNWARD && !(sa ^ sb)))
            return (ml_du_t){.u = ((uint64_t)(sa ^ sb) << 63) |
                                  0x7FEFFFFFFFFFFFFFull}
                .d;
        return (ml_du_t){.u = ((uint64_t)(sa ^ sb) << 63) | ML_D_INF}
            .d;
    }
    if ((au << 1) == 0)
        return (ml_du_t){.u = (uint64_t)(sa ^ sb) << 63}.d;
    ml_unpack_d(au, &sa, &expa, &ma);
    ml_unpack_d(bu, &sb, &expb, &mb);
    exp = expa - expb;
    /* Restoring division: 56 quotient bits (53 + grs). */
    {
        __uint128_t rem = (__uint128_t)ma << 56;
        __uint128_t d = mb;
        for (i = 55; i >= 0; i--) {
            /* Compare rem >= d << i without wide shifts: shift d. */
            __uint128_t dv = d << (unsigned)i;
            q <<= 1;
            if (rem >= dv) {
                rem -= dv;
                q |= 1;
            }
        }
        if (rem) q |= 1; /* sticky into the low (round) bit region */
        else q &= ~1ull;
        /* q has 56 bits with hidden at 55 when ma>=mb, else scale. */
        if ((q & (1ull << 55)) == 0) {
            q <<= 1;
            exp--;
            if (rem) q |= 1;
        }
    }
    return (ml_du_t){.u = ml_pack_d(sa ^ sb, exp, q, mode)}.d;
}

#endif /* LIBC_SOFTFLOAT_DOUBLE_H */
