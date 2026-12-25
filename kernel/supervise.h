/* supervise.h - service respawn policy (pure model, host-testable).
 *
 * Until now a faulted service was reclaimed and stayed dead: dependents
 * then parked forever on timeouts (vault ack-wait, net IRQ wait) and the
 * box ran permanently degraded with no signal beyond a missing marker.
 * The shipped stateless boot services (mem_server tid 2, console 3, tty 4,
 * net 6, gui 10) now respawn from their initrd image on fatal fault or
 * deliberate exit, a bounded number of times per tid so a deterministically
 * crashing image exhausts the budget and stays dead instead of looping.
 *
 * Deliberately NOT supervised: shell (tid 1, owns the session), vault (8)
 * and cryptblk (9) hold key material / FDE state — a fresh instance would
 * need a re-provisioning handshake a blind respawn cannot do safely — and
 * tids 0/7/11+ (kernel demo, probe slot, on-demand apps).
 *
 * A plain PARK (a0=0) is not a death: services park fail-closed on purpose
 * (no ready marker), and respawn must not override that choice. Only the
 * fault path and the park-exit path (a0=1) consume budget.
 */
#ifndef V2_SUPERVISE_H
#define V2_SUPERVISE_H

#include <stdint.h>

#define V2_RESPAWN_BUDGET 5u

typedef struct
{
    uint8_t registered; /* a boot spawn named this tid */
    uint8_t budget;     /* respawns remaining */
} v2_respawn_state_t;

static inline int v2_respawn_eligible(unsigned tid)
{
    return tid == 2u || tid == 3u || tid == 4u || tid == 6u || tid == 10u;
}

/* Register a boot spawn for tid: fresh budget. Non-eligible tids record
 * nothing and return 0 (fail-closed: never respawned). */
static inline int v2_respawn_register(v2_respawn_state_t *st, unsigned tid)
{
    if (!st || !v2_respawn_eligible(tid))
        return 0;
    st->registered = 1;
    st->budget = (uint8_t)V2_RESPAWN_BUDGET;
    return 1;
}

/* Consume one respawn for tid. Returns 1 when a respawn attempt is
 * allowed now (budget decremented), 0 when unregistered, ineligible,
 * or exhausted. */
static inline int v2_respawn_consume(v2_respawn_state_t *st, unsigned tid)
{
    if (!st || !st->registered || !v2_respawn_eligible(tid))
        return 0;
    if (st->budget == 0)
        return 0;
    st->budget--;
    return 1;
}

#endif /* V2_SUPERVISE_H */
