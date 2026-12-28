/*
 * crypt_sha256.h - local SHA-256 digest core.
 *
 * Verbatim split from crypt.c; included only by crypt.c in the libc
 * single-TU build. Not standalone: shares digest cores, tables and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_CRYPT_SHA256_H
#define LIBC_CRYPT_SHA256_H

/* ================= SHA-256 ================= */

typedef struct {
    uint32_t h[8];
    uint64_t total;
    unsigned char buf[64];
    size_t buflen;
} ml_sha256_t;

static const uint32_t ml_sha256_k[64] = {
    0x428A2F98u, 0x71374491u, 0xB5C0FBCFu, 0xE9B5DBA5u, 0x3956C25Bu,
    0x59F111F1u, 0x923F82A4u, 0xAB1C5ED5u, 0xD807AA98u, 0x12835B01u,
    0x243185BEu, 0x550C7DC3u, 0x72BE5D74u, 0x80DEB1FEu, 0x9BDC06A7u,
    0xC19BF174u, 0xE49B69C1u, 0xEFBE4786u, 0x0FC19DC6u, 0x240CA1CCu,
    0x2DE92C6Fu, 0x4A7484AAu, 0x5CB0A9DCu, 0x76F988DAu, 0x983E5152u,
    0xA831C66Du, 0xB00327C8u, 0xBF597FC7u, 0xC6E00BF3u, 0xD5A79147u,
    0x06CA6351u, 0x14292967u, 0x27B70A85u, 0x2E1B2138u, 0x4D2C6DFCu,
    0x53380D13u, 0x650A7354u, 0x766A0ABBu, 0x81C2C92Eu, 0x92722C85u,
    0xA2BFE8A1u, 0xA81A664Bu, 0xC24B8B70u, 0xC76C51A3u, 0xD192E819u,
    0xD6990624u, 0xF40E3585u, 0x106AA070u, 0x19A4C116u, 0x1E376C08u,
    0x2748774Cu, 0x34B0BCB5u, 0x391C0CB3u, 0x4ED8AA4Au, 0x5B9CCA4Fu,
    0x682E6FF3u, 0x748F82EEu, 0x78A5636Fu, 0x84C87814u, 0x8CC70208u,
    0x90BEFFFAu, 0xA4506CEBu, 0xBEF9A3F7u, 0xC67178F2u,
};

static void ml_sha256_block(ml_sha256_t *c, const unsigned char *p) {
    uint32_t w[64], a, b, cc, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
               ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 =
            (w[i - 15] >> 7 | w[i - 15] << 25) ^
            (w[i - 15] >> 18 | w[i - 15] << 14) ^ (w[i - 15] >> 3);
        uint32_t s1 =
            (w[i - 2] >> 17 | w[i - 2] << 15) ^
            (w[i - 2] >> 19 | w[i - 2] << 13) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = c->h[0];
    b = c->h[1];
    cc = c->h[2];
    d = c->h[3];
    e = c->h[4];
    f = c->h[5];
    g = c->h[6];
    h = c->h[7];
    {
        for (i = 0; i < 64; i++) {
            uint32_t S1 = (e >> 6 | e << 26) ^ (e >> 11 | e << 21) ^
                          (e >> 25 | e << 7);
            uint32_t ch = (e & f) ^ (~e & g);
            t1 = h + S1 + ch + ml_sha256_k[i] + w[i];
            {
                uint32_t S0 = (a >> 2 | a << 30) ^ (a >> 13 | a << 19) ^
                              (a >> 22 | a << 10);
                uint32_t maj = (a & b) ^ (a & cc) ^ (b & cc);
                t2 = S0 + maj;
            }
            h = g;
            g = f;
            f = e;
            e = d + t1;
            d = cc;
            cc = b;
            b = a;
            a = t1 + t2;
        }
    }
    c->h[0] += a;
    c->h[1] += b;
    c->h[2] += cc;
    c->h[3] += d;
    c->h[4] += e;
    c->h[5] += f;
    c->h[6] += g;
    c->h[7] += h;
}

static void ml_sha256_init(ml_sha256_t *c) {
    c->h[0] = 0x6A09E667u;
    c->h[1] = 0xBB67AE85u;
    c->h[2] = 0x3C6EF372u;
    c->h[3] = 0xA54FF53Au;
    c->h[4] = 0x510E527Fu;
    c->h[5] = 0x9B05688Cu;
    c->h[6] = 0x1F83D9ABu;
    c->h[7] = 0x5BE0CD19u;
    c->total = 0;
    c->buflen = 0;
}

static void ml_sha256_input(ml_sha256_t *c, const void *data, size_t n) {
    const unsigned char *p = data;
    c->total += n;
    while (n) {
        size_t take = 64 - c->buflen;
        if (take > n) take = n;
        memcpy(c->buf + c->buflen, p, take);
        c->buflen += take;
        p += take;
        n -= take;
        if (c->buflen == 64) {
            ml_sha256_block(c, c->buf);
            c->buflen = 0;
        }
    }
}

static void ml_sha256_final(ml_sha256_t *c, unsigned char out[32]) {
    uint64_t bits = c->total * 8;
    unsigned char pad = 0x80, zero = 0;
    int i;
    ml_sha256_input(c, &pad, 1);
    while (c->buflen != 56) ml_sha256_input(c, &zero, 1);
    for (i = 7; i >= 0; i--) {
        unsigned char b = (unsigned char)(bits >> (i * 8));
        ml_sha256_input(c, &b, 1);
    }
    for (i = 0; i < 8; i++) {
        out[i * 4] = (unsigned char)(c->h[i] >> 24);
        out[i * 4 + 1] = (unsigned char)(c->h[i] >> 16);
        out[i * 4 + 2] = (unsigned char)(c->h[i] >> 8);
        out[i * 4 + 3] = (unsigned char)c->h[i];
    }
}

#endif /* LIBC_CRYPT_SHA256_H */
