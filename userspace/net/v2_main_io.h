/*
 * v2_main_io.h - ecalls, output helpers, IPC and timer primitives.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the net
 * server's single-TU build. Not standalone: it relies on types, constants
 * and helpers defined above the include site in v2_main.c.
 */
#ifndef V2_MAIN_IO_H
#define V2_MAIN_IO_H

static long u_ecall3(long sys, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2) : "r"(r_a7) : "memory");
    return r_a0;
}

static long u_ecall4(long sys, long a0, long a1, long a2, long a3)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3) : "r"(r_a7) : "memory");
    return r_a0;
}

static void u_putc(char c)
{
    u_ecall3(V2_PUTC, (long)(unsigned char)c, 0, 0);
}

static void u_puts(const char *s)
{
    while (*s) /* bound: NUL-terminated rodata literal */
        u_putc(*s++);
}

static void u_putu(unsigned long v)
{
    char b[20];
    int n = 0;
    if (v == 0)
    {
        u_putc('0');
        return;
    }
    while (v > 0 && n < 20) /* bound: 20 digits max */
    {
        b[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0)
    {
        n--;
        u_putc(b[n]);
    }
}

/* Dotted-decimal print of an MSB-first uint32 (cksum.h convention). */
static void net_put_ip(uint32_t ip)
{
    u_putu((unsigned long)((ip >> 24) & 0xFFu));
    u_putc('.');
    u_putu((unsigned long)((ip >> 16) & 0xFFu));
    u_putc('.');
    u_putu((unsigned long)((ip >> 8) & 0xFFu));
    u_putc('.');
    u_putu((unsigned long)(ip & 0xFFu));
}

static long u_send(unsigned long ep, const uint64_t *p, unsigned long n)
{
    return u_ecall3(V2_SEND, (long)ep, (long)p, (long)n);
}

/* Non-blocking reply path for deferred waiter traffic (S_DATA wakeups,
 * S_TIMEOUT expiries): queues behind a RECV-waiting owner like SEND, but
 * returns at once (OVERFLOW when the queue is full) instead of blocking.
 * A waiter owner that exited without closing can never wedge the server
 * loop through this path. Synchronous request/response legs keep the
 * rendezvous u_send above: the requester just spoke, proving it lives. */
static long u_asend(unsigned long ep, const uint64_t *p, unsigned long n)
{
    return u_ecall3(V2_ASEND, (long)ep, (long)p, (long)n);
}

static long u_invoke(long op, long a1, long a2, long a3); /* defined below; used by net_sdata_send */

/* T_DONE-style rendezvous reply: blocks until the requester RECVs
 * (backpressure, same as T_DONE). Call only for honored requests whose
 * sender is RECV-waiting per the client protocol. All replies share the
 * [w0, w1, 0, 0] shape. */
static void net_rpc_reply(unsigned long dst, uint64_t w0, uint64_t w1)
{
    uint64_t rep[4];
    rep[0] = w0;
    rep[1] = w1;
    rep[2] = 0;
    rep[3] = 0;
    u_send(dst, rep, 4);
}

/* Release our copy of a client payload cap: UNMAP the scratch view and
 * drop the granted cap out of our own table. The slot is single-use per
 * transfer, so without this the FIRST sender (the boot firewall) would hold
 * it valid forever and every later GRANT into it would fail V2_ERR_INVALID
 * with no way to reclaim it (the shell's `wget` hit exactly that). PT_FREE, not REVOKE: REVOKE is system-wide and would also
 * destroy the sender's own cap to the same frame while it is still using
 * it. PT_FREE drops only our side; the frame frees when the sender drops
 * its cap after the completion handshake. */
static void net_in_slot_done(unsigned long slot)
{
    u_invoke(V2_INV_UNMAP, (long)NET_SCRATCH_MAP_VPN, 0, 0);
    if (slot < (unsigned long)NET_CAP_SLOTS)
        (void)u_invoke(V2_INV_PT_FREE, (long)slot, 0, 0);
}

/* Deferred-reply liveness gate (design Sec 6): the waiter owner proved
 * alive when it sent S_RECV, but may have closed or lost the socket
 * since. Re-check ownership immediately before SENDing: a closed or
 * re-owned socket means the waiter is stale -> the caller clears it,
 * drops the datagram, and never SENDs. (No thread-state query exists in
 * the V2 UABI and the kernel stays untouched, so a bare thread exit with
 * the socket left open is not detectable here; deferred replies use
 * fire-and-forget ASEND precisely so even that case cannot wedge the
 * loop: the announcement queues or overflows, the server keeps running.) */
static int net_owner_live(long sid, unsigned owner)
{
    return net_sock_owned(sid, (unsigned long)owner);
}

/* Deferred [w0, w1, 0, 0] announcement via ASEND (never blocks; the
 * return code is informational: a dead or deaf owner just queues or
 * overflows while the loop continues). Validates that the destination
 * still owns the socket before sending to avoid stale replies (when
 * w1 encodes a socket ID, e.g., S_TIMEOUT). */
static void net_wake_reply(unsigned long dst, uint64_t w0, uint64_t w1)
{
    uint64_t rep[4];
    /* Validate destination still owns the socket before sending.
     * For S_TIMEOUT replies, w1 contains the socket ID.
     * For S_ERR/S_DATA replies, socket validation is implicit from
     * the waiter table cleared on close. */
    if (w0 == (uint64_t)S_TIMEOUT)
    {
        long sid = (long)w1; /* Socket ID in w1 for S_TIMEOUT */
        if (!net_owner_live(sid, (unsigned)dst))
            return; /* Socket closed or owner changed; drop reply */
    }
    rep[0] = w0;
    rep[1] = w1;
    rep[2] = 0;
    rep[3] = 0;
    (void)u_asend(dst, rep, 4);
}

/* net_udp_drop_if predicate: drop datagrams for ports with no bound
 * socket (N1: the loopback drain uses the same gate, so no special skip
 * is needed -- unbound traffic never parks). */
static int net_port_unbound(uint16_t dport)
{
    return net_sock_demux(dport) < 0;
}

/* S_CLOSE drain selector: single-threaded, so a file-scope port cell is
 * race-free. Set net_drop_port to the closing socket's bound port, then
 * net_udp_drop_if(net_drop_port_eq) discards only that socket's queued
 * datagrams (other sockets' traffic is untouched). */
static uint16_t net_drop_port;
static int net_drop_port_eq(uint16_t dport)
{
    return dport == net_drop_port;
}

/* Stage payload[0..n) into the shared S_DATA reply frame, grant it to
 * the client's RSVP slot, and announce [S_DATA, n, 0, 0] -- rendezvous
 * by default, fire-and-forget when use_asend (waiter wakeups, whose
 * owner may be gone). Returns 0 on announcement, -1 on MAP failure,
 * -2 on grant failure (client RSVP slot occupied: protocol violation;
 * the datagram was already dequeued and drops fail-closed). The caller
 * answers S_ERR on nonzero for synchronous legs. */
static int net_sdata_send(unsigned long dst, long rslot, const uint8_t *payload, unsigned long n, int use_asend)
{
    unsigned long k;
    uint8_t *fr;
    uint64_t ann[4];
    int grant_ok;
    if (!payload || n > (unsigned long)NET_UDP_PARK_PAY)
        return -1; /* documented bound: never stage past the scratch payload */
    if (u_invoke(V2_INV_MAP, rslot, (long)NET_SCRATCH_MAP_VPN, 0) != 0)
        return -1;
    fr = (uint8_t *)NET_SCRATCH_VA;
    for (k = 0; k < n; k++) /* bound: 1472 */
        fr[k] = payload[k];
    /* Grant before UNMAP: if GRANT fails, we can UNMAP cleanly without
     * losing the data. This prevents the race where UNMAP succeeds but
     * GRANT fails, leaving the client with an empty slot. */
    grant_ok = (int)u_invoke(V2_INV_GRANT, rslot, (long)dst, (long)V2_GRANT_ANY);
    u_invoke(V2_INV_UNMAP, (long)NET_SCRATCH_MAP_VPN, 0, 0);
    if (grant_ok < 0)
        return -2;
    ann[0] = (uint64_t)S_DATA;
    ann[1] = (uint64_t)n;
    /* The kernel chose the client's free slot; it travels in word 2 so the
     * client never has to reserve a slot number its ELF page caps might
     * already hold (that is exactly how `wget` used to fail). */
    ann[2] = (uint64_t)grant_ok;
    ann[3] = 0;
    if (use_asend)
        (void)u_asend(dst, ann, 4);
    else
        u_send(dst, ann, 4);
    return 0;
}

/* RECV returns words-written in a0, kernel-stamped sender in a1,
 * sender qube in a2, truncation flag in a3 (explicit, never silent). */
static long u_recv(unsigned long ep, uint64_t *buf, unsigned long cap, unsigned long *sender, unsigned long *qube,
                   unsigned long *ovf)
{
    register long r_a0 asm("a0") = (long)ep;
    register long r_a1 asm("a1") = (long)buf;
    register long r_a2 asm("a2") = (long)cap;
    register long r_a3 asm("a3") = 0;
    register long r_a7 asm("a7") = V2_RECV;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3) : "r"(r_a7) : "memory");
    *sender = (unsigned long)r_a1;
    *qube = (unsigned long)r_a2;
    *ovf = (unsigned long)r_a3;
    return r_a0;
}

static long u_invoke(long op, long a1, long a2, long a3)
{
    return u_ecall4(V2_INVOKE, op, a1, a2, a3);
}

/* rdtime Hz (DTB-derived), cached on first use; deadline budgets scale
 * from it instead of assuming QEMU's 10 MHz. Falls back to 10 MHz if the
 * kernel cannot answer (older kernel / transport hiccup). */
static uint64_t net_tick_hz(void)
{
    static uint64_t hz;
    if (hz == 0)
    {
        long r = u_invoke(V2_INV_TIMEBASE, 0, 0, 0);
        hz = r > 0 ? (uint64_t)r : 10000000UL;
    }
    return hz;
}

static long u_yield(void)
{
    return u_ecall3(V2_YIELD, 0, 0, 0);
}

static long u_wait(void)
{
    return u_ecall3(V2_WAIT, 0, 0, 0);
}

static void u_park(void)
{
    u_ecall3(V2_PARK, 0, 0, 0);
    for (;;) /* bound: inf - parked, never rescheduled */
        u_ecall3(V2_PARK, 0, 0, 0);
}

static uint64_t u_rdtime(void)
{
    uint64_t t;
    asm volatile("rdtime %0" : "=r"(t));
    return t;
}

static void net_fence(void)
{
    asm volatile("fence iorw,iorw" ::: "memory");
}

static uint32_t net_r(volatile uint32_t *regs, uint32_t off)
{
    return *(volatile uint32_t *)((uintptr_t)regs + off);
}

static void net_w(volatile uint32_t *regs, uint32_t off, uint32_t v)
{
    *(volatile uint32_t *)((uintptr_t)regs + off) = v;
}

#endif /* V2_MAIN_IO_H */
