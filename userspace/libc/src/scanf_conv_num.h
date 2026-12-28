/*
 * scanf_conv_num.h - integer and floating-point conversions and engine exit.
 *
 * Verbatim split from scanf.c; included only by scanf.c in the libc
 * single-TU build.  * Code fragment of ml_scan; included only by scanf.c in order
 * after scanf_engine.h has opened the function and loop.
 */
#ifndef LIBC_SCANF_CONV_NUM_H
#define LIBC_SCANF_CONV_NUM_H

                if (spec == 'd' || spec == 'i' || spec == 'u' ||
                    spec == 'o' || spec == 'x' || spec == 'X' ||
                    spec == 'p') {
                    int base = 10, is_i = 0, tl;
                    int is_unsigned =
                        (spec == 'u' || spec == 'o' || spec == 'x' ||
                         spec == 'X' || spec == 'p');
                    if (spec == 'i') is_i = 1;
                    else if (spec == 'o') base = 8;
                    else if (spec == 'x' || spec == 'X' || spec == 'p')
                        base = 16;
                    tl = ml_tok_int(in, base, is_i || spec == 'p', tok);
                    if (tl == 0) break;
                    if (spec == 'p') {
                        void **pp =
                            suppress ? 0 : va_arg(ap, void **);
                        unsigned long long v =
                            strtoull(tok, 0, base);
                        if (!suppress) {
                            *pp = (void *)(uintptr_t)v;
                            assigned++;
                        }
                        continue;
                    }
                    if (is_unsigned) {
                        unsigned long long v =
                            strtoull(tok, 0, base);
                        if (!suppress) {
                            if (len == 1)
                                *va_arg(ap, unsigned char *) =
                                    (unsigned char)v;
                            else if (len == 2)
                                *va_arg(ap, unsigned short *) =
                                    (unsigned short)v;
                            else if (len == 3)
                                *va_arg(ap, unsigned long *) =
                                    (unsigned long)v;
                            else if (len == 4)
                                *va_arg(ap, unsigned long long *) = v;
                            else if (len == 5)
                                *va_arg(ap, uintmax_t *) =
                                    (uintmax_t)v;
                            else if (len == 6)
                                *va_arg(ap, size_t *) = (size_t)v;
                            else if (len == 7)
                                *va_arg(ap, ptrdiff_t *) =
                                    (ptrdiff_t)v;
                            else
                                *va_arg(ap, unsigned *) = (unsigned)v;
                            assigned++;
                        }
                    } else {
                        /* %i tokens carry their own base prefix
                         * ("077", "0x10"): convert with base 0 so
                         * strtoll auto-detects (else "077" reads 77). */
                        long long v = strtoll(tok, 0, is_i ? 0 : base);
                        if (!suppress) {
                            if (len == 1)
                                *va_arg(ap, signed char *) =
                                    (signed char)v;
                            else if (len == 2)
                                *va_arg(ap, short *) = (short)v;
                            else if (len == 3)
                                *va_arg(ap, long *) = (long)v;
                            else if (len == 4)
                                *va_arg(ap, long long *) = v;
                            else if (len == 5)
                                *va_arg(ap, intmax_t *) = (intmax_t)v;
                            else if (len == 6)
                                *va_arg(ap, ssize_t *) = (ssize_t)v;
                            else if (len == 7)
                                *va_arg(ap, ptrdiff_t *) =
                                    (ptrdiff_t)v;
                            else
                                *va_arg(ap, int *) = (int)v;
                            assigned++;
                        }
                    }
                    continue;
                }
                if (spec == 'f' || spec == 'F' || spec == 'e' ||
                    spec == 'E' || spec == 'g' || spec == 'G' ||
                    spec == 'a' || spec == 'A') {
                    int tl = ml_tok_float(
                        in, spec == 'a' || spec == 'A', tok);
                    double v;
                    if (tl == 0) break;
                    v = strtod(tok, 0);
                    if (!suppress) {
                        /* C: %f/%e/%g (and %lf) all take double*;
                         * only %Lf takes long double* (no float*
                         * form exists for scanf). */
                        if (len == 8)
                            *va_arg(ap, long double *) =
                                (long double)v;
                        else
                            *va_arg(ap, double *) = v;
                        assigned++;
                    }
                    continue;
                }
                /* Unknown specifier: stop (never consume). */
                break;
            }
            (void)suppress;
            break;
        }
    }
    if (assigned == 0 && in->failed) {
        /* Input failure before any conversion: EOF (errno untouched;
         * feof/ferror tell the story). */
        return EOF;
    }
    return assigned;
}

#endif /* LIBC_SCANF_CONV_NUM_H */
