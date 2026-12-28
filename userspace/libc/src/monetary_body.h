/*
 * monetary_body.h - rounded, grouped and signed money body formatting.
 *
 * Verbatim split from monetary.c; included only by monetary.c in
 * the libc single-TU build. Not standalone: shares output helpers
 * and money-body formatter defined in earlier unity headers.
 */
#ifndef LIBC_MONETARY_BODY_H
#define LIBC_MONETARY_BODY_H

/* Format one value into tmp (no width/pad yet). Returns length. */
static int ml_money_body(char *tmp, size_t cap, double v, int intl,
                         int no_sym, int no_group, int prec, int neg_paren,
                         int pos_sign) {
    struct lconv *lc = localeconv();
    const char *sym = (lc && lc->currency_symbol) ? lc->currency_symbol : "";
    const char *psign = (lc && lc->positive_sign) ? lc->positive_sign : "";
    const char *nsign = (lc && lc->negative_sign) ? lc->negative_sign : "-";
    char num[96];
    int neg = signbit(v) && v != 0.0;
    double av = neg ? -v : v;
    long long scaled, ip;
    int frac, i, len = 0, dot = 0;
    char ibuf[64];
    int ilen = 0, gi = 0;

    if (intl && sym && sym[0] == '\0') sym = "USD ";
    if (prec < 0) {
        int fd = lc ? (int)lc->frac_digits : 127;
        if (fd < 0 || fd > 9) fd = 2;
        prec = fd;
    }
    if (prec > 9) prec = 9;
    {
        double p = 1.0;
        int k;
        for (k = 0; k < prec; k++) p *= 10.0;
        scaled = llround(av * p);
    }
    {
        double p = 1.0;
        int k;
        for (k = 0; k < prec; k++) p *= 10.0;
        ip = (long long)(scaled / (long long)p);
        frac = (int)(scaled % (long long)p);
        if (frac < 0) frac = -frac;
    }
    /* Integer part with grouping. */
    if (ip == 0) {
        ibuf[ilen++] = '0';
    } else {
        char rev[64];
        int rn = 0;
        long long t = ip < 0 ? -ip : ip;
        while (t > 0) {
            if (!no_group && rn > 0 && (rn % 3) == 0) rev[rn++] = ',';
            rev[rn++] = (char)('0' + (t % 10));
            t /= 10;
        }
        while (rn > 0) ibuf[ilen++] = rev[--rn];
    }
    ibuf[ilen] = '\0';
    (void)gi;

    /* sign / paren / symbol layout (C locale: symbol prefix). */
    if (neg && neg_paren) {
        num[len++] = '(';
    } else if (neg) {
        const char *s = nsign[0] ? nsign : "-";
        while (*s && len < (int)sizeof(num) - 1) num[len++] = *s++;
    } else if (pos_sign == '+') {
        const char *s = psign[0] ? psign : "+";
        while (*s && len < (int)sizeof(num) - 1) num[len++] = *s++;
    } else if (pos_sign == ' ') {
        if (len < (int)sizeof(num) - 1) num[len++] = ' ';
    }
    if (!no_sym) {
        const char *s = sym;
        if (intl && sym[0] && sym[strlen(sym) - 1] != ' ') {
            while (*s && len < (int)sizeof(num) - 2) num[len++] = *s++;
            if (len < (int)sizeof(num) - 1) num[len++] = ' ';
        } else {
            while (*s && len < (int)sizeof(num) - 1) num[len++] = *s++;
        }
    }
    for (i = 0; ibuf[i] && len < (int)sizeof(num) - 1; i++)
        num[len++] = ibuf[i];
    if (prec > 0 && len < (int)sizeof(num) - 1) {
        num[len++] = '.';
        dot = 1;
        {
            double p = 1.0;
            int k;
            for (k = 1; k < prec; k++) p *= 10.0;
            for (k = prec - 1; k >= 0; k--) {
                int d;
                if (p >= 1.0) d = (int)((frac / (int)p) % 10);
                else d = frac % 10;
                num[len++] = (char)('0' + d);
                if (len >= (int)sizeof(num) - 1) break;
                if (p >= 10.0) p /= 10.0;
                else p = 0;
            }
        }
    }
    (void)dot;
    if (neg && neg_paren && len < (int)sizeof(num) - 1) num[len++] = ')';
    num[len] = '\0';
    {
        size_t n = strlen(num);
        if (n + 1 > cap) n = cap - 1;
        memcpy(tmp, num, n);
        tmp[n] = '\0';
        return (int)strlen(num);
    }
}

#endif /* LIBC_MONETARY_BODY_H */
