/*
 * softfloat_float.h - single-precision arithmetic and double interop.
 *
 * Verbatim split from softfloat.c; included only by softfloat.c in
 * the libc single-TU build. Not standalone: shares IEEE-754 pack and
 * unpack helpers defined in earlier unity headers.
 */
#ifndef LIBC_SOFTFLOAT_FLOAT_H
#define LIBC_SOFTFLOAT_FLOAT_H

/* ---- float (32-bit) mirrors ---- */

static uint32_t ml_pack_f(int sign, int exp, uint32_t mant, int mode) {
    uint32_t frac = mant >> 3, grs = mant & 7;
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
        if (frac >> 24) {
            frac >>= 1;
            exp++;
        }
    }
    if (exp >= 128) {
        if (mode == FE_TOWARDZERO || (mode == FE_UPWARD && sign) ||
            (mode == FE_DOWNWARD && !sign))
            return ((uint32_t)sign << 31) | 0x7F7FFFFFu;
        return ((uint32_t)sign << 31) | 0x7F800000u;
    }
    if (exp <= 0) {
        int shift = 1 - exp;
        uint32_t m = frac | (1u << 23);
        if (shift >= 32) return (uint32_t)sign << 31;
        m >>= shift;
        return ((uint32_t)sign << 31) | (m & 0x7FFFFFu);
    }
    return ((uint32_t)sign << 31) | ((uint32_t)(exp + 127) << 23) |
           (frac & 0x7FFFFFu);
}

static void ml_unpack_f(uint32_t u, int *sign, int *exp, uint32_t *mant) {
    *sign = (int)(u >> 31);
    *exp = (int)((u >> 23) & 0xFF) - 127;
    *mant = u & 0x7FFFFFu;
    if (((u >> 23) & 0xFF) == 0) {
        if (*mant == 0) {
            *exp = -149;
            return;
        }
        *exp = -126;
        while ((*mant & (1u << 23)) == 0) {
            *mant <<= 1;
            (*exp)--;
        }
        *mant &= 0x7FFFFFu;
    } else {
        *mant |= 1u << 23;
    }
}

static float ml_f_op(uint32_t au, uint32_t bu, int kind) {
    /* kind 0 add, 1 sub, 2 mul, 3 div: route through double. */
    double a, b, r;
    ml_du_t t;
    uint32_t m;
    int s, e;
    /* Promote exactly (float->double is exact). */
    ml_unpack_f(au, &s, &e, &m);
    if ((((au >> 23) & 0xFF) == 0xFF && (au & 0x7FFFFF)) ||
        (((bu >> 23) & 0xFF) == 0xFF && (bu & 0x7FFFFF)))
        return (ml_fu_t){.u = 0x7FC00000u}.f;
    t.u = ml_pack_d(s, e, ((uint64_t)m) << (55 - 26), 0);
    a = t.d;
    ml_unpack_f(bu, &s, &e, &m);
    t.u = ml_pack_d(s, e, ((uint64_t)m) << (55 - 26), 0);
    b = t.d;
    if (kind == 0) r = __adddf3(a, b);
    else if (kind == 1) r = __subdf3(a, b);
    else if (kind == 2) r = __muldf3(a, b);
    else r = __divdf3(a, b);
    /* Narrow with the live rounding mode. */
    {
        uint64_t u = ((ml_du_t){.d = r}).u;
        int ds, dexp;
        uint64_t dm;
        ml_unpack_f(0, &s, &e, &m);
        if (((u >> 52) & 0x7FF) == 0x7FF) {
            if (u & 0xFFFFFFFFFFFFFull)
                return (ml_fu_t){.u = 0x7FC00000u}.f;
            return (ml_fu_t){
                .u = ((uint32_t)(u >> 63) << 31) | 0x7F800000u}
                .f;
        }
        ml_unpack_d(u, &ds, &dexp, &dm);
        /* dm has hidden bit at 52: take top 24+3. */
        return (ml_fu_t){
            .u = ml_pack_f(ds, dexp, (uint32_t)(dm >> (52 - 26)),
                            ml_mode())}
            .f;
    }
}

float __addsf3(float a, float b) {
    return ml_f_op(((ml_fu_t){.f = a}).u, ((ml_fu_t){.f = b}).u, 0);
}

float __subsf3(float a, float b) {
    return ml_f_op(((ml_fu_t){.f = a}).u, ((ml_fu_t){.f = b}).u, 1);
}

float __mulsf3(float a, float b) {
    return ml_f_op(((ml_fu_t){.f = a}).u, ((ml_fu_t){.f = b}).u, 2);
}

float __divsf3(float a, float b) {
    return ml_f_op(((ml_fu_t){.f = a}).u, ((ml_fu_t){.f = b}).u, 3);
}

static int ml_f_cmp(uint32_t au, uint32_t bu) {
    int an = ((au >> 23) & 0xFF) == 0xFF && (au & 0x7FFFFF);
    int bn = ((bu >> 23) & 0xFF) == 0xFF && (bu & 0x7FFFFF);
    if (an || bn) return 2;
    if (au == bu) return 0;
    {
        int sa = (int)(au >> 31), sb = (int)(bu >> 31);
        if (sa != sb) return sa ? -1 : 1;
        if ((au & 0x7FFFFFFF) > (bu & 0x7FFFFFFF))
            return sa ? -1 : 1;
        return sa ? 1 : -1;
    }
}

int __eqsf2(float a, float b) {
    uint32_t au = ((ml_fu_t){.f = a}).u, bu = ((ml_fu_t){.f = b}).u;
    if (ml_f_cmp(au, bu) == 2) return 1;
    if ((au << 1) == 0 && (bu << 1) == 0) return 0;
    return au == bu ? 0 : 1;
}

int __nesf2(float a, float b) { return __eqsf2(a, b) ? 1 : 0; }

int __gtsf2(float a, float b) {
    return ml_f_cmp(((ml_fu_t){.f = a}).u,
                    ((ml_fu_t){.f = b}).u) > 0;
}

int __gesf2(float a, float b) {
    int c = ml_f_cmp(((ml_fu_t){.f = a}).u,
                     ((ml_fu_t){.f = b}).u);
    return c >= 0 && c != 2;
}

int __ltsf2(float a, float b) {
    return ml_f_cmp(((ml_fu_t){.f = a}).u,
                    ((ml_fu_t){.f = b}).u) < 0;
}

int __lesf2(float a, float b) {
    int c = ml_f_cmp(((ml_fu_t){.f = a}).u,
                     ((ml_fu_t){.f = b}).u);
    return c <= 0 && c != 2;
}

int __unordsf2(float a, float b) {
    return ml_f_cmp(((ml_fu_t){.f = a}).u,
                    ((ml_fu_t){.f = b}).u) == 2;
}

int __fixsfsi(float a) {
    return __fixdfsi(__extendsfdf2(a));
}

long __fixsfdi(float a) { return __fixdfdi(__extendsfdf2(a)); }

unsigned __fixunssfsi(float a) {
    return __fixunsdfsi(__extendsfdf2(a));
}

unsigned long __fixunssfdi(float a) {
    return __fixunsdfdi(__extendsfdf2(a));
}

float __floatsisf(int a) { return __truncdfsf2(__floatsidf(a)); }

float __floatdisf(long a) { return __truncdfsf2(__floatdidf(a)); }

float __floatunsisf(unsigned a) {
    return __truncdfsf2(__floatunsidf(a));
}

float __floatundisf(unsigned long a) {
    return __truncdfsf2(__floatundidf(a));
}

double __extendsfdf2(float a) {
    uint32_t u = ((ml_fu_t){.f = a}).u;
    int s, e;
    uint32_t m;
    if (((u >> 23) & 0xFF) == 0xFF) {
        if (u & 0x7FFFFF) return (ml_du_t){.u = ML_D_NAN}.d;
        return (ml_du_t){.u = ((uint64_t)(u >> 31) << 63) | ML_D_INF}
            .d;
    }
    ml_unpack_f(u, &s, &e, &m);
    return (ml_du_t){.u = ml_pack_d(s, e, ((uint64_t)m) << (55 - 26),
                                    0)}
        .d;
}

float __truncdfsf2(double a) {
    uint64_t u = ((ml_du_t){.d = a}).u;
    int s, exp;
    uint64_t m;
    if (((u >> 52) & 0x7FF) == 0x7FF) {
        if (u & 0xFFFFFFFFFFFFFull)
            return (ml_fu_t){.u = 0x7FC00000u}.f;
        return (ml_fu_t){.u = ((uint32_t)(u >> 63) << 31) |
                              0x7F800000u}
            .f;
    }
    ml_unpack_d(u, &s, &exp, &m);
    return (ml_fu_t){.u = ml_pack_f(s, exp,
                                    (uint32_t)(m >> (52 - 26)),
                                    ml_mode())}
        .f;
}

#endif /* LIBC_SOFTFLOAT_FLOAT_H */
