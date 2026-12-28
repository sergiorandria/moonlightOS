/*
 * scanf_input.h - input cursor, read, pushback and whitespace skipping.
 *
 * Verbatim split from scanf.c; included only by scanf.c in the libc
 * single-TU build.  * Not standalone: shares the input cursor, tokenizers and scan
 * engine defined in earlier unity headers.
 */
#ifndef LIBC_SCANF_INPUT_H
#define LIBC_SCANF_INPUT_H

typedef struct {
    FILE *f;
    const char *s;  /* string input cursor (NULL for FILE) */
    long consumed;  /* chars pulled from the source, net of pushback */
    int failed;     /* sticky input failure (EOF/error mid-directive) */
} ML_IN;

static int ml_in_getc(ML_IN *in) {
    int c;
    if (in->failed) return EOF;
    if (in->f) {
        c = getc(in->f);
        if (c == EOF) in->failed = 1;
        else in->consumed++;
        return c;
    }
    if (*in->s == '\0') {
        in->failed = 1;
        return EOF;
    }
    in->consumed++;
    return (unsigned char)*in->s++;
}

static void ml_in_ungetc(int c, ML_IN *in) {
    if (c == EOF) return;
    if (in->f) {
        if (ungetc(c, in->f) != EOF) {
            in->consumed--;
            in->failed = 0;
        }
        return;
    }
    /* Only ever called for chars just pulled above: backing up is safe. */
    in->s--;
    in->consumed--;
    in->failed = 0;
}

static void ml_in_skipws(ML_IN *in) {
    int c;
    do {
        c = ml_in_getc(in);
    } while (c != EOF && isspace(c));
    if (c != EOF) ml_in_ungetc(c, in);
    else in->failed = 0; /* whitespace absence at EOF is not failure */
}

#endif /* LIBC_SCANF_INPUT_H */
