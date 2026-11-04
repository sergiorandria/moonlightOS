/* kernel/irq.h - IRQ → (tid, notify-bit) routing. Mechanism only.
 *
 * The kernel claims the PLIC, looks up a bound route, OR-accumulates a
 * notify badge, and wakes WAIT-blocked owners. It never programs a
 * device. Unbound sources stay fail-closed (no wake). Stub routes
 * (IRQ_KIND_STUB) complete the IRQ without waking anyone — reserved
 * for devices that exist on the bus before a driver thread exists.
 *
 * Teardown revocation (R1.3): irq_unbind() drops one route owned by a tid,
 * irq_plic_disable() clears its PLIC enable bit, and irq_release_tid() is the
 * bounded composition QDESTROY calls to release every route a dying tid owns.
 *
 * Host-testable: table ops have no MMIO, and irq_plic_is_enabled() reads a
 * host-visible enable shadow maintained by irq_plic_enable/disable (the same
 * word the target MMIO path writes), so the host tests drive the real enable
 * state rather than a parallel model.
 */
#ifndef V2_IRQ_H
#define V2_IRQ_H

#include <stdint.h>

#include "platform.h"

#define IRQ_KIND_NONE 0u
#define IRQ_KIND_NET 1u
#define IRQ_KIND_BLK 2u
#define IRQ_KIND_INPUT 3u
#define IRQ_KIND_STUB 4u /* known, no owner thread yet */

#define IRQ_ROUTES_MAX 16

typedef struct
{
    uint32_t irq;  /* VIRTIO_IRQ_NOT_FOUND = empty slot */
    uint8_t tid;   /* owning driver thread; ignored for STUB */
    uint8_t kind;  /* IRQ_KIND_* */
    uint64_t bits; /* notify badge: plain mask only, never a pointer/cap (CHERI: use uintcap_t if ptr needed) */
} irq_route_t;

void irq_init(void);
int irq_bind(uint32_t irq, uint8_t tid, uint8_t kind, uint64_t bits);
/* Production binding: derives the owner from `kind` (NET→T_NET,
 * BLK→T_CRYPTBLK, INPUT→T_GUI, STUB→none) so a device cannot be routed to
 * the wrong thread. Mechanism-level irq_bind() remains for teardown/tests
 * that model arbitrary owners. */
int irq_bind_service(uint32_t irq, uint8_t kind, uint64_t bits);
/* Unbind ONLY the route for `irq` whose owner is `tid`. Fail closed (returns
 * non-zero, changes nothing) on an invalid irq, an invalid tid, an empty slot,
 * or a route owned by a DIFFERENT tid — never steal another tid's route. On
 * success the slot returns to empty (irq = VIRTIO_IRQ_NOT_FOUND). */
int irq_unbind(uint32_t irq, int tid);
int irq_lookup(uint32_t irq, uint8_t *tid, uint8_t *kind, uint64_t *bits);
/* Release every route `tid` owns: unbind it and disable its PLIC line. The
 * bounded composition QDESTROY calls per dying tid. Returns the number of
 * routes released (0 for a tid with no routes). */
int irq_release_tid(int tid);
void irq_plic_enable(uint32_t irq);
/* Clear the PLIC enable bit for `irq` in both hart-0 contexts (mirroring
 * irq_plic_enable). Fail closed (non-zero) on an invalid irq. 0 on success. */
int irq_plic_disable(uint32_t irq);
/* Host-visible PLIC enable state (the R1.3 shadow): 1 if `irq`'s enable bit is
 * set, 0 if clear or `irq` is invalid. Same word the target MMIO path writes. */
int irq_plic_is_enabled(uint32_t irq);

/* Host-testable PLIC helpers (SiFive PLIC enable array; PLIC 0 reserved).
 * irq_is_valid_source gates bind/enable/claim-match; word/bit compute the
 * enable-array location; claim_matches guards the spurious claim-0 hazard
 * (PLIC claim 0 = "no IRQ" must never match a device). */
int irq_is_valid_source(uint32_t irq);
uint32_t irq_enable_word(uint32_t irq);
uint32_t irq_enable_bit(uint32_t irq);
int irq_claim_matches(uint32_t claim, uint32_t dev_irq);

/* Live kinds wake the owner; STUB completes the IRQ with no notify. */
static inline int irq_kind_wakes(uint8_t kind)
{
    return kind == IRQ_KIND_NET || kind == IRQ_KIND_BLK || kind == IRQ_KIND_INPUT;
}

/* Target-only: post the (tid, kind) route badge without a PLIC claim (see
 * irq.c). Used by the DMA ack path when the owner clears the device line
 * before the level-triggered PLIC can be claimed. */
void irq_deliver_kind(uint8_t tid, uint8_t kind);

#endif /* V2_IRQ_H */
