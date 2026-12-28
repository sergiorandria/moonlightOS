/*
 * wchar_stdio.h - single-byte compat and wide stdio primitives.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_STDIO_H
#define LIBC_WCHAR_STDIO_H

/* ---- single-byte compat ---- */

wint_t btowc(int c) {
    if (c == EOF) return WEOF;
    return (wint_t)(unsigned char)c; /* C locale subset == first 128 */
}

int wctob(wint_t c) {
    if (c == WEOF || (unsigned)c >= 128) return EOF;
    return (int)c;
}

/* ---- wide stdio ---- */

int fwide(FILE *f, int mode) {
    if (!f) return 0;
    if (mode == 0) return f->orient;
    if (f->orient == 0) f->orient = mode > 0 ? 1 : -1;
    return f->orient;
}

wint_t fgetwc(FILE *f) {
    unsigned char first;
    char mb[MB_LEN_MAX];
    mbstate_t st;
    wchar_t wc;
    size_t r, nread = 0;
    int c;
    if (!f) return WEOF;
    if (f->orient == 0) f->orient = 1;
    c = getc(f);
    if (c == EOF) return WEOF;
    mb[nread++] = (char)c;
    first = (unsigned char)c;
    {
        size_t want = 1;
        if (first >= 0xF0) want = 4;
        else if (first >= 0xE0) want = 3;
        else if (first >= 0xC0) want = 2;
        while (nread < want) {
            c = getc(f);
            if (c == EOF) {
                f->err = 1;
                return WEOF;
            }
            mb[nread++] = (char)c;
        }
    }
    memset(&st, 0, sizeof(st));
    r = mbrtowc(&wc, mb, nread, &st);
    if (r == (size_t)-1 || r == (size_t)-2) {
        f->err = 1;
        return WEOF;
    }
    return (wint_t)wc;
}

wchar_t *fgetws(wchar_t *s, int n, FILE *f) {
    int i = 0;
    wint_t c;
    if (!s || n <= 1 || !f) return 0;
    while (i < n - 1) {
        c = fgetwc(f);
        if (c == WEOF) break;
        s[i++] = (wchar_t)c;
        if (c == '\n') break;
    }
    s[i] = 0;
    return i > 0 ? s : 0;
}

wint_t getwchar(void) { return fgetwc(stdin); }

wint_t getwc(FILE *f) { return fgetwc(f); }

wint_t fputwc(wchar_t c, FILE *f) {
    char mb[MB_LEN_MAX];
    mbstate_t st;
    size_t r, i;
    if (!f) return WEOF;
    if (f->orient == 0) f->orient = 1;
    if (f->kind == 4) {
        /* Wide memstream: both views updated by the backend. */
        if (__ml_wputc(f, c) < 0) return WEOF;
        return (wint_t)c;
    }
    memset(&st, 0, sizeof(st));
    r = wcrtomb(mb, c, &st);
    if (r == (size_t)-1) {
        f->err = 1;
        return WEOF;
    }
    for (i = 0; i < r; i++)
        if (fputc(mb[i], f) == EOF) return WEOF;
    return (wint_t)c;
}

int fputws(const wchar_t *s, FILE *f) {
    if (!s || !f) return WEOF;
    while (*s)
        if (fputwc(*s++, f) == WEOF) return WEOF;
    return 0;
}

wint_t putwchar(wchar_t c) { return fputwc(c, stdout); }

wint_t putwc(wchar_t c, FILE *f) { return fputwc(c, f); }

wint_t ungetwc(wint_t c, FILE *f) {
    /* Push back the multibyte form (at most MB_LEN_MAX bytes; the
     * byte pushback holds ML_PBN=4, exactly enough). */
    char mb[MB_LEN_MAX];
    mbstate_t st;
    size_t r, i;
    if (c == WEOF || !f) return WEOF;
    memset(&st, 0, sizeof(st));
    r = wcrtomb(mb, (wchar_t)c, &st);
    if (r == (size_t)-1 || r > 4) return WEOF;
    for (i = r; i > 0; i--)
        if (ungetc(mb[i - 1], f) == EOF) return WEOF;
    return c;
}

#endif /* LIBC_WCHAR_STDIO_H */
