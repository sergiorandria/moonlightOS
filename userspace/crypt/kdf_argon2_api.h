/*
 * kdf_argon2_api.h - Argon2id KDF entry points with caller-provided or local memory.
 *
 * Verbatim split from kdf_production.h; included only by that header.
 * Not standalone: shares production constants and helpers defined in
 * earlier unity headers.
 */
#ifndef KDF_ARGON2_API_H
#define KDF_ARGON2_API_H

/* Argon2id KDF with optional secret + associated data (reference
 * initial_hash feeds pwd/salt/secret/ad in that order; empty means
 * length 0, no bytes). mem must hold nblocks * 1024 bytes
 * (argon2id_blocks sizing); it is wiped before return.
 *
 * Returns 0 ok, -1 on bad args (NULL with nonzero length, salt under
 * 8 bytes, tag under 4 or over ARGON2_TAG_MAX bytes, zero
 * pass/lane counts, memory under 8 blocks per lane, short scratch). */
static inline int argon2id_kdf_ext(const uint8_t *password, unsigned long pwlen,
                                   const uint8_t *salt, unsigned long saltlen,
                                   const uint8_t *secret, unsigned long secretlen,
                                   const uint8_t *ad, unsigned long adlen,
                                   unsigned long memory_kb,
                                   unsigned long iterations,
                                   unsigned long parallelism,
                                   uint8_t *out, unsigned long outlen,
                                   uint8_t *mem, unsigned long memlen)
{
    unsigned long nblocks = 0;
    uint32_t lanes, passes, lane_len, seg_len, mem_blocks;
    uint32_t r, s, l;
    uint8_t h0[64];
    uint8_t pre[72];
    uint8_t acc[1024];
    unsigned long i;
    a2_blake2b_ctx hc;
    uint8_t le[4];
    if ((pwlen && !password) || (saltlen && !salt))
        return -1;
    if ((secretlen && !secret) || (adlen && !ad))
        return -1;
    if (!salt || saltlen < 8)
        return -1;
    if (!out || outlen < 4 || outlen > ARGON2_TAG_MAX)
        return -1;
    if (parallelism < 1 || parallelism > 64)
        return -1;
    if (iterations < 1 || iterations > 0xffffffffUL)
        return -1;
    if (argon2id_blocks(memory_kb, parallelism, &nblocks) != 0)
        return -1;
    if (!mem || memlen < nblocks * 1024UL)
        return -1;
    lanes = (uint32_t)parallelism;
    passes = (uint32_t)iterations;
    lane_len = (uint32_t)(nblocks / parallelism);
    seg_len = lane_len / (uint32_t)ARGON2_SYNC_POINTS;
    mem_blocks = (uint32_t)nblocks;

    /* H0 = BLAKE2b-64(lanes || outlen || m || t || version || type ||
     *                 len(P) || P || len(S) || S || len(K) || K ||
     *                 len(X) || X), every integer LE32 (reference
     * initial_hash order; m is the REQUESTED cost). */
    a2_blake2b_init(&hc, 64);
    crypt_st32le(le, lanes);
    a2_blake2b_update(&hc, le, 4);
    crypt_st32le(le, (uint32_t)outlen);
    a2_blake2b_update(&hc, le, 4);
    crypt_st32le(le, (uint32_t)memory_kb);
    a2_blake2b_update(&hc, le, 4);
    crypt_st32le(le, passes);
    a2_blake2b_update(&hc, le, 4);
    crypt_st32le(le, (uint32_t)ARGON2_VERSION_NUMBER);
    a2_blake2b_update(&hc, le, 4);
    crypt_st32le(le, (uint32_t)ARGON2_TYPE_ID);
    a2_blake2b_update(&hc, le, 4);
    crypt_st32le(le, (uint32_t)pwlen);
    a2_blake2b_update(&hc, le, 4);
    a2_blake2b_update(&hc, password, pwlen);
    crypt_st32le(le, (uint32_t)saltlen);
    a2_blake2b_update(&hc, le, 4);
    a2_blake2b_update(&hc, salt, saltlen);
    crypt_st32le(le, (uint32_t)secretlen);
    a2_blake2b_update(&hc, le, 4);
    a2_blake2b_update(&hc, secret, secretlen);
    crypt_st32le(le, (uint32_t)adlen);
    a2_blake2b_update(&hc, le, 4);
    a2_blake2b_update(&hc, ad, adlen);
    a2_blake2b_final(&hc, h0, 64);
    crypt_wipe(&hc, sizeof(hc));
    crypt_wipe(le, sizeof(le));

    /* First two blocks per lane: H'(1024, H0 || LE32(0/1) || LE32(lane)). */
    for (l = 0; l < lanes; l++) { /* bound: lanes <= 64 */
        for (i = 0; i < 64; i++) /* bound: 64 */
            pre[i] = h0[i];
        crypt_st32le(pre + 64, 0);
        crypt_st32le(pre + 68, l);
        a2_hash_long(mem + ((unsigned long)l * lane_len) * 1024UL, 1024, pre, 72);
        crypt_st32le(pre + 64, 1);
        a2_hash_long(mem + ((unsigned long)l * lane_len + 1) * 1024UL, 1024, pre, 72);
    }
    crypt_wipe(h0, sizeof(h0));
    crypt_wipe(pre, sizeof(pre));

    /* Passes x slices x lanes (reference fill_memory_blocks_st order). */
    for (r = 0; r < passes; r++) { /* bound: passes (caller work factor) */
        for (s = 0; s < (uint32_t)ARGON2_SYNC_POINTS; s++) { /* bound: 4 */
            for (l = 0; l < lanes; l++) { /* bound: lanes <= 64 */
                a2_fill_segment(mem, r, l, s, lanes, lane_len, seg_len,
                                mem_blocks, passes);
            }
        }
    }

    /* Final tag: H'(outlen, XOR of the last block of every lane). */
    for (i = 0; i < 1024; i++) /* bound: 1024 */
        acc[i] = mem[((unsigned long)0 * lane_len + lane_len - 1) * 1024UL + i];
    for (l = 1; l < lanes; l++) { /* bound: lanes <= 64 */
        unsigned long base = ((unsigned long)l * lane_len + lane_len - 1) * 1024UL;
        for (i = 0; i < 1024; i++) /* bound: 1024 */
            acc[i] ^= mem[base + i];
    }
    if (a2_hash_long(out, outlen, acc, sizeof(acc)) != 0) {
        crypt_wipe(acc, sizeof(acc));
        crypt_wipe(mem, memlen);
        return -1;
    }
    crypt_wipe(acc, sizeof(acc));
    crypt_wipe(mem, memlen);
    return 0;
}

/* Argon2id KDF with caller-provided scratch (ELF/frame-allocator path):
 * mem must hold nblocks * 1024 bytes per argon2id_blocks(). This is the
 * form vault/cryptblk use for production memory sizes (64 MiB). */
static inline int argon2id_kdf_with_mem(const uint8_t *password, unsigned long pwlen,
                                        const uint8_t *salt, unsigned long saltlen,
                                        unsigned long memory_kb,
                                        unsigned long iterations,
                                        unsigned long parallelism,
                                        uint8_t *out, unsigned long outlen,
                                        uint8_t *mem, unsigned long memlen)
{
    return argon2id_kdf_ext(password, pwlen, salt, saltlen,
                            (const uint8_t *)0, 0, (const uint8_t *)0, 0,
                            memory_kb, iterations, parallelism,
                            out, outlen, mem, memlen);
}

/* Argon2id KDF (RFC 9106) - small-memory convenience wrapper.
 *
 * Real implementation (was a fail-closed stub): derives outlen bytes
 * from password + salt under Argon2id(v=0x13) with the requested
 * memory/iteration/lane shape. Requests over ARGON2_KDF_LOCAL_MAX_KB
 * fail closed (-1): that memory cannot sit on the caller's stack, so
 * large-memory callers must use argon2id_kdf_with_mem() with
 * explicitly provided scratch (frame-allocated on the ELFs).
 *
 * Returns: 0 ok, -1 on bad args (same guards as argon2id_kdf_ext). */
static inline int argon2id_kdf(const uint8_t *password, unsigned long pwlen,
                               const uint8_t *salt, unsigned long saltlen,
                               unsigned long memory_kb,
                               unsigned long iterations,
                               unsigned long parallelism,
                               uint8_t *out, unsigned long outlen)
{
    uint8_t local[ARGON2_KDF_LOCAL_MAX_KB * 1024UL];
    unsigned long i;
    int rc;
    if (memory_kb > ARGON2_KDF_LOCAL_MAX_KB)
        return -1;
    for (i = 0; i < sizeof(local); i++) /* bound: 32 KiB */
        local[i] = 0;
    rc = argon2id_kdf_with_mem(password, pwlen, salt, saltlen,
                               memory_kb, iterations, parallelism,
                               out, outlen, local, sizeof(local));
    crypt_wipe(local, sizeof(local));
    return rc;
}

#endif /* KDF_ARGON2_API_H */
