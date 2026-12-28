/*
 * scanf_tok_float.h - bounded floating-point token extraction.
 *
 * Verbatim split from scanf.c; included only by scanf.c in the libc
 * single-TU build.  * Not standalone: shares the input cursor, tokenizers and scan
 * engine defined in earlier unity headers.
 */
#ifndef LIBC_SCANF_TOK_FLOAT_H
#define LIBC_SCANF_TOK_FLOAT_H

/* Float token: [sign] (digits[.digits] | .digits | inf | nan) [exponent],
 * plus the 0x-hex form for %a. Same 0-on-failure contract. */
static int ml_tok_float(ML_IN *in, int allow_hex, char *tok) {
    int c, n = 0, ndig = 0;
    c = ml_in_getc(in);
    if (c == '+' || c == '-') {
        tok[n++] = (char)c;
        c = ml_in_getc(in);
    }
    if (c == EOF) {
        while (n > 0) ml_in_ungetc(tok[--n], in);
        return 0;
    }
    /* inf / nan (any case). */
    if (c == 'i' || c == 'I' || c == 'n' || c == 'N') {
        const char *w = (c == 'i' || c == 'I') ? "infinity" : "nan";
        int i = 1;
        tok[n++] = (char)c;
        for (;;) {
            c = ml_in_getc(in);
            if (c != EOF && tolower(c) == w[i] && n < ML_TOKN - 1) {
                tok[n++] = (char)c;
                i++;
                if (w[i] == '\0') break;
            } else {
                if (c != EOF) ml_in_ungetc(c, in);
                break;
            }
        }
        /* "inf" is a complete item even without the full "infinity". */
        if ((w[0] == 'i' && i >= 3) || (w[0] == 'n' && i >= 3)) {
            if (w[0] == 'n') {
                /* nan(sequence): consume to the closing paren. */
                c = ml_in_getc(in);
                if (c == '(') {
                    do {
                        c = ml_in_getc(in);
                    } while (c != EOF && c != ')');
                } else if (c != EOF) {
                    ml_in_ungetc(c, in);
                }
            }
            tok[n] = '\0';
            return n;
        }
        while (n > 0) ml_in_ungetc(tok[--n], in);
        return 0;
    }
    /* Hex form (only for %a): validated by peeking (≤3 chars), then
     * committed. Past "0x" + one hex digit the parse is committed: a
     * missing/malformed binary exponent is a matching failure with the
     * span consumed (glibc also consumes on hard failure; the one
     * divergence is "0x1234" with no 'p' at all, where glibc falls back
     * to decimal 0 — documented in docs/LINUX.md). */
    if (allow_hex && c == '0') {
        int c2 = ml_in_getc(in);
        if (c2 == 'x' || c2 == 'X') {
            int c3 = ml_in_getc(in);
            int hexok = isxdigit(c3) || c3 == '.';
            ml_in_ungetc(c3, in);
            ml_in_ungetc(c2, in);
            if (hexok) {
                int hexdig = 0;
                tok[n++] = (char)c;
                tok[n++] = (char)ml_in_getc(in); /* 'x' */
                c = ml_in_getc(in);
                while (isxdigit(c) && n < ML_TOKN - 1) {
                    tok[n++] = (char)c;
                    hexdig = 1;
                    c = ml_in_getc(in);
                }
                if (c == '.' && n < ML_TOKN - 1) {
                    tok[n++] = (char)c;
                    c = ml_in_getc(in);
                    while (isxdigit(c) && n < ML_TOKN - 1) {
                        tok[n++] = (char)c;
                        hexdig = 1;
                        c = ml_in_getc(in);
                    }
                }
                if (!hexdig || (c != 'p' && c != 'P')) {
                    tok[n] = '\0';
                    return 0; /* committed: span stays consumed */
                }
                tok[n++] = (char)c;
                c = ml_in_getc(in);
                if (c == '+' || c == '-') {
                    int c4 = ml_in_getc(in);
                    if (!isdigit(c4)) {
                        tok[n] = '\0';
                        return 0; /* committed */
                    }
                    tok[n++] = (char)c;
                    c = c4;
                }
                if (!isdigit(c)) {
                    tok[n] = '\0';
                    return 0; /* committed */
                }
                while (isdigit(c) && n < ML_TOKN - 1) {
                    tok[n++] = (char)c;
                    c = ml_in_getc(in);
                }
                if (c != EOF) ml_in_ungetc(c, in);
                tok[n] = '\0';
                return n;
            }
        } else {
            ml_in_ungetc(c2, in);
        }
    }
    while (isdigit(c) && n < ML_TOKN - 1) {
        tok[n++] = (char)c;
        ndig = 1;
        c = ml_in_getc(in);
    }
    if (c == '.' && n < ML_TOKN - 1) {
        tok[n++] = (char)c;
        c = ml_in_getc(in);
        while (isdigit(c) && n < ML_TOKN - 1) {
            tok[n++] = (char)c;
            ndig = 1;
            c = ml_in_getc(in);
        }
    }
    if (!ndig) {
        ml_in_ungetc(c, in);
        while (n > 0) ml_in_ungetc(tok[--n], in);
        return 0;
    }
    /* Exponent, with 2-char lookahead so a bare 'e' stays unread. */
    if ((c == 'e' || c == 'E') && n < ML_TOKN - 3) {
        int c1 = ml_in_getc(in);
        if (isdigit(c1)) {
            tok[n++] = (char)c;
            c = c1;
            while (isdigit(c) && n < ML_TOKN - 1) {
                tok[n++] = (char)c;
                c = ml_in_getc(in);
            }
            if (c != EOF) ml_in_ungetc(c, in);
        } else if (c1 == '+' || c1 == '-') {
            int c2 = ml_in_getc(in);
            if (isdigit(c2)) {
                tok[n++] = (char)c;
                tok[n++] = (char)c1;
                c = c2;
                while (isdigit(c) && n < ML_TOKN - 1) {
                    tok[n++] = (char)c;
                    c = ml_in_getc(in);
                }
                if (c != EOF) ml_in_ungetc(c, in);
            } else {
                if (c2 != EOF) ml_in_ungetc(c2, in);
                ml_in_ungetc(c1, in);
                ml_in_ungetc(c, in);
            }
        } else {
            if (c1 != EOF) ml_in_ungetc(c1, in);
            ml_in_ungetc(c, in);
        }
    } else {
        if (c != EOF) ml_in_ungetc(c, in);
    }
    tok[n] = '\0';
    return n;
}

#endif /* LIBC_SCANF_TOK_FLOAT_H */
