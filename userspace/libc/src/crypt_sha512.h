/*
 * crypt_sha512.h - local SHA-512 digest core.
 *
 * Verbatim split from crypt.c; included only by crypt.c in the libc
 * single-TU build. Not standalone: shares digest cores, tables and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_CRYPT_SHA512_H
#define LIBC_CRYPT_SHA512_H

/* ================= SHA-512 ================= */

typedef struct {
    uint64_t h[8];
    uint64_t total_lo, total_hi;
    unsigned char buf[128];
    size_t buflen;
} ml_sha512_t;

static const uint64_t ml_sha512_k[80] = {
    0x428A2F98D728AE22ull, 0x7137449123EF65CDull, 0xB5C0FBCFEC4D3B2Full,
    0xE9B5DBA58189DBBCull, 0x3956C25BF348B538ull, 0x59F111F1B605D019ull,
    0x923F82A4AF194F9Bull, 0xAB1C5ED5DA6D8118ull, 0xD807AA98A3030242ull,
    0x12835B0145706FBEull, 0x243185BE4EE4B28Cull, 0x550C7DC3D5FFB4E2ull,
    0x72BE5D74F27B896Full, 0x80DEB1FE3B1696B1ull, 0x9BDC06A725C71235ull,
    0xC19BF174CF692694ull, 0xE49B69C19EF14AD2ull, 0xEFBE4786384F25E3ull,
    0x0FC19DC68B8CD5B5ull, 0x240CA1CC77AC9C65ull, 0x2DE92C6F592B0275ull,
    0x4A7484AA6EA6E483ull, 0x5CB0A9DCBD41FBD4ull, 0x76F988DA831153B5ull,
    0x983E5152EE66DFABull, 0xA831C66D2DB43210ull, 0xB00327C898FB213Full,
    0xBF597FC7BEEF0EE4ull,     0xC6E00BF33DA88FC2ull, 0xD5A79147930AA725ull,
    0x06CA6351E003826Full, 0x142929670A0E6E70ull, 0x27B70A8546D22FFCull,
    0x2E1B21385C26C926ull, 0x4D2C6DFC5AC42AEDull, 0x53380D139D95B3DFull,
    0x650A73548BAF63DEull, 0x766A0ABB3C77B2A8ull, 0x81C2C92E47EDAEE6ull,
    0x92722C851482353Bull, 0xA2BFE8A14CF10364ull, 0xA81A664BBC423001ull,
    0xC24B8B70D0F89791ull, 0xC76C51A30654BE30ull, 0xD192E819D6EF5218ull,
    0xD69906245565A910ull, 0xF40E35855771202Aull, 0x106AA07032BBD1B8ull,
    0x19A4C116B8D2D0C8ull, 0x1E376C085141AB53ull, 0x2748774CDF8EEB99ull,
    0x34B0BCB5E19B48A8ull, 0x391C0CB3C5C95A63ull, 0x4ED8AA4AE3418ACBull,
    0x5B9CCA4F7763E373ull, 0x682E6FF3D6B2B8A3ull, 0x748F82EE5DEFB2FCull,
    0x78A5636F43172F60ull, 0x84C87814A1F0AB72ull, 0x8CC702081A6439ECull,
    0x90BEFFFA23631E28ull, 0xA4506CEBDE82BDE9ull, 0xBEF9A3F7B2C67915ull,
    0xC67178F2E372532Bull, 0xCA273ECEEA26619Cull, 0xD186B8C721C0C207ull,
    0xEADA7DD6CDE0EB1Eull, 0xF57D4F7FEE6ED178ull, 0x06F067AA72176FBAull,
    0x0A637DC5A2C898A6ull, 0x113F9804BEF90DAEull, 0x1B710B35131C471Bull,
    0x28DB77F523047D84ull, 0x32CAAB7B40C72493ull, 0x3C9EBE0A15C9BEBCull,
    0x431D67C49C100D4Cull, 0x4CC5D4BECB3E42B6ull, 0x597F299CFC657E2Aull,
    0x5FCB6FAB3AD6FAECull, 0x6C44198C4A475817ull,
};

static void ml_sha512_block(ml_sha512_t *c, const unsigned char *p) {
    uint64_t w[80], a, b, cc, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = ((uint64_t)p[i * 8] << 56) | ((uint64_t)p[i * 8 + 1] << 48) |
               ((uint64_t)p[i * 8 + 2] << 40) | ((uint64_t)p[i * 8 + 3] << 32) |
               ((uint64_t)p[i * 8 + 4] << 24) | ((uint64_t)p[i * 8 + 5] << 16) |
               ((uint64_t)p[i * 8 + 6] << 8) | (uint64_t)p[i * 8 + 7];
    for (i = 16; i < 80; i++) {
        uint64_t s0 = (w[i - 15] >> 1 | w[i - 15] << 63) ^
                      (w[i - 15] >> 8 | w[i - 15] << 56) ^ (w[i - 15] >> 7);
        uint64_t s1 = (w[i - 2] >> 19 | w[i - 2] << 45) ^
                      (w[i - 2] >> 61 | w[i - 2] << 3) ^ (w[i - 2] >> 6);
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
    for (i = 0; i < 80; i++) {
        uint64_t S1 = (e >> 14 | e << 50) ^ (e >> 18 | e << 46) ^
                      (e >> 41 | e << 23);
        uint64_t ch = (e & f) ^ (~e & g);
        t1 = h + S1 + ch + ml_sha512_k[i] + w[i];
        {
            uint64_t S0 = (a >> 28 | a << 36) ^ (a >> 34 | a << 30) ^
                          (a >> 39 | a << 25);
            uint64_t maj = (a & b) ^ (a & cc) ^ (b & cc);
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
    c->h[0] += a;
    c->h[1] += b;
    c->h[2] += cc;
    c->h[3] += d;
    c->h[4] += e;
    c->h[5] += f;
    c->h[6] += g;
    c->h[7] += h;
}

static void ml_sha512_init(ml_sha512_t *c) {
    c->h[0] = 0x6A09E667F3BCC908ull;
    c->h[1] = 0xBB67AE8584CAA73Bull;
    c->h[2] = 0x3C6EF372FE94F82Bull;
    c->h[3] = 0xA54FF53A5F1D36F1ull;
    c->h[4] = 0x510E527FADE682D1ull;
    c->h[5] = 0x9B05688C2B3E6C1Full;
    c->h[6] = 0x1F83D9ABFB41BD6Bull;
    c->h[7] = 0x5BE0CD19137E2179ull;
    c->total_lo = 0;
    c->total_hi = 0;
    c->buflen = 0;
}

static void ml_sha512_input(ml_sha512_t *c, const void *data, size_t n) {
    const unsigned char *p = data;
    uint64_t nl = c->total_lo + (uint64_t)n;
    if (nl < c->total_lo) c->total_hi++;
    c->total_lo = nl;
    while (n) {
        size_t take = 128 - c->buflen;
        if (take > n) take = n;
        memcpy(c->buf + c->buflen, p, take);
        c->buflen += take;
        p += take;
        n -= take;
        if (c->buflen == 128) {
            ml_sha512_block(c, c->buf);
            c->buflen = 0;
        }
    }
}

static void ml_sha512_final(ml_sha512_t *c, unsigned char out[64]) {
    /* Length in bits, 128-bit big-endian (high word first). */
    uint64_t hi = (c->total_hi << 3) | (c->total_lo >> 61);
    uint64_t lo = c->total_lo << 3;
    unsigned char pad = 0x80, zero = 0;
    int i;
    ml_sha512_input(c, &pad, 1);
    while (c->buflen != 112) ml_sha512_input(c, &zero, 1);
    for (i = 7; i >= 0; i--) {
        unsigned char b = (unsigned char)(hi >> (i * 8));
        ml_sha512_input(c, &b, 1);
    }
    for (i = 7; i >= 0; i--) {
        unsigned char b = (unsigned char)(lo >> (i * 8));
        ml_sha512_input(c, &b, 1);
    }
    for (i = 0; i < 8; i++) {
        int k;
        for (k = 0; k < 8; k++)
            out[i * 8 + k] = (unsigned char)(c->h[i] >> ((7 - k) * 8));
    }
}

#endif /* LIBC_CRYPT_SHA512_H */
