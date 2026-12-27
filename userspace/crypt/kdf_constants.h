/*
 * kdf_constants.h - PBKDF2, Argon2id and DRBG parameter constants.
 *
 * Verbatim split from kdf_production.h; included only by that header.
 * Not standalone: shares production constants and helpers defined in
 * earlier unity headers.
 */
#ifndef KDF_CONSTANTS_H
#define KDF_CONSTANTS_H

/* ============================================================================
 * PRODUCTION CONSTANTS (OWASP 2023 + RFC 9106)
 * ============================================================================ */

/* PBKDF2 work factors (OWASP 2023 recommendations for SHA-256):
 * - Minimum: 210,000 iterations (legacy compatibility)
 * - Recommended: 600,000 iterations (current standard, 2023)
 * - High-security: 1,200,000 iterations (defense against future hardware) */
#define KDF_PBKDF2_ITERS_MIN 210000UL
#define KDF_PBKDF2_ITERS_RECOMMENDED 600000UL
#define KDF_PBKDF2_ITERS_HIGH 1200000UL

/* Argon2id parameters (RFC 9106 recommendations):
 * - Memory: 64MB (m=65536 KiB, balance between security and resource usage)
 * - Time: 3 iterations (t=3, standard for interactive logins)
 * - Parallelism: 4 lanes (p=4, utilizes multi-core without excessive memory)
 * - Tag length: 32 bytes (matches AES-256 key size) */
#define ARGON2_MEMORY_KB 65536UL  /* 64 MiB = 65536 KiB */
#define ARGON2_ITERATIONS 3UL
#define ARGON2_PARALLELISM 4UL
#define ARGON2_TAG_LEN 32UL

/* DRBG entropy requirements (NIST SP 800-90A):
 * - Reseed interval: 2^20 requests max (1,048,576 ChaCha20 blocks)
 * - Entropy per seed: 256 bits minimum (matches ChaCha20 key size)
 * - Catastrophic: Force reseed after 2^16 requests if no entropy available */
#define DRBG_RESEED_INTERVAL (1UL << 20) /* 2^20 ChaCha20 blocks */
#define DRBG_CATASTROPHIC_THRESHOLD (1UL << 16) /* Force reseed after 2^16 */
#define DRBG_ENTROPY_BITS_MIN 256UL /* 32 bytes minimum entropy */

/* Derived-key cap: vault/cryptblk need 16..64B; 4K leaves ample headroom */
#define KDF_PBKDF2_MAX_DK 4096

#endif /* KDF_CONSTANTS_H */
