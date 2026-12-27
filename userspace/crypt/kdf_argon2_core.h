/*
 * kdf_argon2_core.h - Argon2id constants, LE codec and BLAKE2b/H-prime.
 *
 * Verbatim split from kdf_production.h; included only by that header.
 * Not standalone: shares production constants and helpers defined in
 * earlier unity headers.
 */
#ifndef KDF_ARGON2_CORE_H
#define KDF_ARGON2_CORE_H

/* ============================================================================
 * ARGON2id IMPLEMENTATION (RFC 9106, version 0x13, type id = 2)
 * ============================================================================ */

/* Real Argon2id, ported from the P-H-C reference (CC0/Apache-2.0) to
 * freestanding C99: no malloc, no host calls, hand loops with bounds,
 * LE-explicit block codec (reference load64/store64 are LE-exact, so the
 * vectors match on any endianness). Single-threaded lane schedule
 * (reference fill_memory_blocks_st order).
 *
 * Memory comes from the caller: argon2id_kdf_with_mem / argon2id_kdf_ext
 * take a scratch buffer sized via argon2id_blocks() (nblocks * 1024
 * bytes). The plain argon2id_kdf() wrapper keeps the original signature
 * for small-memory callers (<= ARGON2_KDF_LOCAL_MAX_KB via a stack
 * buffer) and fails closed beyond that: vault/cryptblk ELFs must use
 * the _with_mem form with frame-allocated memory (their 8 KB U-stacks
 * cannot hold the 64 MiB production area).
 *
 * All secret-bearing temporaries (H0, address blocks, compression state,
 * final accumulator, whole memory area) are crypt_wipe'd. */

#define ARGON2_VERSION_NUMBER 0x13UL
#define ARGON2_TYPE_ID 2UL
#define ARGON2_SYNC_POINTS 4UL
#define ARGON2_BLOCK_BYTES 1024UL
#define ARGON2_QWORDS_IN_BLOCK 128UL
#define ARGON2_ADDRESSES_IN_BLOCK 128UL
#define ARGON2_PREHASH_DIGEST_LENGTH 64UL
#define ARGON2_PREHASH_SEED_LENGTH 72UL

/* Stack budget of the plain argon2id_kdf() wrapper (host/test use). */
#define ARGON2_KDF_LOCAL_MAX_KB 32UL

/* Tag-length cap for this header (reference allows more; 1 KiB covers
 * every KDF use here while keeping the H' loop bounded and sane). */
#define ARGON2_TAG_MAX 1024UL

/* ---- 64-bit LE codec + rotate (32-bit halves live in aead.h). ---- */

static inline uint64_t a2_rotr64(uint64_t x, unsigned n)
{
    return (uint64_t)((x >> n) | (x << (64 - n)));
}

static inline uint64_t a2_ld64le(const uint8_t *p)
{
    unsigned i;
    uint64_t v = 0;
    for (i = 0; i < 8; i++) /* bound: 8 */
        v |= ((uint64_t)p[i]) << (8 * i);
    return v;
}

static inline void a2_st64le(uint8_t *p, uint64_t v)
{
    unsigned i;
    for (i = 0; i < 8; i++) /* bound: 8 */
        p[i] = (uint8_t)(v >> (8 * i));
}

/* ---- BLAKE2b (RFC 7693, unkeyed: key_length = 0, fanout = 1, depth = 1).
 * Only the unkeyed form is needed (Argon2 never uses a keyed BLAKE2b). ---- */

static const uint64_t A2_BLAKE2B_IV[8] = {
    0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL,
    0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
    0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL,
    0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL
};

static const uint8_t A2_SIGMA[12][16] = {
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15},
    {14,10, 4, 8, 9,15,13, 6, 1,12, 0, 2,11, 7, 5, 3},
    {11, 8,12, 0, 5, 2,15,13,10,14, 3, 6, 7, 1, 9, 4},
    { 7, 9, 3, 1,13,12,11,14, 2, 6, 5,10, 4, 0,15, 8},
    { 9, 0, 5, 7, 2, 4,10,15,14, 1,11,12, 6, 8, 3,13},
    { 2,12, 6,10, 0,11, 8, 3, 4,13, 7, 5,15,14, 1, 9},
    {12, 5, 1,15,14,13, 4,10, 0, 7, 6, 3, 9, 2, 8,11},
    {13,11, 7,14,12, 1, 3, 9, 5, 0,15, 4, 8, 6, 2,10},
    { 6,15,14, 9,11, 3, 0, 8,12, 2,13, 7, 1, 4,10, 5},
    {10, 2, 8, 4, 7, 6, 1, 5,15,11, 9,14, 3,12,13, 0},
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15},
    {14,10, 4, 8, 9,15,13, 6, 1,12, 0, 2,11, 7, 5, 3},
};

typedef struct {
    uint64_t h[8];
    uint8_t buf[128];
    unsigned long nbuf; /* staged bytes, always <= 128 */
    uint64_t t0;        /* byte counter, low */
    uint64_t t1;        /* byte counter, high (carry) */
} a2_blake2b_ctx;

/* BLAKE2b G with message words (RFC 7693 section 3.1). */
static inline void a2_blake_g(uint64_t *a, uint64_t *b, uint64_t *c,
                              uint64_t *d, uint64_t x, uint64_t y)
{
    *a = *a + *b + x;
    *d = a2_rotr64(*d ^ *a, 32);
    *c = *c + *d;
    *b = a2_rotr64(*b ^ *c, 24);
    *a = *a + *b + y;
    *d = a2_rotr64(*d ^ *a, 16);
    *c = *c + *d;
    *b = a2_rotr64(*b ^ *c, 63);
}

/* BlaMka G without message (Argon2 compression, Lyra design). */
static inline uint64_t a2_fblamka(uint64_t x, uint64_t y)
{
    return x + y + (uint64_t)2U * (x & 0xffffffffULL) * (y & 0xffffffffULL);
}

static inline void a2_nomsg_g(uint64_t *a, uint64_t *b, uint64_t *c,
                              uint64_t *d)
{
    *a = a2_fblamka(*a, *b);
    *d = a2_rotr64(*d ^ *a, 32);
    *c = a2_fblamka(*c, *d);
    *b = a2_rotr64(*b ^ *c, 24);
    *a = a2_fblamka(*a, *b);
    *d = a2_rotr64(*d ^ *a, 16);
    *c = a2_fblamka(*c, *d);
    *b = a2_rotr64(*b ^ *c, 63);
}

static inline void a2_compress(a2_blake2b_ctx *c, const uint8_t blk[128],
                               int last)
{
    uint64_t m[16];
    uint64_t v[16];
    unsigned i, r;
    for (i = 0; i < 16; i++) /* bound: 16 */
        m[i] = a2_ld64le(blk + 8 * i);
    for (i = 0; i < 8; i++) /* bound: 8 */
        v[i] = c->h[i];
    v[8] = A2_BLAKE2B_IV[0]; v[9] = A2_BLAKE2B_IV[1];
    v[10] = A2_BLAKE2B_IV[2]; v[11] = A2_BLAKE2B_IV[3];
    v[12] = A2_BLAKE2B_IV[4]; v[13] = A2_BLAKE2B_IV[5];
    v[14] = A2_BLAKE2B_IV[6]; v[15] = A2_BLAKE2B_IV[7];
    v[12] ^= c->t0;
    v[13] ^= c->t1;
    if (last)
        v[14] = ~v[14];
    for (r = 0; r < 12; r++) { /* bound: 12 */
        const uint8_t *s = A2_SIGMA[r % 10];
        a2_blake_g(&v[0], &v[4], &v[8], &v[12], m[s[0]], m[s[1]]);
        a2_blake_g(&v[1], &v[5], &v[9], &v[13], m[s[2]], m[s[3]]);
        a2_blake_g(&v[2], &v[6], &v[10], &v[14], m[s[4]], m[s[5]]);
        a2_blake_g(&v[3], &v[7], &v[11], &v[15], m[s[6]], m[s[7]]);
        a2_blake_g(&v[0], &v[5], &v[10], &v[15], m[s[8]], m[s[9]]);
        a2_blake_g(&v[1], &v[6], &v[11], &v[12], m[s[10]], m[s[11]]);
        a2_blake_g(&v[2], &v[7], &v[8], &v[13], m[s[12]], m[s[13]]);
        a2_blake_g(&v[3], &v[4], &v[9], &v[14], m[s[14]], m[s[15]]);
    }
    for (i = 0; i < 8; i++) /* bound: 8 */
        c->h[i] ^= v[i] ^ v[i + 8];
}

static inline void a2_blake2b_init(a2_blake2b_ctx *c, unsigned outlen)
{
    unsigned i;
    for (i = 0; i < 8; i++) /* bound: 8 */
        c->h[i] = A2_BLAKE2B_IV[i];
    /* param block: digest_length || key_length(0) || fanout(1) || depth(1). */
    c->h[0] ^= (uint64_t)0x01010000UL ^ (uint64_t)outlen;
    c->nbuf = 0;
    c->t0 = 0;
    c->t1 = 0;
}

/* d may be NULL iff n == 0 (never dereferenced then). */
static inline void a2_blake2b_update(a2_blake2b_ctx *c, const uint8_t *d,
                                     unsigned long n)
{
    while (n > 0) { /* bound: caller len, drained in <=128B takes */
        unsigned long take;
        unsigned long i;
        if (c->nbuf == 128) {
            /* Full block staged and more input follows: not the last. */
            a2_compress(c, c->buf, 0);
            c->nbuf = 0;
        }
        take = 128 - c->nbuf;
        if (take > n)
            take = n;
        for (i = 0; i < take; i++) /* bound: 128 */
            c->buf[c->nbuf + i] = d[i];
        c->nbuf += take;
        c->t0 += (uint64_t)take;
        if (c->t0 < (uint64_t)take)
            c->t1++;
        d += take;
        n -= take;
    }
}

static inline void a2_blake2b_final(a2_blake2b_ctx *c, uint8_t *out,
                                    unsigned outlen)
{
    uint8_t tmp[64];
    unsigned long i;
    for (i = c->nbuf; i < 128; i++) /* bound: 128 */
        c->buf[i] = 0;
    a2_compress(c, c->buf, 1);
    for (i = 0; i < 8; i++) /* bound: 8 */
        a2_st64le(tmp + 8 * i, c->h[i]);
    for (i = 0; i < outlen; i++) /* bound: outlen <= 64 */
        out[i] = tmp[i];
    crypt_wipe(tmp, sizeof(tmp));
}

/* One-shot unkeyed BLAKE2b. msg may be NULL iff msglen == 0.
 * Returns 0 ok, -1 on bad args (NULL out, outlen 0 or over 64). */
static inline int a2_blake2b(const uint8_t *msg, unsigned long msglen,
                             uint8_t *out, unsigned outlen)
{
    a2_blake2b_ctx c;
    if (!out || outlen == 0 || outlen > 64)
        return -1;
    if (msglen && !msg)
        return -1;
    a2_blake2b_init(&c, outlen);
    a2_blake2b_update(&c, msg, msglen);
    a2_blake2b_final(&c, out, outlen);
    crypt_wipe(&c, sizeof(c));
    return 0;
}

/* H' variable-length hash (reference blake2b_long): LE32(outlen) induction
 * plus 32-byte chaining for outputs over 64 bytes. Returns 0 ok, -1 args. */
static inline int a2_hash_long(uint8_t *out, unsigned long outlen,
                              const uint8_t *in, unsigned long inlen)
{
    a2_blake2b_ctx c;
    uint8_t tmp[64];
    uint8_t le[4];
    unsigned long i;
    unsigned long off = 0;
    unsigned long remain;
    if (!out || outlen == 0 || outlen > ARGON2_TAG_MAX)
        return -1;
    if (inlen && !in)
        return -1;
    crypt_st32le(le, (uint32_t)outlen);
    if (outlen <= 64) {
        a2_blake2b_init(&c, (unsigned)outlen);
        a2_blake2b_update(&c, le, 4);
        a2_blake2b_update(&c, in, inlen);
        a2_blake2b_final(&c, tmp, (unsigned)outlen);
        for (i = 0; i < outlen; i++) /* bound: outlen <= 64 */
            out[i] = tmp[i];
        crypt_wipe(tmp, sizeof(tmp));
        crypt_wipe(&c, sizeof(c));
        crypt_wipe(le, sizeof(le));
        return 0;
    }
    remain = outlen - 32;
    a2_blake2b_init(&c, 64);
    a2_blake2b_update(&c, le, 4);
    a2_blake2b_update(&c, in, inlen);
    a2_blake2b_final(&c, tmp, 64);
    for (i = 0; i < 32; i++) /* bound: 32 */
        out[i] = tmp[i];
    off = 32;
    while (remain > 64) { /* bound: (outlen-32)/32 takes */
        a2_blake2b_init(&c, 64);
        a2_blake2b_update(&c, tmp, 64);
        a2_blake2b_final(&c, tmp, 64);
        for (i = 0; i < 32; i++) /* bound: 32 */
            out[off + i] = tmp[i];
        off += 32;
        remain -= 32;
    }
    a2_blake2b_init(&c, (unsigned)remain);
    a2_blake2b_update(&c, tmp, 64);
    a2_blake2b_final(&c, tmp, (unsigned)remain);
    for (i = 0; i < remain; i++) /* bound: remain <= 64 */
        out[off + i] = tmp[i];
    crypt_wipe(tmp, sizeof(tmp));
    crypt_wipe(&c, sizeof(c));
    crypt_wipe(le, sizeof(le));
    return 0;
}

#endif /* KDF_ARGON2_CORE_H */
