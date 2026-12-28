/*
 * v2_main_ipc.h - send, receive, wait and notify helpers.
 *
 * Verbatim split from adminvm/v2_main.c; included only by v2_main.c in the adminvm single-TU build.
 */
#ifndef ADMINVM_IPC_H
#define ADMINVM_IPC_H

static long u_send(unsigned long ep, const uint64_t *p, unsigned long n)
{
    return u_ecall3(V2_SEND, (long)ep, (long)p, (long)n);
}

/* RECV returns words-written in a0, kernel-stamped sender in a1,
 * sender qube in a2, truncation flag in a3 (explicit, never silent). */
static long u_recv(unsigned long ep, uint64_t *buf, unsigned long cap,
                   unsigned long *sender, unsigned long *qube,
                   unsigned long *ovf)
{
    register long r_a0 asm("a0") = (long)ep;
    register long r_a1 asm("a1") = (long)buf;
    register long r_a2 asm("a2") = (long)cap;
    register long r_a3 asm("a3") = 0;
    register long r_a7 asm("a7") = V2_RECV;
    asm volatile("ecall"
                 : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3)
                 : "r"(r_a7)
                 : "memory");
    *sender = (unsigned long)r_a1;
    *qube = (unsigned long)r_a2;
    *ovf = (unsigned long)r_a3;
    return r_a0;
}

static long u_wait(void)
{
    return u_ecall3(V2_WAIT, 0, 0, 0);
}

/* Wake the live client (kernel thread A, tid 0) once the broker HELLO
 * reply proves the broker is live. ADMIN_LIVE_BIT 2 is distinct from
 * thread B's bit-1 ping notify, already consumed by A's first WAIT. */
#define ADMIN_LIVE_BIT 2
#define LIVE_CLIENT_TID 0

static long u_notify(unsigned long t, unsigned long bits)
{
    return u_ecall3(V2_NOTIFY, (long)t, (long)bits, 0);
}

#endif /* ADMINVM_IPC_H */
