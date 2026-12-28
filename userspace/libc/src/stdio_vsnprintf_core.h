/*
 * stdio_vsnprintf_core.h - formatted-output core helpers (integers and floating point).
 *
 * Verbatim split from stdio.c; included only by stdio.c in the libc
 * single-TU build. Not standalone: shares FILE internals and helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDIO_VSNPRINTF_CORE_H
#define LIBC_STDIO_VSNPRINTF_CORE_H

/* ---- vsnprintf ---- */

typedef struct {
    char *buf;
    size_t cap; /* includes NUL */
    size_t len; /* chars that would be written (excl NUL) */
} __ML_OUT;

static void __ml_emit(__ML_OUT *o, char c) {
    if (o->len + 1 < o->cap) o->buf[o->len] = c;
    o->len++;
}

static void __ml_emitn(__ML_OUT *o, const char *s, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) __ml_emit(o, s[i]);
}

static size_t __ml_num(__ML_OUT *o, unsigned long long v, int base,
                       const char *digits, int width, int prec, int flags) {
    char tmp[64];
    int n = 0, neg = 0, i, pad, zeros, signlen, plen = 0;
    unsigned long long orig = v;
    if ((flags & 32) && base == 10) {
        /* signed */
        if ((long long)v < 0) {
            neg = 1;
            v = (unsigned long long)(-(long long)v);
        }
    }
    if (v == 0) {
        /* An explicit zero precision prints no digits for value 0. */
        if (prec != 0) tmp[n++] = '0';
    } else {
        while (v > 0 && n < 63) {
            tmp[n++] = digits[v % (unsigned)base];
            v /= (unsigned)base;
        }
    }
    /* '#' (flags & 4): octal gains a leading 0, hex gains 0x/0X when
     * nonzero. Both count toward width and may raise the precision. */
    if (flags & 4) {
        if (base == 8) {
            if (n == 0 || tmp[n - 1] != '0') tmp[n++] = '0';
        } else if (base == 16 && orig != 0) {
            plen = 2;
        }
    }
    zeros = prec > n ? prec - n : 0;
    signlen = neg || (flags & 8) || ((flags & 16) && !(flags & 8)) ? 1 : 0;
    pad = width - signlen - plen - n - zeros;
    if (pad < 0) pad = 0;
    /* An explicit precision disables the '0' flag for integers (C99
     * 7.19.6.1); the zero flag then pads digits rather than spaces. */
    if (!(flags & 1) && (flags & 2) && prec < 0) {
        zeros += pad;
        pad = 0;
    }
    if (!(flags & 1))
        for (i = 0; i < pad; i++) __ml_emit(o, ' ');
    if (neg) __ml_emit(o, '-');
    else if (flags & 8) __ml_emit(o, '+');
    else if (flags & 16) __ml_emit(o, ' ');
    if (plen) {
        __ml_emit(o, '0');
        __ml_emit(o, digits[10] == 'A' ? 'X' : 'x');
    }
    for (i = 0; i < zeros; i++) __ml_emit(o, '0');
    for (i = n - 1; i >= 0; i--) __ml_emit(o, tmp[i]);
    if (flags & 1)
        for (i = 0; i < pad; i++) __ml_emit(o, ' ');
    return o->len;
}

/* ---- floating point output (%f %e %g %a) ----
 * Digits come from the normalized mantissa (repeated x10+floor),
 * ~1ulp per step; one extra digit + sticky implements round-half-even.
 * flags: 1 left, 2 zero, 4 alt, 8 sign-always, 16 space. */

static void ml_fp_digits(double m, char *dig, int ndig, int *extra,
                         int *sticky) {
    int i;
    for (i = 0; i < ndig; i++) {
        int d = (int)m;
        if (d < 0) d = 0;
        if (d > 9) d = 9;
        dig[i] = (char)('0' + d);
        m = (m - d) * 10.0;
    }
    {
        int d = (int)m;
        if (d < 0) d = 0;
        if (d > 9) d = 9;
        *extra = d;
        *sticky = (m - d) > 0.0;
    }
}

/* Round dig[0,ndig) using extra+sticky (half-even). Carry may produce
 * a leading '10...'; returns 1 then (caller shifts, bumps exponent). */
static int ml_fp_round(char *dig, int ndig, int extra, int sticky) {
    int i;
    if (extra < 5 || (extra == 5 && !sticky && ((dig[ndig - 1] - '0') % 2 == 0)))
        return 0;
    if (extra > 5 || sticky || ((dig[ndig - 1] - '0') % 2 == 1)) {
        for (i = ndig - 1; i >= 0; i--) {
            if (dig[i] != '9') {
                dig[i]++;
                return 0;
            }
            dig[i] = '0';
        }
        return 1;
    }
    return 0;
}

static void ml_fp_pad_emit(__ML_OUT *o, const char *sign, const char *body,
                           size_t bodylen, int width, int flags,
                           int zero_ok) {
    int slen = sign && *sign ? 1 : 0;
    int pad = width - slen - (int)bodylen;
    int i;
    if (pad < 0) pad = 0;
    if (!(flags & 1) && !(flags & 2)) {
        for (i = 0; i < pad; i++) __ml_emit(o, ' ');
    }
    if (slen) __ml_emit(o, *sign);
    if (!(flags & 1) && (flags & 2) && zero_ok) {
        for (i = 0; i < pad; i++) __ml_emit(o, '0');
    }
    __ml_emitn(o, body, bodylen);
    if (flags & 1) {
        for (i = 0; i < pad; i++) __ml_emit(o, ' ');
    }
}

/* Scientific body: d.dddde±XX (ndig fractional digits). */
static void ml_fp_scientific(__ML_OUT *o, double v, int ndig, int width,
                             int flags, int upper, long exp10) {
    char body[400];
    size_t bl = 0;
    int i, extra, sticky, neg = signbit(v) ? 1 : 0;
    char signch = 0;
    double m;
    if (neg) {
        signch = '-';
        v = -v;
    } else if (flags & 8) {
        signch = '+';
    } else if (flags & 16) {
        signch = ' ';
    }
    /* Normalize m into [1,10). */
    m = v / pow(10.0, (double)exp10);
    if (m >= 10.0) {
        m /= 10.0;
        exp10++;
    } else if (m < 1.0 && m > 0.0) {
        m *= 10.0;
        exp10--;
    }
    {
        char dig[64];
        if (ndig > 60) ndig = 60;
        ml_fp_digits(m, dig, ndig + 1, &extra, &sticky);
        if (ml_fp_round(dig, ndig + 1, extra, sticky)) {
            /* 9.99.. rounded to 10.0: shift. */
            exp10++;
            dig[0] = '1';
            for (i = 1; i <= ndig; i++) dig[i] = '0';
        }
        body[bl++] = dig[0];
        if (ndig > 0 || (flags & 4)) body[bl++] = '.';
        for (i = 1; i <= ndig; i++) body[bl++] = dig[i];
    }
    body[bl++] = upper ? 'E' : 'e';
    {
        char eb[32];
        int el = 0;
        long e = exp10;
        char esign = '+';
        if (e < 0) {
            esign = '-';
            e = -e;
        }
        do {
            eb[el++] = (char)('0' + e % 10);
            e /= 10;
        } while (e > 0);
        body[bl++] = esign;
        while (el < 2) {
            body[bl++] = '0';
            el++;
        }
        while (el > 0) body[bl++] = eb[--el];
    }
    {
        char sign[2] = {signch, '\0'};
        ml_fp_pad_emit(o, signch ? sign : 0, body, bl, width, flags, 1);
    }
}

static void ml_fp_format(__ML_OUT *o, double v, int spec, int width,
                         int prec, int flags) {
    int upper = (spec == 'F' || spec == 'E' || spec == 'G' || spec == 'A');
    int neg = signbit(v) ? 1 : 0;
    char sign[2] = {0, '\0'};
    if (isnan(v)) {
        const char *t = upper ? "NAN" : "nan";
        if (neg) sign[0] = '-';
        else if (flags & 8) sign[0] = '+';
        else if (flags & 16) sign[0] = ' ';
        ml_fp_pad_emit(o, sign[0] ? sign : 0, t, 3, width, flags, 0);
        return;
    }
    if (isinf(v)) {
        const char *t = upper ? "INF" : "inf";
        if (neg) sign[0] = '-';
        else if (flags & 8) sign[0] = '+';
        else if (flags & 16) sign[0] = ' ';
        ml_fp_pad_emit(o, sign[0] ? sign : 0, t, 3, width, flags, 0);
        return;
    }
    if (spec == 'a' || spec == 'A') {
        /* Hex float: 0xh.hhhhp±d (exact with default precision). */
        char body[64];
        size_t bl = 0;
        int e = 0, i, ndig = prec >= 0 ? prec : 13;
        double m;
        const char *dig = upper ? "0123456789ABCDEF"
                                : "0123456789abcdef";
        if (neg) {
            sign[0] = '-';
            v = -v;
        } else if (flags & 8) {
            sign[0] = '+';
        } else if (flags & 16) {
            sign[0] = ' ';
        }
        if (v == 0.0) {
            body[bl++] = '0';
            body[bl++] = 'x';
            body[bl++] = '0';
            if (ndig > 0 || (flags & 4)) {
                body[bl++] = '.';
                for (i = 0; i < ndig && bl < sizeof(body) - 8; i++)
                    body[bl++] = '0';
            }
            body[bl++] = upper ? 'P' : 'p';
            body[bl++] = '+';
            body[bl++] = '0';
        } else {
            m = frexp(v, &e);
            m *= 2.0;
            e -= 1; /* m in [1,2) */
            if (ndig > 40) ndig = 40;
            body[bl++] = '0';
            body[bl++] = 'x';
            body[bl++] = dig[(int)m];
            m -= (int)m;
            if (ndig > 0 || (flags & 4)) {
                body[bl++] = '.';
                for (i = 0; i < ndig && bl < sizeof(body) - 8; i++) {
                    m *= 16.0;
                    body[bl++] = dig[(int)m];
                    m -= (int)m;
                }
            }
            body[bl++] = upper ? 'P' : 'p';
            if (e < 0) {
                body[bl++] = '-';
                e = -e;
            } else {
                body[bl++] = '+';
            }
            {
                char eb[32];
                int el = 0;
                do {
                    eb[el++] = (char)('0' + e % 10);
                    e /= 10;
                } while (e > 0);
                while (el--) body[bl++] = eb[el];
            }
        }
        ml_fp_pad_emit(o, sign[0] ? sign : 0, body, bl, width, flags, 0);
        return;
    }
    {
        double av = neg ? -v : v;
        long e10 = 0;
        if (neg) sign[0] = '-';
        else if (flags & 8) sign[0] = '+';
        else if (flags & 16) sign[0] = ' ';
        if (av != 0.0) e10 = (long)floor(log10(av));
        if (spec == 'f' || spec == 'F') {
            int p = prec >= 0 ? prec : 6, i;
            /* Digits: (e10+1) int + p frac (plus one extra). */
            long nint = e10 + 1;
            char dig[420];
            int ndig, extra, sticky;
            char body[440];
            size_t bl = 0;
            if (nint < 0) nint = 0;
            ndig = (int)(nint + p + 1);
            if (ndig < 1) ndig = 1;
            if (ndig > 400) ndig = 400;
            {
                double m = av / pow(10.0, (double)e10);
                if (e10 < -310) m = 0.0; /* underflow: all zeros */
                ml_fp_digits(m, dig, ndig, &extra, &sticky);
                if (ml_fp_round(dig, ndig, extra, sticky)) {
                    /* 9.99.. -> 10.0: exponent grows. */
                    e10++;
                    nint++;
                    dig[0] = '1';
                    for (i = 1; i < ndig; i++) dig[i] = '0';
                }
            }
            if (nint == 0) {
                body[bl++] = '0';
            } else {
                for (i = 0; i < nint && i < ndig; i++)
                    body[bl++] = dig[i];
                for (; i < nint; i++) body[bl++] = '0';
            }
            if (p > 0 || (flags & 4)) body[bl++] = '.';
            for (i = 0; i < p; i++) {
                long idx = nint + i;
                body[bl++] = (idx >= 0 && idx < ndig) ? dig[idx] : '0';
            }
            ml_fp_pad_emit(o, sign[0] ? sign : 0, body, bl, width,
                           flags, 1);
            return;
        }
        if (spec == 'e' || spec == 'E') {
            int p = prec >= 0 ? prec : 6;
            ml_fp_scientific(o, v, p, width, flags, upper, e10);
            return;
        }
        /* %g/%G: significant digits, %e iff exp < -4 or >= prec. */
        {
            int p = prec > 0 ? prec : (prec == 0 ? 1 : 6);
            char dig[64];
            int extra, sticky, i, use_e;
            long xs = e10;
            double m = av == 0.0 ? 0.0 : av / pow(10.0, (double)e10);
            use_e = (xs < -4 || xs >= p);
            if (av == 0.0) {
                /* Zeros: %g prints "0". */
                char body[64];
                size_t bl = 0;
                body[bl++] = '0';
                if (flags & 4) {
                    body[bl++] = '.';
                    for (i = 1; i < p && bl < sizeof(body); i++)
                        body[bl++] = '0';
                }
                ml_fp_pad_emit(o, sign[0] ? sign : 0, body, bl, width,
                               flags, 1);
                return;
            }
            ml_fp_digits(m, dig, p + 1, &extra, &sticky);
            if (ml_fp_round(dig, p + 1, extra, sticky)) {
                xs++;
                dig[0] = '1';
                for (i = 1; i <= p; i++) dig[i] = '0';
                use_e = (xs < -4 || xs >= p);
            }
            if (use_e) {
                /* Compact scientific form below (zeros stripped);
                 * nothing to emit here yet. */
            }
            /* Compact decimal or scientific form, zeros stripped. */
            {
                char body[128];
                size_t bl = 0;
                if (use_e) {
                    int dec = p - 1;
                    body[bl++] = dig[0];
                    /* Strip. */
                    while (dec > 0 && dig[dec] == '0') dec--;
                    if (dec > 0 || (flags & 4)) {
                        body[bl++] = '.';
                        for (i = 1; i <= dec; i++) body[bl++] = dig[i];
                        if ((flags & 4))
                            for (; i < p; i++) body[bl++] = '0';
                    }
                    body[bl++] = upper ? 'E' : 'e';
                    {
                        char eb[32];
                        int el = 0;
                        long ex = xs < 0 ? -xs : xs;
                        body[bl++] = xs < 0 ? '-' : '+';
                        do {
                            eb[el++] = (char)('0' + ex % 10);
                            ex /= 10;
                        } while (ex > 0);
                        while (el < 2) {
                            body[bl++] = '0';
                            el++;
                        }
                        while (el > 0) body[bl++] = eb[--el];
                    }
                } else {
                    /* Fixed with point after xs+1 digits. */
                    char all[80];
                    int k;
                    for (k = 0; k < p; k++) all[k] = dig[k];
                    if (xs >= 0) {
                        for (k = 0; k <= xs && k < p; k++)
                            body[bl++] = all[k];
                        for (; k <= xs; k++) body[bl++] = '0';
                        {
                            int fstart = (int)(xs + 1), fend = p;
                            while (fend > fstart &&
                                   all[fend - 1] == '0' &&
                                   !(flags & 4))
                                fend--;
                            if (fend > fstart || (flags & 4)) {
                                body[bl++] = '.';
                                for (k = fstart; k < fend; k++)
                                    body[bl++] = all[k];
                                if (flags & 4)
                                    for (; k < p; k++)
                                        body[bl++] = '0';
                            }
                        }
                    } else {
                        body[bl++] = '0';
                        body[bl++] = '.';
                        for (k = 0; k < -xs - 1; k++) body[bl++] = '0';
                        {
                            int fend = p;
                            while (fend > 0 && all[fend - 1] == '0' &&
                                   !(flags & 4))
                                fend--;
                            for (k = 0; k < fend; k++)
                                body[bl++] = all[k];
                            if (flags & 4)
                                for (; k < p; k++) body[bl++] = '0';
                            if (fend == 0 && !(flags & 4)) {
                                /* "0." with nothing: drop the point. */
                                bl -= 1;
                            }
                        }
                    }
                }
                ml_fp_pad_emit(o, sign[0] ? sign : 0, body, bl, width,
                               flags, 1);
                return;
            }
        }
    }
}

#endif /* LIBC_STDIO_VSNPRINTF_CORE_H */
