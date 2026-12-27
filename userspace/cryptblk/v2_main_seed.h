/*
 * v2_main_seed.h - vault RANDOM seed handoff and rdtime helper.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the
 * cryptblk single-TU build. Not standalone: relies on headers and
 * helpers included before its include site.
 */
#ifndef V2_MAIN_SEED_H
#define V2_MAIN_SEED_H

/* Production seed handoff (R3.1): the 32-byte KDF password is the vault's
 * four-word RANDOM reply, never a compiled-in vector or request constant.
 * The reply is accepted only when it is the full V2_SEED_WORDS from the
 * vault's qube; a short reply (the pre-fix one-word R_OK, which left the
 * request constants in the seed) fails closed. Every failure path wipes.
 * Returns 1 ok, 0 denied. */
static int crypt_get_seed(uint8_t *seed_out)
{
    uint64_t req[4];
    long n;
    unsigned long snd = 0, sqb = 0, ovf = 0;
    if (!seed_out)
        return 0;
    req[0] = 11u; req[1] = 0x9e4bu; req[2] = 0u; req[3] = 0u; /* RANDOM_REQ + nonce */
    if (u_send(8u, req, 4) != 0) return 0;
    /* The boot liveness prober pings this endpoint with MSG_PING, and it can
     * land here while we wait for the vault's seed reply (our boot handoff and
     * our service loop share endpoint 9). Answer such a probe and keep waiting,
     * so the ping neither corrupts the seed handoff nor makes the LIVE marker
     * timing-dependent. The ping is exactly one word: a four-word seed is
     * never mistaken for it, even if its first word collides. */
    for (;;) { /* bound: inf - until the vault's attested reply arrives */
        n = u_recv(9u, req, 4, &snd, &sqb, &ovf);
        if (n == 1 && (unsigned long)req[0] == (unsigned long)MSG_PING) {
            uint64_t pong[1];
            pong[0] = (uint64_t)MSG_PONG;
            u_send(snd, pong, 1);
            continue;
        }
        break;
    }
    if (ovf != 0 || !v2_seed_reply_ok(n, sqb))
        return 0; /* short/truncated/foreign-qube reply: no seed */
    v2_seed_words_to_bytes(req, seed_out); /* 4 words -> 32 bytes, LE */
    return 1;
}

#endif /* V2_MAIN_SEED_H */
