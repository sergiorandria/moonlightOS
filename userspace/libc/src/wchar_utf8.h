/*
 * wchar_utf8.h - UTF-8 multibyte codec and conversion helpers.
 *
 * Verbatim split from wchar.c; included only by wchar.c in the libc
 * single-TU build. Not standalone: shares UTF-8 helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_WCHAR_UTF8_H
#define LIBC_WCHAR_UTF8_H

int mbsinit(const mbstate_t *ps) {
    if (!ps) return 1;
    return ps->ch == 0 && ps->need == 0 && ps->total == 0 && ps->surv == 0;
}

/* Smallest valid value for a `len`-byte sequence (overlong floor). */
static unsigned ml_utf8_min(unsigned len) {
    static const unsigned mins[5] = {0, 0, 0x80, 0x800, 0x10000};
    return len < 5 ? mins[len] : 0x110000u;
}

size_t mbrtowc(wchar_t *pwc, const char *s, size_t n, mbstate_t *ps) {
    static mbstate_t ml_internal;
    mbstate_t *st = ps ? ps : &ml_internal;
    unsigned char c;
    unsigned ch, need, total;
    size_t i = 0;
    if (!s) {
        memset(st, 0, sizeof(*st));
        return 0;
    }
    if (n == 0) return (size_t)-2;
    c = (unsigned char)s[0];
    if (st->need > 0) {
        /* Resuming a partial sequence. */
        ch = st->ch;
        need = st->need;
        total = st->total;
        goto cont;
    }
    if (c < 0x80) {
        if (pwc) *pwc = (wchar_t)c;
        if (c == 0) memset(st, 0, sizeof(*st));
        return c == 0 ? 0 : 1;
    }
    if (c < 0xC2) goto bad; /* continuation or overlong 2-byte */
    if (c < 0xE0) {
        total = 2;
        ch = c & 0x1F;
    } else if (c < 0xF0) {
        total = 3;
        ch = c & 0x0F;
    } else if (c < 0xF5) {
        total = 4;
        ch = c & 0x07;
    } else {
        goto bad; /* >U+10FFFF lead */
    }
    i = 1;
    need = total - 1;
cont:
    while (i < n && need > 0) {
        c = (unsigned char)s[i++];
        if ((c & 0xC0) != 0x80) {
            /* Bad continuation: resync (this byte starts over). */
            memset(st, 0, sizeof(*st));
            errno = EILSEQ;
            return (size_t)-1;
        }
        ch = (ch << 6) | (c & 0x3F);
        need--;
    }
    if (need > 0) {
        /* Ran out of input: stash progress, caller feeds more. */
        st->ch = ch;
        st->need = need;
        st->total = total;
        return (size_t)-2;
    }
    memset(st, 0, sizeof(*st));
    if (ch < ml_utf8_min(total) || (ch >= 0xD800 && ch <= 0xDFFF) ||
        ch > 0x10FFFF) {
        errno = EILSEQ;
        return (size_t)-1;
    }
    if (pwc) *pwc = (wchar_t)ch;
    return i; /* bytes consumed by this call (resume-aware) */
bad:
    memset(st, 0, sizeof(*st));
    errno = EILSEQ;
    return (size_t)-1;
}

size_t wcrtomb(char *s, wchar_t wc, mbstate_t *ps) {
    static mbstate_t ml_internal;
    mbstate_t *st = ps ? ps : &ml_internal;
    unsigned w = (unsigned)wc;
    (void)st;
    if (!s) {
        memset(st, 0, sizeof(*st));
        return 1; /* stateless encoding: no shift states */
    }
    if (w < 0x80) {
        s[0] = (char)w;
        return 1;
    }
    if (w < 0x800) {
        s[0] = (char)(0xC0 | (w >> 6));
        s[1] = (char)(0x80 | (w & 0x3F));
        return 2;
    }
    if (w < 0x10000) {
        if (w >= 0xD800 && w <= 0xDFFF) goto bad;
        s[0] = (char)(0xE0 | (w >> 12));
        s[1] = (char)(0x80 | ((w >> 6) & 0x3F));
        s[2] = (char)(0x80 | (w & 0x3F));
        return 3;
    }
    if (w <= 0x10FFFF) {
        s[0] = (char)(0xF0 | (w >> 18));
        s[1] = (char)(0x80 | ((w >> 12) & 0x3F));
        s[2] = (char)(0x80 | ((w >> 6) & 0x3F));
        s[3] = (char)(0x80 | (w & 0x3F));
        return 4;
    }
bad:
    errno = EILSEQ;
    return (size_t)-1;
}

size_t mbsrtowcs(wchar_t *dst, const char **src, size_t n, mbstate_t *ps) {
    static mbstate_t ml_internal;
    mbstate_t *st = ps ? ps : &ml_internal;
    const char *p;
    size_t count = 0;
    if (!src || !*src) return 0;
    p = *src;
    for (;;) {
        wchar_t wc;
        size_t r;
        if (dst && count >= n) break; /* dst full: stop, *src stays */
        r = mbrtowc(&wc, p, MB_LEN_MAX, st);
        if (r == (size_t)-1) return (size_t)-1;
        if (r == (size_t)-2) break; /* cannot happen for NUL-terminated
                                     * input (truncation hits NUL first
                                     * and fails EILSEQ above); safe stop */
        if (r == 0) {
            if (dst && count < n) dst[count] = 0;
            *src = 0;
            return count; /* NUL stored but not counted */
        }
        if (dst) dst[count] = wc;
        count++;
        p += r;
    }
    *src = p;
    return count;
}

size_t wcsrtombs(char *dst, const wchar_t **src, size_t n, mbstate_t *ps) {
    static mbstate_t ml_internal;
    mbstate_t *st = ps ? ps : &ml_internal;
    const wchar_t *p;
    size_t count = 0;
    char tmp[MB_LEN_MAX];
    if (!src || !*src) return 0;
    p = *src;
    while (*p) {
        size_t r = wcrtomb(tmp, *p, st);
        size_t i;
        if (r == (size_t)-1) return (size_t)-1;
        if (dst && count + r >= n) break; /* keep room for the NUL */
        if (dst) {
            for (i = 0; i < r; i++) dst[count + i] = tmp[i];
        }
        count += r;
        p++;
    }
    if (*p == 0) {
        if (dst) {
            if (count < n) dst[count] = '\0';
        } else {
            /* Sizing mode: converted bytes so far (NUL not counted). */
        }
        *src = 0;
        return count;
    }
    *src = p;
    return count;
}

/* ---- stdlib.h multibyte glue (internal static state, like the
 * single-threaded errno: documented). ---- */

int mblen(const char *s, size_t n) {
    static mbstate_t ml_st;
    if (!s) {
        memset(&ml_st, 0, sizeof(ml_st));
        return 0;
    }
    {
        size_t r = mbrtowc(0, s, n, &ml_st);
        if (r == (size_t)-1) {
            memset(&ml_st, 0, sizeof(ml_st));
            errno = EILSEQ;
            return -1;
        }
        if (r == (size_t)-2) return -2;
        return r == 0 ? 0 : (int)r;
    }
}

int mbtowc(wchar_t *pwc, const char *s, size_t n) {
    static mbstate_t ml_st;
    size_t r;
    if (!s) {
        memset(&ml_st, 0, sizeof(ml_st));
        return 0;
    }
    r = mbrtowc(pwc, s, n, &ml_st);
    if (r == (size_t)-1 || r == (size_t)-2) {
        if (r == (size_t)-1) memset(&ml_st, 0, sizeof(ml_st));
        return -1;
    }
    return r == 0 ? 0 : (int)r;
}

int wctomb(char *s, wchar_t wc) {
    static mbstate_t ml_st;
    size_t r;
    if (!s) {
        memset(&ml_st, 0, sizeof(ml_st));
        return 0;
    }
    r = wcrtomb(s, wc, &ml_st);
    return r == (size_t)-1 ? -1 : (int)r;
}

size_t mbstowcs(wchar_t *dst, const char *src, size_t n) {
    const char *p = src;
    mbstate_t st;
    memset(&st, 0, sizeof(st));
    if (!dst || !src) return 0;
    return mbsrtowcs(dst, &p, n, &st);
}

size_t wcstombs(char *dst, const wchar_t *src, size_t n) {
    const wchar_t *p = src;
    mbstate_t st;
    memset(&st, 0, sizeof(st));
    if (!dst || !src) return 0;
    return wcsrtombs(dst, &p, n, &st);
}


#endif /* LIBC_WCHAR_UTF8_H */
