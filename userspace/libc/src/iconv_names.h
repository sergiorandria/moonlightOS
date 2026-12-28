/*
 * iconv_names.h - encoding name normalization and lookup.
 *
 * Verbatim split from iconv.c; included only by iconv.c in the
 * libc single-TU build. Not standalone: shares encoding types and
 * descriptor state defined in earlier unity headers.
 */
#ifndef LIBC_ICONV_NAMES_H
#define LIBC_ICONV_NAMES_H

static void ml_norm(const char *s, char *o, size_t cap) {
    size_t n = 0;
    while (*s && n + 1 < cap) {
        char c = *s++;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c == '-' || c == '_') continue;
        o[n++] = c;
    }
    o[n] = '\0';
}

static int ml_enc_of(const char *name, ml_enc_t *e) {
    char b[32];
    ml_norm(name, b, sizeof(b));
    if (!strcmp(b, "UTF8")) { *e = ML_ENC_UTF8; return 0; }
    if (!strcmp(b, "ASCII") || !strcmp(b, "USASCII")) {
        *e = ML_ENC_ASCII;
        return 0;
    }
    if (!strcmp(b, "ISO88591") || !strcmp(b, "LATIN1")) {
        *e = ML_ENC_LATIN1;
        return 0;
    }
    if (!strcmp(b, "UTF16") || !strcmp(b, "UTF16LE")) {
        *e = ML_ENC_UTF16LE;
        return 0;
    }
    if (!strcmp(b, "UTF16BE")) { *e = ML_ENC_UTF16BE; return 0; }
    if (!strcmp(b, "UTF32") || !strcmp(b, "UTF32LE")) {
        *e = ML_ENC_UTF32LE;
        return 0;
    }
    if (!strcmp(b, "UTF32BE")) { *e = ML_ENC_UTF32BE; return 0; }
    return -1;
}

#endif /* LIBC_ICONV_NAMES_H */
