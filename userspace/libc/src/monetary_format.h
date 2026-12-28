/*
 * monetary_format.h - strfmon format parsing, padding and result handling.
 *
 * Verbatim split from monetary.c; included only by monetary.c in
 * the libc single-TU build. Not standalone: shares output helpers
 * and money-body formatter defined in earlier unity headers.
 */
#ifndef LIBC_MONETARY_FORMAT_H
#define LIBC_MONETARY_FORMAT_H

ssize_t strfmon(char *s, size_t n, const char *fmt, ...) {
    va_list ap;
    size_t o = 0;
    int total = 0;
    va_start(ap, fmt);
    while (*fmt) {
        if (*fmt != '%') {
            ml_putc(s, n, &o, *fmt++);
            total++;
            continue;
        }
        fmt++;
        if (*fmt == '%') {
            ml_putc(s, n, &o, '%');
            fmt++;
            total++;
            continue;
        }
        {
            char fill = ' ';
            int no_group = 0, no_sym = 0, neg_paren = 0, pos_sign = 0;
            int left = 0, width = -1, prec = -1;
            int intl = 0;
            char tmp[160];
            int blen, pad, i;
            /* flags */
            for (;;) {
                if (*fmt == '=') {
                    fmt++;
                    fill = *fmt ? *fmt++ : ' ';
                } else if (*fmt == '^') {
                    fmt++;
                    no_group = 1;
                } else if (*fmt == '+') {
                    fmt++;
                    if (*fmt == '(') {
                        fmt++;
                        neg_paren = 1;
                    } else {
                        pos_sign = '+';
                    }
                } else if (*fmt == ' ') {
                    fmt++;
                    if (!pos_sign) pos_sign = ' ';
                } else if (*fmt == '-') {
                    fmt++;
                    left = 1;
                } else if (*fmt == '!') {
                    fmt++;
                    no_sym = 1;
                } else if (*fmt == '(') {
                    fmt++;
                    neg_paren = 1;
                } else {
                    break;
                }
            }
            /* field width */
            if (*fmt >= '0' && *fmt <= '9') {
                width = 0;
                while (*fmt >= '0' && *fmt <= '9')
                    width = width * 10 + (*fmt++ - '0');
            }
            /* left precision "#n" (ignored: kept for parse compat) */
            if (*fmt == '#') {
                fmt++;
                while (*fmt >= '0' && *fmt <= '9') fmt++;
            }
            /* precision */
            if (*fmt == '.') {
                fmt++;
                prec = 0;
                while (*fmt >= '0' && *fmt <= '9')
                    prec = prec * 10 + (*fmt++ - '0');
            }
            intl = (*fmt == 'i');
            if (*fmt == 'i' || *fmt == 'n') fmt++;
            else {
                errno = EINVAL;
                va_end(ap);
                return -1;
            }
            {
                double v = va_arg(ap, double);
                blen = ml_money_body(tmp, sizeof(tmp), v, intl, no_sym,
                                     no_group, prec, neg_paren, pos_sign);
            }
            pad = (width > blen) ? (width - blen) : 0;
            total += blen + pad;
            if (!left) {
                for (i = 0; i < pad; i++) ml_putc(s, n, &o, fill);
            }
            ml_puts(s, n, &o, tmp);
            if (left) {
                for (i = 0; i < pad; i++) ml_putc(s, n, &o, fill);
            }
        }
    }
    va_end(ap);
    if (n > 0) {
        if (o < n) s[o] = '\0';
        else s[n - 1] = '\0';
    }
    /* strfmon returns chars that would have been written (excl NUL). */
    if (n > 0 && (size_t)total >= n) {
        errno = E2BIG;
        return -1;
    }
    (void)total;
    return (ssize_t)o;
}

#endif /* LIBC_MONETARY_FORMAT_H */
