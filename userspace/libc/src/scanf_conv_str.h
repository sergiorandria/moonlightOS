/*
 * scanf_conv_str.h - character, string and scanset conversions.
 *
 * Verbatim split from scanf.c; included only by scanf.c in the libc
 * single-TU build.  * Code fragment of ml_scan; included only by scanf.c in order
 * after scanf_engine.h has opened the function and loop.
 */
#ifndef LIBC_SCANF_CONV_STR_H
#define LIBC_SCANF_CONV_STR_H

                if (spec == 'c') {
                    int w = width ? width : 1, i;
                    if (len == 3) {
                        /* %lc: w multibyte chars -> wchar_t (UTF-8). */
                        wchar_t *wp = suppress ? 0 : va_arg(ap, wchar_t *);
                        int nw = 0;
                        for (i = 0; i < w; i++) {
                            char mb[4];
                            int nread = 0, c, k;
                            size_t r;
                            mbstate_t st;
                            memset(&st, 0, sizeof(st));
                            for (k = 0; k < 4; k++) {
                                c = ml_in_getc(in);
                                if (c == EOF) break;
                                mb[nread++] = (char)c;
                                r = mbrtowc(0, mb, (size_t)nread, &st);
                                if (r == (size_t)-2) continue;
                                break;
                            }
                            if (nread == 0) break;
                            r = mbrtowc(0, mb, (size_t)nread, &st);
                            if (r == (size_t)-1 || r == (size_t)-2) {
                                for (k = nread - 1; k >= 0; k--)
                                    ml_in_ungetc((unsigned char)mb[k],
                                                 in);
                                break;
                            }
                            for (k = nread - 1; k >= (int)r; k--)
                                ml_in_ungetc((unsigned char)mb[k], in);
                            if (!suppress) {
                                mbstate_t st2;
                                memset(&st2, 0, sizeof(st2));
                                mbrtowc(&wp[nw], mb, r, &st2);
                            }
                            nw++;
                        }
                        if (nw == 0) break;
                        if (!suppress) assigned++;
                        continue;
                    }
                    {
                        char *p = suppress ? 0 : va_arg(ap, char *);
                        for (i = 0; i < w; i++) {
                            int c = ml_in_getc(in);
                            if (c == EOF) break;
                            if (!suppress) p[i] = (char)c;
                        }
                        if (i == 0) break; /* nothing at all */
                        if (i < w) {
                            /* Short read: input failure (consumed kept). */
                            if (!suppress) assigned++;
                            break;
                        }
                        if (!suppress) assigned++;
                        continue;
                    }
                }
                if (spec == 's' || spec == '[') {
                    int i = 0, invert = 0;
                    char set[257];
                    int nset = 0;
                    if (spec == '[') {
                        /* Parse the scanset from the FORMAT (fmt already
                         * past '['). */
                        if (*fmt == '^') {
                            invert = 1;
                            fmt++;
                        }
                        if (*fmt == ']') {
                            set[nset++] = ']';
                            fmt++;
                        }
                        while (*fmt && *fmt != ']') {
                            if (fmt[0] == '-' && nset > 0 && fmt[1] &&
                                fmt[1] != ']' &&
                                (unsigned char)set[nset - 1] <=
                                    (unsigned char)fmt[1]) {
                                char lo = set[--nset], hi = fmt[1];
                                for (; lo <= hi && nset < 256; lo++)
                                    set[nset++] = lo;
                                fmt += 2;
                            } else {
                                if (nset < 256) set[nset++] = *fmt;
                                fmt++;
                            }
                        }
                        if (*fmt == ']') fmt++;
                        else break; /* unterminated scanset: stop */
                    }
                    if (len == 3) {
                        /* %ls: wide string via mbrtowc. */
                        wchar_t *wp = suppress ? 0 : va_arg(ap, wchar_t *);
                        int nw = 0;
                        mbstate_t st;
                        memset(&st, 0, sizeof(st));
                        for (;;) {
                            char mb[4];
                            int nread = 0, c;
                            size_t r;
                            if (width && nw >= width) break;
                            for (i = 0; i < 4; i++) {
                                c = ml_in_getc(in);
                                if (c == EOF) break;
                                if (spec == 's' && isspace(c)) {
                                    ml_in_ungetc(c, in);
                                    c = EOF;
                                    break;
                                }
                                mb[nread++] = (char)c;
                                r = mbrtowc(0, mb, (size_t)nread, &st);
                                if (r == (size_t)-2) continue;
                                break;
                            }
                            if (nread == 0) break;
                            r = mbrtowc(0, mb, (size_t)nread, &st);
                            if (r == (size_t)-1 || r == (size_t)-2) {
                                /* Invalid sequence ends the item;
                                 * push the bytes back. */
                                for (i = nread - 1; i >= 0; i--)
                                    ml_in_ungetc((unsigned char)mb[i],
                                                 in);
                                break;
                            }
                            for (i = nread - 1; i >= (int)r; i--)
                                ml_in_ungetc((unsigned char)mb[i], in);
                            {
                                wchar_t wc;
                                mbstate_t st2;
                                memset(&st2, 0, sizeof(st2));
                                mbrtowc(&wc, mb, r, &st2);
                                if (!suppress) wp[nw] = wc;
                            }
                            nw++;
                        }
                        if (nw == 0) break;
                        if (!suppress) {
                            wp[nw] = 0;
                            assigned++;
                        }
                        continue;
                    }
                    {
                        char *p = suppress ? 0 : va_arg(ap, char *);
                        for (;;) {
                            int c;
                            if (width && i >= width) break;
                            c = ml_in_getc(in);
                            if (c == EOF) break;
                            if (spec == 's') {
                                if (isspace(c)) {
                                    ml_in_ungetc(c, in);
                                    break;
                                }
                            } else {
                                int k, hit = 0;
                                for (k = 0; k < nset; k++)
                                    if (c == (unsigned char)set[k]) {
                                        hit = 1;
                                        break;
                                    }
                                if (invert) hit = !hit;
                                if (!hit) {
                                    ml_in_ungetc(c, in);
                                    break;
                                }
                            }
                            /* Uncapped %s trusts the caller buffer
                             * (standard semantics, like glibc). */
                            if (!suppress) p[i] = (char)c;
                            i++;
                        }
                        if (i == 0) break; /* empty item */
                        if (!suppress) {
                            p[i] = '\0';
                            assigned++;
                        }
                        continue;
                    }
                }

#endif /* LIBC_SCANF_CONV_STR_H */
