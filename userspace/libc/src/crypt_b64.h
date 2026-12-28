/*
 * crypt_b64.h - SHA-crypt base64 alphabet and encoders.
 *
 * Verbatim split from crypt.c; included only by crypt.c in the libc
 * single-TU build. Not standalone: shares digest cores, tables and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_CRYPT_B64_H
#define LIBC_CRYPT_B64_H

/* ================= SHA-crypt ($5$/$6$) ================= */

static const char ml_itoa64[] =
    "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

static void ml_b64_3(const unsigned char *src, int b2, int b1, int b0,
                     int n, char *dst) {
    unsigned w = ((unsigned)src[b2] << 16) | ((unsigned)src[b1] << 8) |
                 (unsigned)src[b0];
    int i;
    for (i = 0; i < n; i++) {
        dst[i] = ml_itoa64[w & 0x3F];
        w >>= 6;
    }
}

/* Final triple: the top byte is an explicit zero (Drepper passes a
 * literal 0, not alt[0]: 3 chars consume 18 bits, so alt[0] would
 * leak into the last character). */
static void ml_b64_3z(int b1, int b0, const unsigned char *src, char *dst) {
    unsigned w = ((unsigned)src[b1] << 8) | (unsigned)src[b0];
    int i;
    for (i = 0; i < 3; i++) {
        dst[i] = ml_itoa64[w & 0x3F];
        w >>= 6;
    }
}

#endif /* LIBC_CRYPT_B64_H */
