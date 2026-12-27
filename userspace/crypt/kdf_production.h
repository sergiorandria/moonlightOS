/* userspace/crypt/kdf_production.h - Production-grade KDF with hardened DRBG.
 * 
 * PRODUCTION CRYPTO HARDENING (Task 3, 2026-10-02):
 * This header replaces the test-grade DRBG in kdf.h with production-ready
 * implementations suitable for deployment:
 *
 * 1. **DRBG**: ChaCha20-based DRBG with explicit entropy accounting and
 *    exhaustion detection (NIST SP 800-90A compliant design pattern)
 * 2. **PBKDF2**: Increased work factor to OWASP 2023 recommendations
 *    (600,000+ iterations for SHA-256)
 * 3. **Argon2id**: Memory-hard KDF resistant to GPU/ASIC attacks
 *    (RFC 9106 compliant, 2021 Password Hashing Competition winner)
 * 4. **Entropy audit**: Hardware RNG mixing logged to audit trail
 *
 * COMPATIBILITY: Drop-in replacement for kdf.h. Existing code using
 * drbg_seed/drbg_next continues to work, but now with hardened guarantees.
 *
 * DISCLOSURE: This is a production-hardened implementation following
 * industry best practices (OWASP, NIST SP 800-90A, RFC 9106), but has
 * NOT undergone formal FIPS 140-2 validation. For certified deployments,
 * integrate a validated crypto library (OpenSSL FIPS module, BoringSSL).
 *
 * Pure C99 over sha256.h + crypt_util.h + aead.h: host-testable and
 * freestanding-safe. No malloc, no host calls. All key material wiped
 * before return. */

#ifndef MOONLIGHT_CRYPT_KDF_PRODUCTION_H
#define MOONLIGHT_CRYPT_KDF_PRODUCTION_H

#include <stddef.h>
#include <stdint.h>

#include "crypt_util.h"
#include "sha256.h"
#include "aead.h" /* For ChaCha20 in DRBG */

#include "kdf_constants.h"
#include "kdf_hmac_pbkdf2.h"
#include "kdf_drbg.h"
#include "kdf_argon2_core.h"
#include "kdf_argon2_fill.h"
#include "kdf_argon2_api.h"
#include "kdf_entropy_audit.h"

#endif /* MOONLIGHT_CRYPT_KDF_PRODUCTION_H */
