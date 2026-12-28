/*
 * iconv_encode.h - encoded length calculation and conversion output.
 *
 * Verbatim split from iconv.c; included only by iconv.c in the
 * libc single-TU build. Not standalone: shares encoding types and
 * descriptor state defined in earlier unity headers.
 */
#ifndef LIBC_ICONV_ENCODE_H
#define LIBC_ICONV_ENCODE_H

/* Encode one cp into `to`. Returns bytes needed (0 = unrepresentable). */
static size_t ml_enc_len(ml_cd_t *cd, unsigned cp) {
    switch (cd->to) {
    case ML_ENC_UTF8:
        if (cp < 0x80) return 1;
        if (cp < 0x800) return 2;
        if (cp < 0x10000) return 3;
        return 4;
    case ML_ENC_ASCII: return cp < 0x80 ? 1 : 0;
    case ML_ENC_LATIN1: return cp <= 0xFF ? 1 : 0;
    case ML_ENC_UTF16LE:
    case ML_ENC_UTF16BE: return cp < 0x10000 ? 2 : 4;
    case ML_ENC_UTF32LE:
    case ML_ENC_UTF32BE: return 4;
    }
    return 0;
}

static void ml_encode(ml_cd_t *cd, unsigned cp, unsigned char *o) {
    switch (cd->to) {
    case ML_ENC_UTF8:
        if (cp < 0x80) { o[0] = (unsigned char)cp; return; }
        if (cp < 0x800) {
            o[0] = (unsigned char)(0xC0 | (cp >> 6));
            o[1] = (unsigned char)(0x80 | (cp & 0x3F));
            return;
        }
        if (cp < 0x10000) {
            o[0] = (unsigned char)(0xE0 | (cp >> 12));
            o[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
            o[2] = (unsigned char)(0x80 | (cp & 0x3F));
            return;
        }
        o[0] = (unsigned char)(0xF0 | (cp >> 18));
        o[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
        o[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        o[3] = (unsigned char)(0x80 | (cp & 0x3F));
        return;
    case ML_ENC_ASCII:
    case ML_ENC_LATIN1: o[0] = (unsigned char)cp; return;
    case ML_ENC_UTF16LE:
        if (cp < 0x10000) {
            o[0] = (unsigned char)cp;
            o[1] = (unsigned char)(cp >> 8);
        } else {
            unsigned v = cp - 0x10000, hi = 0xD800 + (v >> 10),
                     lo = 0xDC00 + (v & 0x3FF);
            o[0] = (unsigned char)hi;
            o[1] = (unsigned char)(hi >> 8);
            o[2] = (unsigned char)lo;
            o[3] = (unsigned char)(lo >> 8);
        }
        return;
    case ML_ENC_UTF16BE:
        if (cp < 0x10000) {
            o[0] = (unsigned char)(cp >> 8);
            o[1] = (unsigned char)cp;
        } else {
            unsigned v = cp - 0x10000, hi = 0xD800 + (v >> 10),
                     lo = 0xDC00 + (v & 0x3FF);
            o[0] = (unsigned char)(hi >> 8);
            o[1] = (unsigned char)hi;
            o[2] = (unsigned char)(lo >> 8);
            o[3] = (unsigned char)lo;
        }
        return;
    case ML_ENC_UTF32LE:
        o[0] = (unsigned char)cp;
        o[1] = (unsigned char)(cp >> 8);
        o[2] = (unsigned char)(cp >> 16);
        o[3] = (unsigned char)(cp >> 24);
        return;
    case ML_ENC_UTF32BE:
        o[0] = (unsigned char)(cp >> 24);
        o[1] = (unsigned char)(cp >> 16);
        o[2] = (unsigned char)(cp >> 8);
        o[3] = (unsigned char)cp;
        return;
    }
}

#endif /* LIBC_ICONV_ENCODE_H */
