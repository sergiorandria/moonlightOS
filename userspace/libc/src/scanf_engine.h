/*
 * scanf_engine.h - shared scan engine directive and width parsing.
 *
 * Verbatim split from scanf.c; included only by scanf.c in the libc
 * single-TU build.  * Not standalone: shares the input cursor, tokenizers and scan
 * engine defined in earlier unity headers.
 */
#ifndef LIBC_SCANF_ENGINE_H
#define LIBC_SCANF_ENGINE_H

/* ---- the engine ---- */

static int ml_scan(ML_IN *in, const char *fmt, va_list ap) {
    int assigned = 0;
    while (*fmt) {
        if (isspace((unsigned char)*fmt)) {
            ml_in_skipws(in);
            fmt++;
            continue;
        }
        if (*fmt != '%') {
            int c = ml_in_getc(in);
            if (c == EOF || c != (unsigned char)*fmt) {
                if (c != EOF) ml_in_ungetc(c, in);
                break; /* literal mismatch */
            }
            fmt++;
            continue;
        }
        fmt++; /* conversion */
        {
            int suppress = 0, width = 0, len = 0; /* 1 hh 2 h 3 l 4 ll 5 j 6 z 7 t 8 L */
            if (*fmt == '*') {
                suppress = 1;
                fmt++;
            }
            while (isdigit((unsigned char)*fmt)) {
                width = width * 10 + (*fmt - '0');
                fmt++;
            }
            if (*fmt == 'h') {
                fmt++;
                len = 2;
                if (*fmt == 'h') {
                    fmt++;
                    len = 1;
                }
            } else if (*fmt == 'l') {
                fmt++;
                len = 3;
                if (*fmt == 'l') {
                    fmt++;
                    len = 4;
                }
            } else if (*fmt == 'j') {
                fmt++;
                len = 5;
            } else if (*fmt == 'z') {
                fmt++;
                len = 6;
            } else if (*fmt == 't') {
                fmt++;
                len = 7;
            } else if (*fmt == 'L') {
                fmt++;
                len = 8;
            }
            {
                char spec = *fmt ? *fmt : '\0';
                char tok[ML_TOKN];
                int fwidth;
                if (spec == '\0') break;
                fmt++;
                if (spec == '%') {
                    int c;
                    ml_in_skipws(in);
                    c = ml_in_getc(in);
                    if (c != '%') {
                        if (c != EOF) ml_in_ungetc(c, in);
                        break;
                    }
                    continue;
                }
                if (spec == 'n') {
                    /* Consumed count (never fails, never counts). */
                    if (!suppress) {
                        int *p = va_arg(ap, int *);
                        *p = (int)in->consumed;
                    }
                    continue;
                }
                if (spec != 'c' && spec != '[') ml_in_skipws(in);
                fwidth = width ? width : ML_TOKN - 1;
                if (fwidth > ML_TOKN - 1) fwidth = ML_TOKN - 1;

#endif /* LIBC_SCANF_ENGINE_H */
