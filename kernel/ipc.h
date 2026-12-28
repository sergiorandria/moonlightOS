/* v2 Stage 2 IPC: endpoint queues + user-range validation.
 *
 * Pure C, no asm, no SBI: host-testable (tests/test_v2ipc.c) and included
 * by kboot.c. Mirrors kernel/isabelle/V2_C.thy (max_msg_len = 4, max_ipc_q =
 * 32, kernel-stamped sender, truncation with explicit overflow flag, wk =
 * wait-kind so NOTIFY wakes only genuine waiters).
 *
 * Copy discipline (V2_DESIGN Sec.4): SEND copies IN (needs R: whole U
 * range), RECV copies OUT (needs W: data region only, text is RX),
 * NOTIFY/WAIT carry no data. Validation order per syscall: endpoint ->
 * length/capacity -> range+alignment -> copy. Anything failing any step
 * is fail-closed (V2_ERR_INVALID); a full queue is V2_ERR_OVERFLOW.
 * Both refine spec "reject" (c_send False / c_recv error shape).
 */
#ifndef V2_IPC_H
#define V2_IPC_H

#include <stdint.h>

#define V2_MSG_MAX 4
#define V2_IPC_Q 32  /* Increased from 16 to 32 for better burst tolerance */
#define V2_EP0 0
#define V2_NEP 24 /* one endpoint per thread (EP i owned by tid i); rides V2_CAP_THREADS (S4a: 10 -> 11 for gui EP10; S6: 11 -> 20 for app tids 11..19; staged-service growth: 20 -> 24 for console/tty at 20/21) */
#define V2_THREADS_MAX 24 /* rides V2_CAP_THREADS (was stale 8, Task-3 review minor; no in-tree users, kept as documentation) */

/* Flow control: notify sender when queue exceeds this threshold */
#define V2_FLOW_CONTROL_THRESHOLD (V2_IPC_Q / 2)  /* Notify at 50% capacity */

/* ---- Notify-badge namespace (R2.6) ------------------------------------ *
 * threads[t].notify is one OR-accumulating 64-bit word; V2_WAIT returns it
 * to userspace. Device routes own the low bits (platform.h: 0x1..0x100),
 * V2_NOTIFY_MSG is the pending-message badge, and V2_NOTIFY_FLOW is
 * backpressure. The flow badge must never alias a user or device bit: it
 * sits at bit 62 (above every route/scheduler badge, below the sign bit so
 * a `long` WAIT return stays non-negative), and v2_notify_user_bits()
 * drops it from user input, so only the queue threshold can raise it. The
 * badge is return-only: it latches in notify for the next WAIT, then
 * clears. */
#define V2_NOTIFY_MSG (1UL << 4)   /* queued message pending (userspace NET_MSG_BIT) */
#define V2_NOTIFY_FLOW (1UL << 62) /* return-only backpressure badge */
#define V2_NOTIFY_USER_MASK (~V2_NOTIFY_FLOW)

/* Filter a user-supplied V2_NOTIFY bitmask: kernel-reserved badges drop out. */
static inline uint64_t v2_notify_user_bits(uint64_t bits)
{
    return bits & V2_NOTIFY_USER_MASK;
}

#define V2_OK 0
#define V2_ERR_INVALID (-1)
#define V2_ERR_OVERFLOW (-2)
/* A blocked sender was released by the wait-cycle breaker: its queued
 * message was withdrawn, so the call failed and the peer owns nothing. */
#define V2_ERR_DEADLOCK (-3)

/* U-region layout (mirrors linker.ld: .utext @0x80400000 2M, .udata @0x80600000 2M).
 * R1.1 note: .udata is now mapped into NO thread (per-thread stacks live at
 * UBASE_STACK 0x81000000), so a pointer in [V2_U_TEXT_BASE, V2_U_END) is
 * rejected by the IPC range checks below rather than passing validation and
 * then faulting. Only the live per-thread frame window — which also carries
 * the R1.1 private stack windows — is accepted. */
#define V2_U_TEXT_BASE 0x80400000UL
#define V2_U_DATA_BASE 0x80600000UL

/* The live per-thread frame window: vpn N maps VA BASE + N*4096 (vm.c).
 * Every syscall buffer check, the DMA submit and V2_INV_SYSINFO use this one
 * pair of bounds; userspace mirrors it as ML_U_FRAME_BASE/ML_U_FRAME_VA
 * (userspace/include/services/v2_uabi.h).
 *
 * V2_U_END stays the one literal: it is both the end of the ELF image area
 * (elf.h anchors user images there, tools/verify.sh §1e3 parses it) and the
 * base of the frame window, which begins exactly where the image area ends. */
#define V2_U_END 0x80800000UL
#define V2_U_FRAME_BASE V2_U_END
#define V2_U_FRAME_END 0x82000000UL

/* Range validation limits for overflow-safe checks */
#define V2_MAX_RANGE_WORDS 262144UL /* 2MB max span (safety limit for u_copy) */

/* Wait kinds (mirror V2_C wk): 0 none, 1 send, 2 recv, 3 wait. */
#define V2_WK_NONE 0
#define V2_WK_SEND 1
#define V2_WK_RECV 2
#define V2_WK_WAIT 3

typedef struct {
    uint64_t words[V2_MSG_MAX];
    unsigned long sender; /* kernel-stamped tid, never user-supplied */
    unsigned long len;
} v2_slot_t;

typedef struct {
    v2_slot_t sendq[V2_IPC_Q];
    int send_head;
    int send_len;
    unsigned long recvq[V2_IPC_Q];
    int recv_head;
    int recv_len;
} v2_ep_t;

static inline int v2_ep_ok(unsigned long ep) { return ep < (unsigned long)V2_NEP; }

static inline int v2_len_ok(unsigned long len) { return len <= (unsigned long)V2_MSG_MAX; }

/* Overflow-safe [ua, ua+nwords*8) \subseteq [lo, hi), 8-byte aligned. bound: 1 iter-free check. */
static inline int v2_range_ok(uintptr_t ua, unsigned long nwords, uintptr_t lo, uintptr_t hi)
{
    uint64_t nbytes;
    if (nwords > V2_MAX_RANGE_WORDS) /* Guard against overflow in multiplication */
        return 0;
    if ((ua & 7UL) != 0) /* Enforce 8-byte alignment */
        return 0;
    nbytes = (uint64_t)nwords * 8u;
    if (ua < lo)
        return 0;
    if (ua > hi)
        return 0;
    if (nbytes > (uint64_t)(hi - ua)) /* Overflow-safe span check */
        return 0;
    return 1;
}

/* A user buffer inside the live frame window [BASE, END). One predicate for
 * every syscall that touches caller memory (SEND/ASEND copies IN, RECV and
 * the INVOKE copy-outs), so the accepted window is named in one place. */
static inline int v2_u_range_ok(uintptr_t ua, unsigned long nwords)
{
    return v2_range_ok(ua, nwords, (uintptr_t)V2_U_FRAME_BASE,
                       (uintptr_t)V2_U_FRAME_END);
}

/* SEND buffer: readable frame window (which also carries the R1.1 private
 * stack windows at 0x81000000). The legacy [0x80400000, 0x80800000)
 * .utext/.udata clause is gone: after R1.1 .udata is unmapped, so accepting
 * it would validate a pointer that then faults (possibly inside
 * u_copy_out_to, under a switched satp). */
static inline int v2_send_range_ok(uintptr_t ua, unsigned long nwords)
{
    if (!v2_len_ok(nwords))
        return 0;
    return v2_u_range_ok(ua, nwords);
}

/* RECV buffer: writable (same live frame window as SEND; text is RX).
 * Capacity is NOT capped at V2_MSG_MAX here: the copy loop is bounded by
 * the stored message length (<= V2_MSG_MAX), and oversized spans fail the
 * range check anyway. */
static inline int v2_recv_range_ok(uintptr_t ua, unsigned long nwords)
{
    return v2_u_range_ok(ua, nwords);
}

static inline void v2_ep_init(v2_ep_t *ep)
{
    int i;
    ep->send_head = 0;
    ep->send_len = 0;
    ep->recv_head = 0;
    ep->recv_len = 0;
    for (i = 0; i < V2_IPC_Q; i++) { /* bound: V2_IPC_Q */
        ep->sendq[i].sender = 0;
        ep->sendq[i].len = 0;
        ep->recvq[i] = 0;
    }
}

/* Queue a sender. 0 ok, V2_ERR_OVERFLOW when full (fail-closed). */
static inline int v2_q_send(v2_ep_t *ep, unsigned long sender, const uint64_t *w, unsigned long len)
{
    int tail;
    int i;
    if (!ep || !w || !v2_len_ok(len))
        return V2_ERR_INVALID;
    if (ep->send_len >= V2_IPC_Q)
        return V2_ERR_OVERFLOW;
    tail = (ep->send_head + ep->send_len) % V2_IPC_Q;
    for (i = 0; i < (int)len; i++) /* bound: V2_MSG_MAX */
        ep->sendq[tail].words[i] = w[i];
    ep->sendq[tail].sender = sender;
    ep->sendq[tail].len = len;
    ep->send_len++;
    return V2_OK;
}

/* Record a waiting receiver. 0 ok, V2_ERR_OVERFLOW when full. */
static inline int v2_q_wait(v2_ep_t *ep, unsigned long tid)
{
    int tail;
    if (!ep)
        return V2_ERR_INVALID;
    if (ep->recv_len >= V2_IPC_Q)
        return V2_ERR_OVERFLOW;
    tail = (ep->recv_head + ep->recv_len) % V2_IPC_Q;
    ep->recvq[tail] = tid;
    ep->recv_len++;
    return V2_OK;
}

/* Take the oldest waiter. 0 ok + *tid, V2_ERR_OVERFLOW(=empty) if none.
 * Null arguments are INVALID (distinct from empty, like v2_q_send). */
static inline int v2_q_take_waiter(v2_ep_t *ep, unsigned long *tid)
{
    if (!ep || !tid)
        return V2_ERR_INVALID;
    if (ep->recv_len <= 0)
        return V2_ERR_OVERFLOW;
    *tid = ep->recvq[ep->recv_head];
    ep->recv_head = (ep->recv_head + 1) % V2_IPC_Q;
    ep->recv_len--;
    return V2_OK;
}

/* Take the oldest queued send. 0 ok, V2_ERR_OVERFLOW(=empty) if none. */
static inline int v2_q_take_send(v2_ep_t *ep, v2_slot_t *out)
{
    int i;
    if (!ep || !out)
        return V2_ERR_INVALID;
    if (ep->send_len <= 0)
        return V2_ERR_OVERFLOW;
    for (i = 0; i < (int)ep->sendq[ep->send_head].len; i++) /* bound: V2_MSG_MAX */
        out->words[i] = ep->sendq[ep->send_head].words[i];
    out->sender = ep->sendq[ep->send_head].sender;
    out->len = ep->sendq[ep->send_head].len;
    ep->send_head = (ep->send_head + 1) % V2_IPC_Q;
    ep->send_len--;
    return V2_OK;
}

/* Withdraw the NEWEST queued send by `sender` from ep (R2.5 deadlock break):
 * a sender blocks after queueing exactly one message, so removing the newest
 * one undoes that send without disturbing earlier accepted messages. Compacts
 * the ring in place. Returns 1 if a message was dropped, 0 if none. */
static inline int v2_q_drop_last(v2_ep_t *ep, unsigned long sender)
{
    int i, drop = -1;
    if (!ep || ep->send_len <= 0)
        return 0;
    for (i = 0; i < ep->send_len; i++) /* bound: V2_IPC_Q */
    {
        int idx = (ep->send_head + i) % V2_IPC_Q;
        if (ep->sendq[idx].sender == sender)
            drop = i;
    }
    if (drop < 0)
        return 0;
    for (i = drop; i < ep->send_len - 1; i++) /* bound: V2_IPC_Q */
    {
        int dst = (ep->send_head + i) % V2_IPC_Q;
        int src = (ep->send_head + i + 1) % V2_IPC_Q;
        ep->sendq[dst] = ep->sendq[src];
    }
    ep->send_len--;
    return 1;
}

/* Copy-out with explicit truncation: returns V2_OK (full) or
 * V2_ERR_OVERFLOW (partial, never silent); *out_len = words written. */
static inline int v2_deliver(const v2_slot_t *s, uint64_t *dst, unsigned long cap, unsigned long *out_len)
{
    unsigned long n;
    unsigned long i;
    if (!s || !dst || !out_len)
        return V2_ERR_INVALID;
    n = s->len < cap ? s->len : cap;
    for (i = 0; i < n; i++) /* bound: V2_MSG_MAX */
        dst[i] = s->words[i];
    *out_len = n;
    return s->len > cap ? V2_ERR_OVERFLOW : V2_OK;
}

#endif /* V2_IPC_H */
