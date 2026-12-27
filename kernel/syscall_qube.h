/*
 * syscall_qube.h - QX capability probe and cross-qube delivery gate.
 *
 * Verbatim split from syscall.c; included only by syscall.c as the
 * single kernel translation unit. Not standalone: shares thread table,
 * capability tables and helpers defined in other kernel TUs.
 */
#ifndef SYSCALL_QUBE_H
#define SYSCALL_QUBE_H

/* QX grant check: does tid hold any valid cap carrying V2_RIGHT_QX?
 * Bounded scan of the thread's own cap table; fail-closed (bad tid = 0). */
int qube_has_qx(unsigned long tid)
{
    int s;
    if (tid >= (unsigned long)NTHREADS)
        return 0;
    for (s = 0; s < V2_CAP_SLOTS; s++)
    { /* bound: V2_CAP_SLOTS */
        if (caps.caps[tid][s].valid && (caps.caps[tid][s].rights & V2_RIGHT_QX))
            return 1;
    }
    return 0;
}

/* The one predicate the IPC handoff asks: may `src` deliver to `dst`?
 *
 * Semantically identical to qube_raw_ok(..., qube_has_qx(src)), with the cap
 * scan made LAZY. qube_raw_ok only consults the QX bit when the two tids sit
 * in different qubes, but as a function argument the scan ran anyway - so a
 * same-qube message (every boot service, every shell->service call) paid a
 * walk of up to 64 cap slots, twice per SEND, for a bit nobody read. Asking
 * the labels first costs two loads in that case; the scan happens only for a
 * cross-qube hop, which is exactly when it can change the answer. */
int qube_gate(unsigned long src, unsigned long dst)
{
    if (src >= (unsigned long)NTHREADS || dst >= (unsigned long)NTHREADS)
        return 0; /* fail closed: an unknown tid is not a peer */
    if (qube_of[src] == qube_of[dst])
        return 1; /* same qube: mutual trust, no QX needed */
    return qube_has_qx(src);
}

#endif /* SYSCALL_QUBE_H */
