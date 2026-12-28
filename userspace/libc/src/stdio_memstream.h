/*
 * stdio_memstream.h - memory streams (fmemopen/open_memstream/wide streams).
 *
 * Verbatim split from stdio.c; included only by stdio.c in the libc
 * single-TU build. Not standalone: shares FILE internals and helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDIO_MEMSTREAM_H
#define LIBC_STDIO_MEMSTREAM_H

/* ---- memory streams (fmemopen / open_memstream) ---- */

static int ml_mem_getc(FILE *f) {
    if (f->mempos >= f->memlen) {
        f->eof = 1;
        return EOF;
    }
    return (unsigned char)f->membuf[f->mempos++];
}

static void ml_mem_sync(FILE *f) {
    /* Keep the C-string view current: memstreams always have room for
     * the NUL (cap + 1 allocated); fmemopen terminates when it fits. */
    if (f->kind == 2) {
        f->membuf[f->memlen] = '\0';
        if (f->pmem) *f->pmem = f->membuf;
        if (f->pmemlen) *f->pmemlen = f->memlen;
    } else {
        if (f->memlen < f->memcap) f->membuf[f->memlen] = '\0';
    }
    if (f->kind == 4) ml_wbuf_publish(f);
}

/* ---- wide memstream view (kind 4): the byte layer above always
 * holds the exact UTF-8 encoding of wbuf[0..wlen]. Narrow appends of
 * ASCII bytes extend both views in O(1); anything else (overwrites,
 * gaps, high bytes, seeks + wide writes) re-decodes (resync). Wide
 * reads decode the byte layer, so positions stay single-sourced. */

static int ml_wbuf_grow(FILE *f, size_t need) {
    size_t nc;
    wchar_t *nb;
    if (need <= f->wcap) return 0;
    nc = f->wcap ? f->wcap * 2 : 32;
    if (nc < need) nc = need;
    nb = realloc(f->wbuf, (nc + 1) * sizeof(wchar_t));
    if (!nb) {
        f->err = 1;
        return -1;
    }
    f->wbuf = nb;
    f->wcap = nc;
    if (f->pwmem) *f->pwmem = nb;
    return 0;
}

static void ml_wbuf_publish(FILE *f) {
    f->wbuf[f->wlen] = 0;
    if (f->pwmem) *f->pwmem = f->wbuf;
    if (f->pwmemlen) *f->pwmemlen = f->wlen;
}

/* Re-decode the whole byte layer into the wide view (stray bytes and
 * truncated tails become U+FFFD; the byte layer itself is untouched). */
static void ml_wbuf_resync(FILE *f) {
    mbstate_t st;
    size_t i = 0, w = 0;
    if (ml_wbuf_grow(f, f->memlen + 1) != 0) return;
    memset(&st, 0, sizeof(st));
    while (i < f->memlen) {
        wchar_t wc = 0;
        size_t r = mbrtowc(&wc, f->membuf + i, f->memlen - i, &st);
        if (r == (size_t)-1) {
            memset(&st, 0, sizeof(st));
            f->wbuf[w++] = 0xFFFD;
            i++;
        } else if (r == (size_t)-2) {
            memset(&st, 0, sizeof(st));
            while (i < f->memlen) f->wbuf[w++] = 0xFFFD, i++;
        } else if (r == 0) {
            f->wbuf[w++] = 0;
            i++;
        } else {
            f->wbuf[w++] = wc;
            i += r;
        }
    }
    f->wlen = w;
    ml_wbuf_publish(f);
}

static int ml_mem_putc(int c, FILE *f) {
    size_t pos = f->mempos;
    size_t oldlen = f->memlen;
    int growable = (f->kind == 2 || f->kind == 4);
    if (pos > f->memcap) return EOF;
    if (pos == f->memcap) {
        if (!growable) {
            f->err = 1; /* caller buffer full */
            return EOF;
        }
        {
            size_t nc = f->memcap ? f->memcap * 2 : 128;
            char *nb = realloc(f->membuf, nc + 1);
            if (!nb) {
                f->err = 1;
                return EOF;
            }
            f->membuf = nb;
            f->memcap = nc;
            if (f->pmem) *f->pmem = nb;
        }
    }
    if (pos > f->memlen) {
        /* Sparse write past the end: zero-fill the gap (matches the
         * VFS hole semantics in docs/LINUX.md). */
        size_t gap = pos - f->memlen;
        if (pos >= f->memcap && !growable) {
            f->err = 1;
            return EOF;
        }
        if (growable && pos > f->memcap) {
            size_t nc = pos;
            char *nb = realloc(f->membuf, nc + 1);
            if (!nb) {
                f->err = 1;
                return EOF;
            }
            f->membuf = nb;
            f->memcap = nc;
            if (f->pmem) *f->pmem = nb;
        }
        memset(f->membuf + f->memlen, 0, gap);
    }
    f->membuf[pos] = (char)c;
    f->mempos = pos + 1;
    if (f->mempos > f->memlen) f->memlen = f->mempos;
    f->eof = 0;
    ml_mem_sync(f);
    if (f->kind == 4) {
        /* Keep the wide view in lockstep: pure ASCII appends are O(1);
         * overwrites, gaps and high bytes re-decode (rare paths). */
        if (pos == oldlen && ((c & 0x80) == 0)) {
            if (ml_wbuf_grow(f, f->wlen + 1) == 0) {
                f->wbuf[f->wlen++] = (wchar_t)(unsigned char)c;
                ml_wbuf_publish(f);
            }
        } else {
            ml_wbuf_resync(f);
        }
    }
    return c;
}

static size_t ml_mem_read(FILE *f, char *buf, size_t want) {
    size_t avail = f->memlen > f->mempos ? f->memlen - f->mempos : 0;
    size_t n = want < avail ? want : avail;
    if (n == 0) {
        f->eof = 1;
        return 0;
    }
    memcpy(buf, f->membuf + f->mempos, n);
    f->mempos += n;
    return n;
}

static size_t ml_mem_write(FILE *f, const char *buf, size_t want) {
    size_t i;
    for (i = 0; i < want; i++)
        if (ml_mem_putc((unsigned char)buf[i], f) == EOF) break;
    return i;
}

static int ml_mem_seek(FILE *f, long off, int whence, long *newpos) {
    long base, n;
    if (whence == SEEK_SET) base = 0;
    else if (whence == SEEK_CUR) base = (long)f->mempos;
    else if (whence == SEEK_END) base = (long)f->memlen;
    else return -1;
    n = base + off;
    /* Seeking past the end is allowed (holes read as zero once
     * written); past a fixed caller buffer is not. Seeking only moves
     * the cursor (both views stay valid; wide writes recompute their
     * position on demand). */
    if (n < 0 || (f->kind != 2 && f->kind != 4 && n > (long)f->memcap))
        return -1;
    f->mempos = (size_t)n;
    f->eof = 0;
    f->npb = 0;
    if (newpos) *newpos = n;
    return 0;
}

FILE *fmemopen(void *buf, size_t size, const char *mode) {
    FILE *f;
    int plus = 0;
    char m;
    if (!buf || size == 0 || !mode) return 0;
    m = mode[0];
    if (m != 'r' && m != 'w' && m != 'a') return 0;
    if (mode[1] == '+') plus = 1;
    else if (mode[1] != '\0') return 0;
    (void)plus; /* reads are bounded by memlen either way here */
    f = malloc(sizeof(FILE));
    if (!f) return 0;
    memset(f, 0, sizeof(*f));
    f->kind = 1;
    f->membuf = buf;
    f->memcap = size;
    if (m == 'r') {
        f->memlen = size;
        f->mempos = 0;
    } else if (m == 'w') {
        f->memlen = 0;
        f->mempos = 0;
        if (size > 0) ((char *)buf)[0] = '\0';
    } else {
        f->memlen = size;
        f->mempos = size;
    }
    return f;
}

FILE *open_memstream(char **ptr, size_t *len) {
    FILE *f;
    char *b;
    if (!ptr || !len) return 0;
    b = malloc(128 + 1);
    if (!b) return 0;
    f = malloc(sizeof(FILE));
    if (!f) {
        free(b);
        return 0;
    }
    memset(f, 0, sizeof(*f));
    f->kind = 2;
    f->membuf = b;
    f->memcap = 128;
    f->memlen = 0;
    f->mempos = 0;
    f->memowned = 1;
    f->pmem = ptr;
    f->pmemlen = len;
    b[0] = '\0';
    *ptr = b;
    *len = 0;
    return f;
}

FILE *__ml_wmemstream_create(wchar_t **ptr, size_t *len) {
    FILE *f;
    char *b;
    wchar_t *w;
    if (!ptr || !len) {
        errno = EINVAL;
        return 0;
    }
    b = malloc(128 + 1);
    w = malloc((32 + 1) * sizeof(wchar_t));
    f = malloc(sizeof(FILE));
    if (!b || !w || !f) {
        free(b);
        free(w);
        free(f);
        errno = ENOMEM;
        return 0;
    }
    memset(f, 0, sizeof(*f));
    f->kind = 4;
    f->orient = 1;
    f->membuf = b;
    f->memcap = 128;
    f->memlen = 0;
    f->mempos = 0;
    f->memowned = 1;
    f->wbuf = w;
    f->wcap = 32;
    f->wlen = 0;
    f->pwmem = ptr;
    f->pwmemlen = len;
    b[0] = '\0';
    w[0] = 0;
    *ptr = w;
    *len = 0;
    return f;
}

/* Grow the byte layer to hold at least `need` bytes (+ NUL room). */
static int ml_byte_grow(FILE *f, size_t need) {
    size_t nc;
    char *nb;
    if (need <= f->memcap) return 0;
    nc = f->memcap ? f->memcap * 2 : 128;
    if (nc < need) nc = need;
    nb = realloc(f->membuf, nc + 1);
    if (!nb) {
        f->err = 1;
        return -1;
    }
    f->membuf = nb;
    f->memcap = nc;
    return 0;
}

int __ml_wputc(FILE *f, wchar_t c) {
    char mb[4];
    mbstate_t st;
    size_t r, i;
    if (!f || f->kind != 4) {
        errno = EINVAL;
        return -1;
    }
    if (f->orient == 0) f->orient = 1;
    memset(&st, 0, sizeof(st));
    r = wcrtomb(mb, c, &st);
    if (r == (size_t)-1) {
        f->err = 1;
        return -1;
    }
    if (f->mempos == f->memlen) {
        /* Append fast path (the common case). */
        if (ml_byte_grow(f, f->memlen + r) != 0) return -1;
        if (ml_wbuf_grow(f, f->wlen + 1) != 0) return -1;
        for (i = 0; i < r; i++) f->membuf[f->memlen++] = mb[i];
        f->mempos = f->memlen;
        f->wbuf[f->wlen++] = c;
        f->eof = 0;
        ml_mem_sync(f);
        return (int)c;
    }
    /* Overwrite path: walk char boundaries in [0, mempos], rounding
     * mempos down when mid-sequence, then splice the new encoding
     * over the old one. The tail is preserved. Stray bytes (which the
     * wide view holds as U+FFFD) take the insert + re-decode fallback,
     * which is exact by construction. */
    {
        size_t boff = 0, wpos = 0;
        int bad = 0;
        size_t oldlen;
        char ob[4];
        mbstate_t s0;
        memset(&s0, 0, sizeof(s0));
        while (boff < f->mempos) {
            wchar_t wc = 0;
            mbstate_t s2;
            size_t q;
            memset(&s2, 0, sizeof(s2));
            q = mbrtowc(&wc, f->membuf + boff, f->memlen - boff, &s2);
            if (q == (size_t)-1 || q == (size_t)-2) {
                bad = 1;
                break;
            }
            if (q == 0) q = 1; /* embedded NUL: one byte, one char */
            if (boff + q > f->mempos) break;
            boff += q;
            wpos++;
            (void)wc;
        }
        f->mempos = boff;
        if (bad || wpos >= f->wlen) {
            if (ml_byte_grow(f, f->memlen + r) != 0) return -1;
            if (ml_wbuf_grow(f, f->wlen + 1) != 0) return -1;
            memmove(f->membuf + boff + r, f->membuf + boff,
                    f->memlen - boff);
            memcpy(f->membuf + boff, mb, r);
            f->memlen += r;
            f->mempos = boff + r;
            /* Wide view: re-decode (positions shifted). */
            ml_wbuf_resync(f);
            f->eof = 0;
            ml_mem_sync(f);
            return (int)c;
        }
        oldlen = wcrtomb(ob, f->wbuf[wpos], &s0);
        if (oldlen == (size_t)-1 || oldlen == 0) {
            /* Should not happen (views are kept in sync): re-decode
             * and retry as an insert. */
            ml_wbuf_resync(f);
            if (ml_byte_grow(f, f->memlen + r) != 0) return -1;
            memmove(f->membuf + boff + r, f->membuf + boff,
                    f->memlen - boff);
            memcpy(f->membuf + boff, mb, r);
            f->memlen += r;
            f->mempos = boff + r;
            ml_wbuf_resync(f);
            f->eof = 0;
            ml_mem_sync(f);
            return (int)c;
        }
        if (r > oldlen && ml_byte_grow(f, f->memlen + (r - oldlen)) != 0)
            return -1;
        if (r != oldlen)
            memmove(f->membuf + boff + r, f->membuf + boff + oldlen,
                    f->memlen - (boff + oldlen));
        memcpy(f->membuf + boff, mb, r);
        f->memlen += r - oldlen;
        f->mempos = boff + r;
        f->wbuf[wpos] = c;
        f->eof = 0;
        ml_mem_sync(f);
        return (int)c;
    }
}

#endif /* LIBC_STDIO_MEMSTREAM_H */
