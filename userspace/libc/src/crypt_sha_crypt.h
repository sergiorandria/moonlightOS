/*
 * crypt_sha_crypt.h - SHA-crypt key derivation and rendering engine.
 *
 * Verbatim split from crypt.c; included only by crypt.c in the libc
 * single-TU build. Not standalone: shares digest cores, tables and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_CRYPT_SHA_CRYPT_H
#define LIBC_CRYPT_SHA_CRYPT_H

static char *ml_sha_crypt(const char *key, const char *setting, char *out,
                          size_t outcap) {
    int is512 = 0;
    unsigned long rounds = 5000;
    char salt[17];
    size_t saltlen = 0, keylen;
    unsigned char alt[64], tmp[64], pbuf[256], sbuf[64];
    unsigned ds = 32; /* digest size */
    char *o;
    size_t need;
    unsigned long i;
    /* Select engine sizes. */
    if (ml_parse_setting(setting, &is512, &rounds, salt, &saltlen) != 0) {
        errno = EINVAL;
        return 0;
    }
    if (is512) ds = 64;
    keylen = strlen(key);
    if (keylen > 256) keylen = 256; /* bound working buffers */
    /* A: key + salt. */
    if (!is512) {
        ml_sha256_t ctx, altc;
        size_t cnt;
        ml_sha256_init(&ctx);
        ml_sha256_input(&ctx, key, keylen);
        ml_sha256_input(&ctx, salt, saltlen);
        /* B: key + salt + key. */
        ml_sha256_init(&altc);
        ml_sha256_input(&altc, key, keylen);
        ml_sha256_input(&altc, salt, saltlen);
        ml_sha256_input(&altc, key, keylen);
        ml_sha256_final(&altc, alt);
        for (cnt = keylen; cnt > 0; cnt--)
            ml_sha256_input(&ctx, alt + (keylen - cnt) % 32, 1);
        for (cnt = keylen; cnt > 0; cnt >>= 1) {
            if (cnt & 1) ml_sha256_input(&ctx, alt, 32);
            else ml_sha256_input(&ctx, key, keylen);
        }
        ml_sha256_final(&ctx, tmp);
        memcpy(alt, tmp, 32);
        /* P sequence. */
        ml_sha256_init(&ctx);
        for (cnt = keylen; cnt > 0; cnt--)
            ml_sha256_input(&ctx, key, keylen);
        ml_sha256_final(&ctx, tmp);
        for (cnt = 0; cnt < keylen; cnt++)
            pbuf[cnt] = tmp[cnt % 32];
        /* S sequence: salt repeated (16 + A[0]) times (Drepper). */
        ml_sha256_init(&ctx);
        for (cnt = 0; cnt < 16 + (size_t)alt[0]; cnt++)
            ml_sha256_input(&ctx, salt, saltlen);
        ml_sha256_final(&ctx, tmp);
        for (cnt = 0; cnt < saltlen; cnt++)
            sbuf[cnt] = tmp[cnt % 32];
        /* Rounds. */
        for (i = 0; i < rounds; i++) {
            ml_sha256_init(&ctx);
            if (i & 1) ml_sha256_input(&ctx, pbuf, keylen);
            else ml_sha256_input(&ctx, alt, 32);
            if (i % 3) ml_sha256_input(&ctx, sbuf, saltlen);
            if (i % 7) ml_sha256_input(&ctx, pbuf, keylen);
            if (i & 1) ml_sha256_input(&ctx, alt, 32);
            else ml_sha256_input(&ctx, pbuf, keylen);
            ml_sha256_final(&ctx, alt);
        }
    } else {
        ml_sha512_t ctx, altc;
        size_t cnt;
        ml_sha512_init(&ctx);
        ml_sha512_input(&ctx, key, keylen);
        ml_sha512_input(&ctx, salt, saltlen);
        ml_sha512_init(&altc);
        ml_sha512_input(&altc, key, keylen);
        ml_sha512_input(&altc, salt, saltlen);
        ml_sha512_input(&altc, key, keylen);
        ml_sha512_final(&altc, alt);
        for (cnt = keylen; cnt > 0; cnt--)
            ml_sha512_input(&ctx, alt + (keylen - cnt) % 64, 1);
        for (cnt = keylen; cnt > 0; cnt >>= 1) {
            if (cnt & 1) ml_sha512_input(&ctx, alt, 64);
            else ml_sha512_input(&ctx, key, keylen);
        }
        ml_sha512_final(&ctx, tmp);
        memcpy(alt, tmp, 64);
        ml_sha512_init(&ctx);
        for (cnt = keylen; cnt > 0; cnt--)
            ml_sha512_input(&ctx, key, keylen);
        ml_sha512_final(&ctx, tmp);
        for (cnt = 0; cnt < keylen; cnt++)
            pbuf[cnt] = tmp[cnt % 64];
        ml_sha512_init(&ctx);
        for (cnt = 0; cnt < 16 + (size_t)alt[0]; cnt++)
            ml_sha512_input(&ctx, salt, saltlen);
        ml_sha512_final(&ctx, tmp);
        for (cnt = 0; cnt < saltlen; cnt++)
            sbuf[cnt] = tmp[cnt % 64];
        for (i = 0; i < rounds; i++) {
            ml_sha512_init(&ctx);
            if (i & 1) ml_sha512_input(&ctx, pbuf, keylen);
            else ml_sha512_input(&ctx, alt, 64);
            if (i % 3) ml_sha512_input(&ctx, sbuf, saltlen);
            if (i % 7) ml_sha512_input(&ctx, pbuf, keylen);
            if (i & 1) ml_sha512_input(&ctx, alt, 64);
            else ml_sha512_input(&ctx, pbuf, keylen);
            ml_sha512_final(&ctx, alt);
        }
    }
    /* Render "$5$salt$hash" (rounds= prefix when non-default). */
    o = out;
    need = 3 + saltlen + 1 + (is512 ? 86 : 43) + 1;
    if (rounds != 5000) need += 16;
    if (need > outcap) {
        errno = ERANGE;
        return 0;
    }
    *o++ = '$';
    *o++ = is512 ? '6' : '5';
    *o++ = '$';
    if (rounds != 5000) {
        o += snprintf(o, outcap - (size_t)(o - out), "rounds=%lu$",
                      rounds);
    }
    memcpy(o, salt, saltlen);
    o += saltlen;
    *o++ = '$';
    if (!is512) {
        ml_b64_3(alt, 0, 10, 20, 4, o); o += 4;
        ml_b64_3(alt, 21, 1, 11, 4, o); o += 4;
        ml_b64_3(alt, 12, 22, 2, 4, o); o += 4;
        ml_b64_3(alt, 3, 13, 23, 4, o); o += 4;
        ml_b64_3(alt, 24, 4, 14, 4, o); o += 4;
        ml_b64_3(alt, 15, 25, 5, 4, o); o += 4;
        ml_b64_3(alt, 6, 16, 26, 4, o); o += 4;
        ml_b64_3(alt, 27, 7, 17, 4, o); o += 4;
        ml_b64_3(alt, 18, 28, 8, 4, o); o += 4;
        ml_b64_3(alt, 9, 19, 29, 4, o); o += 4;
        ml_b64_3z(31, 30, alt, o); o += 3;
    } else {
        ml_b64_3(alt, 0, 21, 42, 4, o); o += 4;
        ml_b64_3(alt, 22, 43, 1, 4, o); o += 4;
        ml_b64_3(alt, 44, 2, 23, 4, o); o += 4;
        ml_b64_3(alt, 3, 24, 45, 4, o); o += 4;
        ml_b64_3(alt, 25, 46, 4, 4, o); o += 4;
        ml_b64_3(alt, 47, 5, 26, 4, o); o += 4;
        ml_b64_3(alt, 6, 27, 48, 4, o); o += 4;
        ml_b64_3(alt, 28, 49, 7, 4, o); o += 4;
        ml_b64_3(alt, 50, 8, 29, 4, o); o += 4;
        ml_b64_3(alt, 9, 30, 51, 4, o); o += 4;
        ml_b64_3(alt, 31, 52, 10, 4, o); o += 4;
        ml_b64_3(alt, 53, 11, 32, 4, o); o += 4;
        ml_b64_3(alt, 12, 33, 54, 4, o); o += 4;
        ml_b64_3(alt, 34, 55, 13, 4, o); o += 4;
        ml_b64_3(alt, 56, 14, 35, 4, o); o += 4;
        ml_b64_3(alt, 15, 36, 57, 4, o); o += 4;
        ml_b64_3(alt, 37, 58, 16, 4, o); o += 4;
        ml_b64_3(alt, 59, 17, 38, 4, o); o += 4;
        ml_b64_3(alt, 18, 39, 60, 4, o); o += 4;
        ml_b64_3(alt, 40, 61, 19, 4, o); o += 4;
        ml_b64_3(alt, 62, 20, 41, 4, o); o += 4;
        {
            /* Tail pair over alt[63] only (top bytes explicit zero). */
            unsigned w = (unsigned)alt[63];
            int i;
            for (i = 0; i < 2; i++) {
                o[i] = ml_itoa64[w & 0x3F];
                w >>= 6;
            }
            o += 2;
        }
    }
    *o = '\0';
    (void)ds;
    return out;
}

#endif /* LIBC_CRYPT_SHA_CRYPT_H */
