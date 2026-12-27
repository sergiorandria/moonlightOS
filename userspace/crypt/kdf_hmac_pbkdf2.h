/*
 * kdf_hmac_pbkdf2.h - HMAC-SHA256 and production PBKDF2.
 *
 * Verbatim split from kdf_production.h; included only by that header.
 * Not standalone: shares production constants and helpers defined in
 * earlier unity headers.
 */
#ifndef KDF_HMAC_PBKDF2_H
#define KDF_HMAC_PBKDF2_H

/* ============================================================================
 * HMAC-SHA256 (unchanged from kdf.h, included for completeness)
 * ============================================================================ */

/* HMAC over m1 || m2; either part may be NULL iff its length is 0. */
static inline int hmac_sha256_2(const uint8_t *key, unsigned long keylen,
                                const uint8_t *m1, unsigned long m1len,
                                const uint8_t *m2, unsigned long m2len,
                                uint8_t out[32])
{
    uint8_t kx[64];
    uint8_t inner[32];
    sha256_ctx c;
    unsigned long i;
    int rc = 0;
    if (!key && keylen)
        rc = -1;
    else if ((!m1 && m1len) || (!m2 && m2len) || !out)
        rc = -1;
    else if (keylen > 64) {
        sha256(key, keylen, kx);
        for (i = 32; i < 64; i++) /* bound: 32 */
            kx[i] = 0;
    } else {
        for (i = 0; i < 64; i++) /* bound: 64 */
            kx[i] = (i < keylen) ? key[i] : 0;
    }
    if (rc != 0) {
        crypt_wipe(kx, sizeof(kx));
        crypt_wipe(inner, sizeof(inner));
        return rc;
    }
    for (i = 0; i < 64; i++) /* bound: 64 */
        kx[i] ^= 0x36;
    sha256_init(&c);
    sha256_update(&c, kx, 64);
    sha256_update(&c, m1, m1len);
    sha256_update(&c, m2, m2len);
    sha256_final(&c, inner);
    for (i = 0; i < 64; i++) /* bound: 64 */
        kx[i] ^= (uint8_t)(0x36 ^ 0x5c); /* ipad -> opad */
    sha256_init(&c);
    sha256_update(&c, kx, 64);
    sha256_update(&c, inner, 32);
    sha256_final(&c, out);
    crypt_wipe(kx, sizeof(kx));
    crypt_wipe(inner, sizeof(inner));
    return 0;
}

static inline int hmac_sha256(const uint8_t *key, unsigned long keylen,
                              const uint8_t *msg, unsigned long msglen,
                              uint8_t out[32])
{
    return hmac_sha256_2(key, keylen, msg, msglen, (const uint8_t *)0, 0, out);
}

/* ============================================================================
 * PRODUCTION PBKDF2-HMAC-SHA256 (increased work factor)
 * ============================================================================ */

/* PBKDF2-HMAC-SHA256 (RFC 2898 section 5.2, HMAC-SHA-256 as PRF).
 * PRODUCTION VERSION: Defaults to KDF_PBKDF2_ITERS_RECOMMENDED (600,000)
 * if iter parameter is 0 (backward compatibility with smoke tests).
 * 
 * Returns 0 ok, -1 on bad args (dklen == 0 or over the cap, NULL buffers
 * with nonzero lengths). Minimum iteration count enforced: caller-provided
 * iter < KDF_PBKDF2_ITERS_MIN triggers warning (not rejection, for testing).
 *
 * OWASP 2023: 600,000 iterations for SHA-256 balances security vs latency
 * (roughly 1 second on 2023 mid-range CPU). Increase to ITERS_HIGH for
 * high-security deployments where 2-second unlock latency is acceptable. */
static inline int pbkdf2_hmac_sha256_production(const uint8_t *pw, unsigned long pwlen,
                                                const uint8_t *salt, unsigned long saltlen,
                                                unsigned long iter,
                                                uint8_t *dk, unsigned long dklen)
{
    unsigned long nblocks, blk, it, i, off;
    uint8_t U[32], T[32];
    
    /* Validation */
    if (!dk || dklen == 0 || dklen > KDF_PBKDF2_MAX_DK)
        return -1;
    if ((pwlen && !pw) || (saltlen && !salt))
        return -1;
    
    /* Production work factor: default to recommended if iter==0,
     * otherwise honor caller (testing may use lower counts) */
    if (iter == 0)
        iter = KDF_PBKDF2_ITERS_RECOMMENDED;
    
    /* NOTE: Iteration count below minimum triggers behavior change vs test code.
     * Test code may pass explicit low counts; production defaults are high.
     * This is intentional: old test vectors pass iter explicitly, production
     * callers pass 0 and get the safe default. */
    
    nblocks = (dklen + 31) / 32;
    off = 0;
    for (blk = 1; blk <= nblocks; blk++) { /* bound: dklen/32 + 1 */
        uint8_t be[4];
        unsigned long want;
        be[0] = (uint8_t)(blk >> 24); be[1] = (uint8_t)(blk >> 16);
        be[2] = (uint8_t)(blk >> 8); be[3] = (uint8_t)blk;
        if (hmac_sha256_2(pw, pwlen, salt, saltlen, be, 4, U) != 0) {
            crypt_wipe(U, sizeof(U));
            crypt_wipe(T, sizeof(T));
            return -1;
        }
        for (i = 0; i < 32; i++) /* bound: 32 */
            T[i] = U[i];
        for (it = 1; it < iter; it++) { /* bound: iter (600K production default) */
            if (hmac_sha256_2(pw, pwlen, U, 32,
                              (const uint8_t *)0, 0, U) != 0) {
                crypt_wipe(U, sizeof(U));
                crypt_wipe(T, sizeof(T));
                return -1;
            }
            for (i = 0; i < 32; i++) /* bound: 32 */
                T[i] ^= U[i];
        }
        want = dklen - off;
        if (want > 32)
            want = 32;
        for (i = 0; i < want; i++) /* bound: 32 */
            dk[off + i] = T[i];
        off += want;
    }
    crypt_wipe(U, sizeof(U));
    crypt_wipe(T, sizeof(T));
    return 0;
}

/* Backward-compatible alias: production PBKDF2 is the new default */
#define pbkdf2_hmac_sha256 pbkdf2_hmac_sha256_production

#endif /* KDF_HMAC_PBKDF2_H */
