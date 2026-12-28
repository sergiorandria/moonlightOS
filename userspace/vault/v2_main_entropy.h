/*
 * v2_main_entropy.h - ENTROPY_REQ fresh-bytes service for getrandom.
 *
 * Verbatim split from vault v2_main.c; included only by v2_main.c
 * in the vault single-TU build. Not standalone: shares DRBG state
 * and RNG hooks defined in this TU.
 */
#ifndef V2_MAIN_ENTROPY_H
#define V2_MAIN_ENTROPY_H

        /* ENTROPY_REQ (tag 12): fresh production-DRBG bytes for libc
         * getrandom() callers. Unlike RANDOM_REQ (tag 11) there is no
         * reseed and no seed_cache reissue: every request consumes new
         * DRBG output exactly once, so bytes are never repeated. The
         * production DRBG's entropy accounting still gates generation
         * fail-closed. Accepted from qube 0 (clients/shell/apps) and
         * qube 7 (cryptblk); other qubes are denied. A generate failure
         * or a bad qube answers the one-word R_DENY, never short bytes. */
        if (n >= 1 && buf[0] == (uint64_t)ENTROPY_REQ)
        {
            uint8_t ebuf[V2_SEED_BYTES];
            uint64_t ewords[V2_SEED_WORDS];
            unsigned long k;
            if (sqb != 0u && sqb != (unsigned long)CRYPT_QUBE)
            {
                u_reply(snd, R_DENY);
                continue;
            }
            for (k = 0; k < V2_SEED_BYTES; k++) /* bound: 32 (entropy bytes) */
                ebuf[k] = 0;
            if (drbg_generate_production(ebuf, sizeof(ebuf)) != 0)
            {
                crypt_wipe(ebuf, sizeof(ebuf));
                u_reply(snd, R_DENY);
                continue;
            }
            v2_seed_bytes_to_words(ebuf, ewords);
            crypt_wipe(ebuf, sizeof(ebuf));
            u_send(snd, ewords, V2_SEED_WORDS);
            crypt_wipe(ewords, sizeof(ewords)); /* SEND copied it into the kernel */
            continue;
        }

#endif /* V2_MAIN_ENTROPY_H */
