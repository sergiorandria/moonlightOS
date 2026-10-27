/* seed_handoff.h - vault -> cryptblk FDE seed reply contract (R3.1 / S1).
 *
 * A RANDOM_REQ is answered with exactly V2_SEED_WORDS words of fresh
 * production-DRBG output, packed little-endian. The reply carries no tag:
 * the rendezvous is cryptblk's own endpoint and the kernel-stamped sender
 * qube is the provenance check (the same shape as every other addressed
 * reply).
 *
 * A short reply MUST be rejected. Before R3.1 the vault answered one word
 * (R_OK) and cryptblk folded the three remaining REQUEST constants
 * (0x9e4b, 0, 0) into the 32-byte seed, so the KEK was a fixed function of
 * the public on-disk salt. Length is therefore part of the contract, not
 * a hint: n == 4 and qube == 6 or there is no seed.
 *
 * Pure C99 / stdint.h only: host-testable and freestanding-safe. */
#ifndef MOONLIGHT_SEED_HANDOFF_H
#define MOONLIGHT_SEED_HANDOFF_H

#include <stdint.h>

#define V2_SEED_WORDS 4u
#define V2_SEED_BYTES (V2_SEED_WORDS * 8u)
#define V2_SEED_VAULT_QUBE 6u

/* A seed reply is usable only if it is the full four words and came from
 * the vault's qube. Negative lengths and truncation fail closed. */
static inline int v2_seed_reply_ok(long n, unsigned long qube)
{
    return n == (long)V2_SEED_WORDS && qube == (unsigned long)V2_SEED_VAULT_QUBE;
}

/* Expand the four reply words into the 32-byte KDF password. Word i
 * occupies bytes [8i, 8i+8) little-endian, matching the UABI word order. */
static inline void v2_seed_words_to_bytes(const uint64_t *w, uint8_t *out)
{
    unsigned i;
    unsigned k;
    if (!w || !out)
        return;
    for (i = 0; i < V2_SEED_WORDS; i++) /* bound: 4 (reply words) */
        for (k = 0; k < 8u; k++)        /* bound: 8 (bytes per word) */
            out[i * 8u + k] = (uint8_t)(w[i] >> (8u * k));
}

/* Pack 32 fresh DRBG bytes into the four reply words (vault side). */
static inline void v2_seed_bytes_to_words(const uint8_t *in, uint64_t *w)
{
    unsigned i;
    unsigned k;
    if (!in || !w)
        return;
    for (i = 0; i < V2_SEED_WORDS; i++) /* bound: 4 (reply words) */
    {
        uint64_t word = 0;
        for (k = 0; k < 8u; k++) /* bound: 8 (bytes per word) */
            word |= (uint64_t)in[i * 8u + k] << (8u * k);
        w[i] = word;
    }
}

#endif /* MOONLIGHT_SEED_HANDOFF_H */
