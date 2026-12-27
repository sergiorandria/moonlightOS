/*
 * kdf_entropy_audit.h - entropy audit record and wire encoder.
 *
 * Verbatim split from kdf_production.h; included only by that header.
 * Not standalone: shares production constants and helpers defined in
 * earlier unity headers.
 */
#ifndef KDF_ENTROPY_AUDIT_H
#define KDF_ENTROPY_AUDIT_H

/* ============================================================================
 * ENTROPY AUDIT TRAIL (for hardware RNG mixing)
 * ============================================================================ */

/* Audit record for hardware RNG reseeds.
 * Logged to qube audit trail via qube_audit() when vault mixes hardware RNG. */
typedef struct {
    uint64_t timestamp;     /* rdtime when reseed occurred */
    uint64_t request_count; /* DRBG requests since last reseed */
    unsigned entropy_bits;  /* Estimated entropy in this reseed */
    uint32_t source_tid;    /* Thread ID of entropy source (RNG virtio tid) */
    uint8_t hw_sample[32];  /* First 32 bytes of hardware sample (for audit) */
} entropy_audit_record_t;

/* Log hardware RNG reseed to audit trail.
 * Called from vault v2_main.c after successful virtio-rng read + mix.
 *
 * Real implementation (was a documentation-only stub): encodes the record
 * into the fixed 80-byte LE wire form so the vault can hand it to
 * qube_audit() without formatting code on the key-handling path:
 *   [0..8)    timestamp u64 LE (rdtime at reseed)
 *   [8..16)   request_count u64 LE (DRBG pulls since last reseed)
 *   [16..20)  entropy_bits u32 LE
 *   [20..24)  source_tid u32 LE (entropy-source thread id)
 *   [24..56)  hw_sample[32] verbatim (first 32 device bytes)
 *   [56..80)  zero pad (reserved, must stay zero for forward compat)
 *
 * Returns 0 ok, -1 on bad args (NULL record/out, outlen under 80). */
#define ENTROPY_AUDIT_BYTES 80UL

static inline int entropy_audit_encode(const entropy_audit_record_t *record,
                                       uint8_t *out, unsigned long outlen)
{
    unsigned long i;
    if (!record || !out || outlen < ENTROPY_AUDIT_BYTES)
        return -1;
    crypt_st64le(out, record->timestamp);
    crypt_st64le(out + 8, record->request_count);
    crypt_st32le(out + 16, (uint32_t)record->entropy_bits);
    crypt_st32le(out + 20, record->source_tid);
    for (i = 0; i < 32; i++) /* bound: 32 */
        out[24 + i] = record->hw_sample[i];
    for (i = 56; i < 80; i++) /* bound: 24 */
        out[i] = 0;
    return 0;
}

#endif /* KDF_ENTROPY_AUDIT_H */
