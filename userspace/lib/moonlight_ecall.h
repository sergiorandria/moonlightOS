/*
 * moonlight_ecall.h - raw ecall helpers and wire-word accessors.
 *
 * Verbatim split from moonlight.c; included only by moonlight.c
 * in the relevant RISC-V or host-sim branch. Not standalone:
 * shares syscall helpers defined in earlier unity headers.
 */
#ifndef LIB_MOONLIGHT_ECALL_H
#define LIB_MOONLIGHT_ECALL_H

static inline long raw_ecall(long sys, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a7) : "memory");
    return r_a0;
}

/* raw_ecall variant that captures both a0 and a1 for RECV */
static inline void raw_ecall_recv(long sys, long a0, long a1, long a2, long *out_a0, long *out_a1)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    /* The kernel's RECV return convention delivers qube/ovf in a2/a3,
     * clobbering the caller's registers: model a2/a3 as read-write so
     * the compiler spills live values (e.g. a message pointer) across
     * the trap instead of keeping them in a2/a3. */
    register long r_a3 asm("a3") = 0;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3) : "r"(r_a7) : "memory");
    *out_a0 = r_a0;
    *out_a1 = r_a1;
}

/* V2 wire view of a moonlight_msg_t: leading words only, capped at
 * MOONLIGHT_SEND_WORDS (== V2_MSG_MAX; longer spans fail INVALID). */
static inline uint64_t *msg_words(void *msg)
{
    return ((moonlight_msg_t *)msg)->words;
}

/* V2 SEND/ASEND take an explicit word count.  Use the message's declared
 * length when it is meaningful, capped at the wire maximum; a zero length
 * from legacy callers keeps the historical four-word transfer.  Sending a
 * one-word MSG_PING as four words is not just wasteful: raw-word services
 * (cryptblk's seed handoff) distinguish a ping from a four-word seed reply
 * by length, so the count is part of the protocol. */
static inline unsigned long msg_send_words(const void *msg)
{
    const moonlight_msg_t *m = (const moonlight_msg_t *)msg;
    unsigned long n = m->length;
    if (n == 0 || n > MOONLIGHT_SEND_WORDS)
        n = MOONLIGHT_SEND_WORDS;
    return n;
}

#endif /* LIB_MOONLIGHT_ECALL_H */
