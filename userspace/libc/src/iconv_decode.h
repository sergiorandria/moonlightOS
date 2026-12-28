/*
 * iconv_decode.h - strict UTF and Latin-1 decoding.
 *
 * Verbatim split from iconv.c; included only by iconv.c in the
 * libc single-TU build. Not standalone: shares encoding types and
 * descriptor state defined in earlier unity headers.
 */
#ifndef LIBC_ICONV_DECODE_H
#define LIBC_ICONV_DECODE_H

/* Decode one char from `from`. Returns 0 ok, -EILSEQ/-EINVAL. */
static int ml_decode(ml_cd_t *cd, const unsigned char **pp,
                     const unsigned char *end, unsigned *cp) {
    const unsigned char *p = *pp;
    switch (cd->from) {
    case ML_ENC_UTF8:
    case ML_ENC_ASCII: {
        unsigned c = *p;
        if (c < 0x80) {
            *cp = c;
            *pp = p + 1;
            return 0;
        }
        if (cd->from == ML_ENC_ASCII) return -EILSEQ;
        if ((c & 0xE0) == 0xC0) {
            if (end - p < 2) return -EINVAL;
            if ((p[1] & 0xC0) != 0x80) return -EILSEQ;
            {
                unsigned v =
                    ((c & 0x1F) << 6) | (p[1] & 0x3F);
                if (v < 0x80) return -EILSEQ; /* overlong */
                *cp = v;
                *pp = p + 2;
                return 0;
            }
        }
        if ((c & 0xF0) == 0xE0) {
            if (end - p < 3) {
                /* partial? if continuation pattern ok so far -> EINVAL */
                size_t k;
                for (k = 1; k < (size_t)(end - p); k++)
                    if ((p[k] & 0xC0) != 0x80) return -EILSEQ;
                return -EINVAL;
            }
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80)
                return -EILSEQ;
            {
                unsigned v = ((c & 0x0F) << 12) |
                             ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
                if (v < 0x800) return -EILSEQ;
                if (v >= 0xD800 && v <= 0xDFFF) return -EILSEQ;
                *cp = v;
                *pp = p + 3;
                return 0;
            }
        }
        if ((c & 0xF8) == 0xF0) {
            if (end - p < 4) {
                size_t k;
                for (k = 1; k < (size_t)(end - p); k++)
                    if ((p[k] & 0xC0) != 0x80) return -EILSEQ;
                return -EINVAL;
            }
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80 ||
                (p[3] & 0xC0) != 0x80)
                return -EILSEQ;
            {
                unsigned v = ((c & 0x07) << 18) |
                             ((p[1] & 0x3F) << 12) |
                             ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
                if (v < 0x10000 || v > 0x10FFFF) return -EILSEQ;
                *cp = v;
                *pp = p + 4;
                return 0;
            }
        }
        return -EILSEQ;
    }
    case ML_ENC_LATIN1: {
        *cp = *p;
        *pp = p + 1;
        return 0;
    }
    case ML_ENC_UTF16LE:
    case ML_ENC_UTF16BE: {
        unsigned u;
        if (end - p < 2) return -EINVAL;
        if (cd->from == ML_ENC_UTF16LE)
            u = (unsigned)p[0] | ((unsigned)p[1] << 8);
        else
            u = ((unsigned)p[0] << 8) | (unsigned)p[1];
        if (u >= 0xD800 && u <= 0xDBFF) {
            unsigned lo;
            if (end - p < 4) return -EINVAL;
            if (cd->from == ML_ENC_UTF16LE)
                lo = (unsigned)p[2] | ((unsigned)p[3] << 8);
            else
                lo = ((unsigned)p[2] << 8) | (unsigned)p[3];
            if (lo < 0xDC00 || lo > 0xDFFF) return -EILSEQ;
            *cp = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
            *pp = p + 4;
            return 0;
        }
        if (u >= 0xDC00 && u <= 0xDFFF) return -EILSEQ;
        *cp = u;
        *pp = p + 2;
        return 0;
    }
    case ML_ENC_UTF32LE:
    case ML_ENC_UTF32BE: {
        unsigned v;
        if (end - p < 4) return -EINVAL;
        if (cd->from == ML_ENC_UTF32LE)
            v = (unsigned)p[0] | ((unsigned)p[1] << 8) |
                ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
        else
            v = ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
                ((unsigned)p[2] << 8) | (unsigned)p[3];
        if (v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF))
            return -EILSEQ;
        *cp = v;
        *pp = p + 4;
        return 0;
    }
    }
    return -EILSEQ;
}

#endif /* LIBC_ICONV_DECODE_H */
