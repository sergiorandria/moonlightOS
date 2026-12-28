/*
 * wchar_uchar.h - C11 UTF-16/UTF-32 conversions.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_UCHAR_H
#define LIBC_WCHAR_UCHAR_H

/* ---- uchar.h (C11): UTF-8 <-> UTF-16/32 with surrogate state ---- */

size_t mbrtoc16(char16_t *pc16, const char *s, size_t n, mbstate_t *ps) {
    static mbstate_t ml_internal;
    mbstate_t *st = ps ? ps : &ml_internal;
    wchar_t wc;
    size_t r;
    if (!s) {
        memset(st, 0, sizeof(*st));
        return 0;
    }
    if (st->surv) {
        /* A high surrogate is pending: emit the low half now. No
         * input is consumed, so this works even with n == 0. */
        if (pc16) *pc16 = (char16_t)st->surv;
        st->surv = 0;
        return (size_t)-3; /* low surrogate emitted, no input eaten */
    }
    r = mbrtowc(&wc, s, n, st);
    if (r == (size_t)-1 || r == (size_t)-2 || r == 0) {
        if (r == 0 && pc16) *pc16 = 0;
        return r;
    }
    if ((unsigned)wc < 0x10000) {
        if (pc16) *pc16 = (char16_t)wc;
        return r;
    }
    /* Astral: queue the pair; hand out the high half now. */
    {
        unsigned v = (unsigned)wc - 0x10000;
        if (pc16) *pc16 = (char16_t)(0xD800 + (v >> 10));
        st->surv = 0xDC00 + (v & 0x3FF);
        return r;
    }
}

size_t c16rtomb(char *s, char16_t c16, mbstate_t *ps) {
    static mbstate_t ml_internal;
    mbstate_t *st = ps ? ps : &ml_internal;
    if (!s) {
        memset(st, 0, sizeof(*st));
        return 1;
    }
    if (c16 >= 0xD800 && c16 <= 0xDBFF) {
        /* High half: stash, emit nothing yet. */
        st->surv = c16;
        return 0;
    }
    if (c16 >= 0xDC00 && c16 <= 0xDFFF) {
        if (st->surv >= 0xD800 && st->surv <= 0xDBFF) {
            wchar_t wc = (wchar_t)(0x10000 +
                                   ((st->surv - 0xD800) << 10) +
                                   (c16 - 0xDC00));
            st->surv = 0;
            return wcrtomb(s, wc, st);
        }
        errno = EILSEQ; /* lone low surrogate */
        return (size_t)-1;
    }
    if (st->surv) {
        st->surv = 0; /* unpaired high half followed by BMP char */
    }
    return wcrtomb(s, (wchar_t)c16, st);
}

size_t mbrtoc32(char32_t *pc32, const char *s, size_t n, mbstate_t *ps) {
    wchar_t wc;
    size_t r = mbrtowc(&wc, s, n, ps);
    if (r == (size_t)-1 || r == (size_t)-2 || r == 0) {
        if (r == 0 && pc32) *pc32 = 0;
        return r;
    }
    if (pc32) *pc32 = (char32_t)wc;
    return r;
}

size_t c32rtomb(char *s, char32_t c32, mbstate_t *ps) {
    if (!s) {
        if (ps) memset(ps, 0, sizeof(*ps));
        return 1;
    }
    return wcrtomb(s, (wchar_t)c32, ps);
}


#endif /* LIBC_WCHAR_UCHAR_H */
