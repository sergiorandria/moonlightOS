/* tests/test_fde_seed.c - R3.1 (S1) vault -> cryptblk seed handoff KATs.
 *
 * Pins the reply contract (four words from vault qube 6; a short reply is
 * rejected, because the pre-fix one-word R_OK left the request constants
 * in the seed), the little-endian word packing, and the property the fix
 * exists for: two independently reseeded DRBG streams yield different
 * 32-byte seeds, so the PBKDF2 KEK differs boot-to-boot. */
#include <stdio.h>
#include <string.h>

/* Single DRBG owner for this host program (see kdf_production.h). */
#define CRYPT_DRBG_DEFINE
#include "../userspace/crypt/sha256.h"
#include "../userspace/crypt/kdf_production.h"
#include "../userspace/include/services/seed_handoff.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static void fill(uint8_t *p, unsigned long n, uint8_t v)
{
    unsigned long i;
    for (i = 0; i < n; i++) /* bound: caller len */
        p[i] = v;
}

int main(void)
{
    /* Reply contract: exactly four words from the vault's qube. The
     * one-word R_OK shape that shipped before R3.1 is rejected, as are
     * truncation, oversize and a foreign sender. */
    CHECK(!v2_seed_reply_ok(0, V2_SEED_VAULT_QUBE));
    CHECK(!v2_seed_reply_ok(1, V2_SEED_VAULT_QUBE)); /* pre-R3.1 R_OK */
    CHECK(!v2_seed_reply_ok(3, V2_SEED_VAULT_QUBE));
    CHECK(v2_seed_reply_ok(4, V2_SEED_VAULT_QUBE));
    CHECK(!v2_seed_reply_ok(5, V2_SEED_VAULT_QUBE));
    CHECK(!v2_seed_reply_ok(4, 7u)); /* wrong qube */
    CHECK(!v2_seed_reply_ok(-1, V2_SEED_VAULT_QUBE));

    /* Word <-> byte packing is little-endian and lossless. */
    {
        uint64_t w[V2_SEED_WORDS] = {0x0807060504030201UL, 0x1817161514131211UL,
                                     0x2827262524232221UL, 0x3837363534333231UL};
        uint64_t back[V2_SEED_WORDS];
        uint8_t b[V2_SEED_BYTES];
        unsigned i;

        v2_seed_words_to_bytes(w, b);
        CHECK(b[0] == 0x01u && b[7] == 0x08u);
        CHECK(b[8] == 0x11u && b[31] == 0x38u);
        for (i = 0; i < V2_SEED_WORDS; i++) /* bound: 4 */
            back[i] = 0;
        v2_seed_bytes_to_words(b, back);
        CHECK(memcmp(w, back, sizeof(w)) == 0);

        /* Every word contributes: changing any one changes the seed. A
         * folded-constant bug (the S1 shape) is visible here. */
        for (i = 0; i < V2_SEED_WORDS; i++) /* bound: 4 */
        {
            uint64_t alt[V2_SEED_WORDS];
            uint8_t b2[V2_SEED_BYTES];
            unsigned k;
            for (k = 0; k < V2_SEED_WORDS; k++) /* bound: 4 */
                alt[k] = w[k];
            alt[i] ^= 0x0101010101010101UL;
            v2_seed_words_to_bytes(alt, b2);
            CHECK(memcmp(b, b2, sizeof(b)) != 0);
        }
    }

    /* Two independent entropy samples -> two different seeds. The old
     * fixed seed is the reply-word image of {0, 0x9e4b, 0, 0}; neither
     * generated seed may equal it. */
    {
        uint8_t hw1[32], hw2[32];
        uint8_t seed1[V2_SEED_BYTES], seed2[V2_SEED_BYTES];
        uint8_t old_seed[V2_SEED_BYTES];
        uint8_t salt[8];
        uint8_t kek1[32], kek2[32];
        uint64_t old_words[V2_SEED_WORDS] = {0u, 0x9e4bu, 0u, 0u};

        fill(hw1, sizeof(hw1), 0x11u);
        fill(hw2, sizeof(hw2), 0x22u);
        fill(seed1, sizeof(seed1), 0);
        fill(seed2, sizeof(seed2), 0);
        fill(salt, sizeof(salt), 0xA5u);
        fill(kek1, sizeof(kek1), 0);
        fill(kek2, sizeof(kek2), 0);
        v2_seed_words_to_bytes(old_words, old_seed);

        CHECK(drbg_reseed_production(hw1, sizeof(hw1), 256) == 0);
        CHECK(drbg_generate_production(seed1, sizeof(seed1)) == 0);
        CHECK(drbg_reseed_production(hw2, sizeof(hw2), 256) == 0);
        CHECK(drbg_generate_production(seed2, sizeof(seed2)) == 0);
        CHECK(memcmp(seed1, seed2, sizeof(seed1)) != 0);
        CHECK(memcmp(seed1, old_seed, sizeof(seed1)) != 0);
        CHECK(memcmp(seed2, old_seed, sizeof(seed2)) != 0);

        /* The KEK is what an offline attacker would derive from the
         * public on-disk salt. Different seeds must mean different KEKs. */
        CHECK(pbkdf2_hmac_sha256_production(seed1, sizeof(seed1), salt, sizeof(salt),
                                            1000UL, kek1, sizeof(kek1)) == 0);
        CHECK(pbkdf2_hmac_sha256_production(seed2, sizeof(seed2), salt, sizeof(salt),
                                            1000UL, kek2, sizeof(kek2)) == 0);
        CHECK(memcmp(kek1, kek2, sizeof(kek1)) != 0);
    }

    printf("PASS: test_fde_seed\n");
    return 0;
}
