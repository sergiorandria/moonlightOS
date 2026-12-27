/*
 * kdf_drbg.h - ChaCha20 DRBG state, reseed and generation.
 *
 * Verbatim split from kdf_production.h; included only by that header.
 * Not standalone: shares production constants and helpers defined in
 * earlier unity headers.
 */
#ifndef KDF_DRBG_H
#define KDF_DRBG_H

/* ============================================================================
 * PRODUCTION DRBG (ChaCha20-based with entropy accounting)
 * ============================================================================ */

/* Production DRBG state (replaces test kdf.h drbg_s/drbg_c globals).
 * Single-ownership rule: DRBG state exists exactly once per program.
 * Use CRYPT_DRBG_DEFINE in exactly one TU (same discipline as kdf.h). */

typedef struct {
    uint8_t key[32];           /* ChaCha20 key (256-bit entropy) */
    uint8_t nonce[12];         /* ChaCha20 nonce (updated per request) */
    uint64_t request_counter;  /* Requests since last seed */
    uint64_t total_requests;   /* Lifetime requests (for audit) */
    unsigned entropy_bits;     /* Estimated entropy in current seed */
    unsigned catastrophic_flag; /* 1 = needs emergency reseed */
} drbg_state_t;

#ifdef CRYPT_DRBG_DEFINE
drbg_state_t drbg_state = { {0}, {0}, 0, 0, 0, 0 };
#else
extern drbg_state_t drbg_state;
#endif

/* Reseed the DRBG with fresh entropy. Should be called:
 * - At program start (with hardware RNG or initial seed)
 * - Every DRBG_RESEED_INTERVAL requests (2^20 = 1M requests)
 * - Whenever new entropy becomes available (opportunistic reseeding)
 * 
 * entropy_bits: estimated entropy in seed (0 = unknown, use min 256)
 * Returns: 0 ok, -1 on invalid args */
static inline int drbg_reseed_production(const uint8_t *seed, unsigned long seedlen,
                                        unsigned entropy_bits)
{
    unsigned long i;
    if (!seed || seedlen < 32) /* Minimum 256-bit seed required */
        return -1;
    
    /* Hash seed into DRBG key via SHA-256 (entropy extraction) */
    sha256(seed, seedlen, drbg_state.key);
    
    /* Initialize nonce (will be incremented per request) */
    for (i = 0; i < 12; i++) /* bound: 12 */
        drbg_state.nonce[i] = 0;
    
    /* Reset counters */
    drbg_state.request_counter = 0;
    drbg_state.catastrophic_flag = 0;
    
    /* Track entropy (minimum 256 bits assumed if not specified) */
    drbg_state.entropy_bits = (entropy_bits > 0) ? entropy_bits : DRBG_ENTROPY_BITS_MIN;
    
    return 0;
}

/* Generate random bytes from DRBG. 
 * Automatically reseeds if:
 * - request_counter >= DRBG_RESEED_INTERVAL
 * - catastrophic_flag is set
 * 
 * WARNING: Automatic reseed uses key re-hashing (prediction resistance but
 * no fresh entropy). For true forward secrecy, call drbg_reseed_production
 * with hardware RNG output regularly.
 * 
 * Returns: 0 ok, -1 if catastrophic reseed failed (out must not be used) */
static inline int drbg_generate_production(uint8_t *out, unsigned long len)
{
    unsigned long i;
    
    if (!out && len > 0)
        return -1;
    
    /* Check for reseed conditions */
    if (drbg_state.request_counter >= DRBG_RESEED_INTERVAL) {
        /* Automatic reseed: hash current key to generate new key
         * (prediction resistance but no fresh entropy) */
        uint8_t new_key[32];
        sha256(drbg_state.key, 32, new_key);
        for (i = 0; i < 32; i++) /* bound: 32 */
            drbg_state.key[i] = new_key[i];
        crypt_wipe(new_key, sizeof(new_key));
        drbg_state.request_counter = 0;
        /* Note: entropy_bits unchanged (no fresh entropy added) */
    }
    
    if (drbg_state.catastrophic_flag) {
        /* Emergency: cannot continue without fresh entropy */
        return -1;
    }
    
    /* Keystream generation: ChaCha20(key, nonce, block) XOR explicit zero
     * bytes. chacha20_xor dereferences its input, so a NULL input would
     * fault: feed a zero block and advance the counter per 64-byte chunk. */
    uint8_t zeros[64];
    unsigned long off = 0;
    for (i = 0; i < 64; i++) /* bound: 64 */
        zeros[i] = 0;
    while (off < len) { /* bound: len/64 + 1 */
        unsigned long chunk = (len - off > 64) ? 64 : (len - off);
        chacha20_xor(drbg_state.key, drbg_state.nonce, 
                     (uint32_t)(off / 64), zeros, chunk, out + off);
        off += chunk;
    }
    
    /* Increment nonce (prevents keystream reuse) */
    for (i = 0; i < 12; i++) { /* bound: 12 */
        drbg_state.nonce[i]++;
        if (drbg_state.nonce[i] != 0)
            break; /* No carry */
    }
    
    /* Update counters */
    drbg_state.request_counter++;
    drbg_state.total_requests++;
    
    /* Check for catastrophic condition (too many requests without reseed) */
    if (drbg_state.request_counter >= DRBG_CATASTROPHIC_THRESHOLD &&
        drbg_state.entropy_bits < DRBG_ENTROPY_BITS_MIN) {
        drbg_state.catastrophic_flag = 1;
    }
    
    return 0;
}

/* Backward-compatible aliases for test code migration */
#define drbg_seed(seed, seedlen) drbg_reseed_production(seed, seedlen, 0)
#define drbg_next(out, len) drbg_generate_production(out, len)

#endif /* KDF_DRBG_H */
