/*
 * v2_main_random.h - RANDOM_REQ entropy reseed and seed reply.
 *
 * Verbatim split from vault v2_main.c; included only by v2_main.c
 * in the vault single-TU build. Not standalone: shares KEK table,
 * VMK state and RNG hooks defined in this TU.
 */
#ifndef V2_MAIN_RANDOM_H
#define V2_MAIN_RANDOM_H

        /* RANDOM_REQ is its own tag (11), not a T_DELIVER, so it is
         * claimed here, before the deliver gate below (which would
         * silently drop it). Placed after the T_CALL arm: direct calls
         * stay DENY-direct. */
        if (n >= 2 && buf[0] == (uint64_t)RANDOM_REQ)
        {
            unsigned long req_qb;
            uint8_t hw[32];
            uint8_t mixed[32];
            uint8_t seed[V2_SEED_BYTES];
            uint64_t seed_words[V2_SEED_WORDS];
            uint64_t now;
            uint64_t service_delta;
            req_qb = sqb;
            if (req_qb != 7u)
            {
                u_reply(snd, R_DENY);
                continue;
            } /* cryptblk qube7-only */
            if (seed_cache_valid)
            {
                u_send(snd, seed_cache, V2_SEED_WORDS);
                continue;
            } /* same-boot reissue (respawned cryptblk) */
            for (i = 0; i < 32UL; i++)
            { /* bound: 32 (RANDOM buffers) */
                hw[i] = 0;
                mixed[i] = 0;
            }
            for (i = 0; i < V2_SEED_BYTES; i++) /* bound: 32 (seed bytes) */
                seed[i] = 0;
            for (i = 0; i < V2_SEED_WORDS; i++) /* bound: 4 (reply words) */
                seed_words[i] = 0;
            now = u_rdtime();
            service_delta = now - rng_last_t;
            if (!vault_read_hw(hw) || !rng_mix_ok(hw, 32u, now, service_delta, mixed))
            {
                crypt_wipe(hw, sizeof(hw));
                crypt_wipe(mixed, sizeof(mixed));
                u_reply(snd, R_DENY);
                continue;
            }
            /* Production reseed: the 32B virtio-rng sample is claimed as
             * full entropy (device-RNG assumption, documented in
             * kdf_production.h); a failed reseed denies fail-closed rather
             * than continuing on a stale stream. */
            if (drbg_reseed_production(mixed, 32u, 256) != 0)
            {
                crypt_wipe(hw, sizeof(hw));
                crypt_wipe(mixed, sizeof(mixed));
                crypt_wipe(seed, sizeof(seed));
                u_reply(snd, R_DENY);
                continue;
            }
            /* R3.1: the reply IS the seed. Export 32 fresh DRBG bytes as
             * four words (the maximum one IPC message can carry); the
             * reseed above is what makes them differ boot-to-boot (the
             * same-boot cache above only reissues within one boot). A
             * generate failure denies instead of shipping a short reply
             * that cryptblk would (correctly) reject. */
            if (drbg_generate_production(seed, sizeof(seed)) != 0)
            {
                crypt_wipe(hw, sizeof(hw));
                crypt_wipe(mixed, sizeof(mixed));
                crypt_wipe(seed, sizeof(seed));
                u_reply(snd, R_DENY);
                continue;
            }
            v2_seed_bytes_to_words(seed, seed_words);
            for (i = 0; i < V2_SEED_WORDS; i++) /* bound: 4 (reply words) */
                seed_cache[i] = seed_words[i];
            seed_cache_valid = 1; /* cache before send: a send-side fault
                                     * after this still reissues identically */
            rng_last_t = now;
            crypt_wipe(hw, sizeof(hw));
            crypt_wipe(mixed, sizeof(mixed));
            crypt_wipe(seed, sizeof(seed));
            u_send(snd, seed_words, V2_SEED_WORDS);
            crypt_wipe(seed_words, sizeof(seed_words)); /* SEND copied it into the kernel */
            continue;
        }

#endif /* V2_MAIN_RANDOM_H */
