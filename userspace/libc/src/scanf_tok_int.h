/*
 * scanf_tok_int.h - bounded integer token extraction.
 *
 * Verbatim split from scanf.c; included only by scanf.c in the libc
 * single-TU build.  * Not standalone: shares the input cursor, tokenizers and scan
 * engine defined in earlier unity headers.
 */
#ifndef LIBC_SCANF_TOK_INT_H
#define LIBC_SCANF_TOK_INT_H

/* ---- token extraction (bounded, grammar-checked, ≤2 lookahead) ---- */

#define ML_TOKN 128

/* Integer token: sign + digits for the base. %i auto-detects (0x/0/oct).
 * Returns token length (>0) or 0 on matching failure (nothing consumed
 * except at most sign + rejector, which are pushed back). */
static int ml_tok_int(ML_IN *in, int base, int is_i, char *tok) {
    int c, n = 0;
    c = ml_in_getc(in);
    if (c == '+' || c == '-') {
        tok[n++] = (char)c;
        c = ml_in_getc(in);
    }
    if (c == EOF) {
        while (n > 0) ml_in_ungetc(tok[--n], in);
        return 0;
    }
    if (is_i) {
        if (c == '0') {
            tok[n++] = (char)c;
            c = ml_in_getc(in);
            if (c == 'x' || c == 'X') {
                int c3 = ml_in_getc(in);
                if (!isxdigit(c3)) {
                    /* "0x" with no hex digits: the item is "0". */
                    ml_in_ungetc(c3, in);
                    ml_in_ungetc(c, in);
                    tok[n] = '\0';
                    return n;
                }
                tok[n++] = (char)c;
                c = c3;
                base = 16;
                while (isxdigit(c) && n < ML_TOKN - 1) {
                    tok[n++] = (char)c;
                    c = ml_in_getc(in);
                }
                if (c != EOF) ml_in_ungetc(c, in);
                tok[n] = '\0';
                return n;
            }
            /* Octal (or lone zero): only [0-7] extend the token; a
             * trailing 8/9 stays unread ("09" is item "0" + "9"). */
            base = 8;
            while (c >= '0' && c <= '7' && n < ML_TOKN - 1) {
                tok[n++] = (char)c;
                c = ml_in_getc(in);
            }
            if (c != EOF) ml_in_ungetc(c, in);
            tok[n] = '\0';
            return n;
        }
        base = 10;
    }
    {
        if (base == 8) {
            if (c < '0' || c > '7') {
                ml_in_ungetc(c, in);
                while (n > 0) ml_in_ungetc(tok[--n], in);
                return 0;
            }
            while (c >= '0' && c <= '7' && n < ML_TOKN - 1) {
                tok[n++] = (char)c;
                c = ml_in_getc(in);
            }
        } else if (base == 10) {
            if (!isdigit(c)) {
                ml_in_ungetc(c, in);
                while (n > 0) ml_in_ungetc(tok[--n], in);
                return 0;
            }
            while (isdigit(c) && n < ML_TOKN - 1) {
                tok[n++] = (char)c;
                c = ml_in_getc(in);
            }
        } else { /* base 16 */
            if (c == '0') {
                int c2 = ml_in_getc(in);
                if (c2 == 'x' || c2 == 'X') {
                    int c3 = ml_in_getc(in);
                    if (!isxdigit(c3)) {
                        /* Bare "0x": the item is "0", "x..." unread. */
                        ml_in_ungetc(c3, in);
                        ml_in_ungetc(c2, in);
                        tok[n++] = (char)c;
                        tok[n] = '\0';
                        return n;
                    }
                    tok[n++] = (char)c;
                    tok[n++] = (char)c2;
                    c = c3;
                } else {
                    ml_in_ungetc(c2, in);
                }
            } else if (!isxdigit(c)) {
                ml_in_ungetc(c, in);
                while (n > 0) ml_in_ungetc(tok[--n], in);
                return 0;
            }
            while (isxdigit(c) && n < ML_TOKN - 1) {
                tok[n++] = (char)c;
                c = ml_in_getc(in);
            }
        }
        if (c != EOF) ml_in_ungetc(c, in);
        tok[n] = '\0';
        return n;
    }
}

#endif /* LIBC_SCANF_TOK_INT_H */
