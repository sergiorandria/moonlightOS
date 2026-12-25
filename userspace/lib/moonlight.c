/* moonlight.c - userspace syscall stubs. Freestanding, no libc.
 *
 * RISC-V: real ecall with the kernel convention (a7=sysno, a0=cap/arg,
 * a1/a2=args, result in a0). Host-sim (unit tests): harmless stubs so
 * userspace logic links and runs on the build machine.
 */
#include "moonlight.h"

#ifdef __riscv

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

int moonlight_call(uint32_t ep_cptr, void *msg)
{
    /* V2 has no combined call: SEND then RECV (blocking rendezvous both
     * legs; NOT atomic — can deadlock without a waiter + replier).
     * Only used by host-linked servers; no shipping ELF calls this
     * (V2 servers drive u_ecall directly). */
    long rc = raw_ecall(MOONLIGHT_SYS_SEND, ep_cptr, (long)msg_words(msg),
                        (long)msg_send_words(msg));
    if (rc != 0)
        return (int)rc;
    return (int)raw_ecall(MOONLIGHT_SYS_RECV, ep_cptr, (long)msg_words(msg), (long)MOONLIGHT_SEND_WORDS);
}

int moonlight_recv(uint32_t ep_cptr, void *msg)
{
    /* NOTE: msg must not be kept in a2/a3 across the ecall below: the
     * kernel's RECV return convention delivers qube/ovf there. Safety
     * comes from raw_ecall_recv, which models a2/a3 as clobbered so
     * the compiler spills msg to the stack. */
    moonlight_msg_t *m = (moonlight_msg_t *)msg;
    long ret_a0, ret_a1;
    raw_ecall_recv(MOONLIGHT_SYS_RECV, ep_cptr, (long)msg_words(msg), (long)MOONLIGHT_SEND_WORDS, &ret_a0, &ret_a1);

    /* Kernel returns: a0 = word count (or negative error), a1 = sender TID */
    m->sender_tcb = (uint32_t)ret_a1;
    m->length = (uint32_t)ret_a0;

    return (int)ret_a0;
}

int moonlight_send(uint32_t ep_cptr, void *msg)
{
    return (int)raw_ecall(MOONLIGHT_SYS_SEND, ep_cptr, (long)msg_words(msg),
                          (long)msg_send_words(msg));
}

/* Fire-and-forget send: queues (or hands off to a waiter) and returns at
 * once, never parks. OVERFLOW when the queue is full. */
int moonlight_asend(uint32_t ep_cptr, void *msg)
{
    return (int)raw_ecall(MOONLIGHT_SYS_ASEND, ep_cptr, (long)msg_words(msg),
                          (long)msg_send_words(msg));
}

int moonlight_yield(void)
{
    return (int)raw_ecall(MOONLIGHT_SYS_YIELD, 0, 0, 0);
}

int moonlight_power(int do_reset)
{
    /* V2_POWER: 0 = poweroff, 1 = reboot. On success the machine halts and
     * this never returns; a negative return means the kernel refused. */
    return (int)raw_ecall(MOONLIGHT_SYS_POWER, (long)do_reset, 0, 0);
}

int moonlight_retype(uint32_t untyped_cptr, uint32_t type, size_t size, uint32_t dest_cptr)
{
    /* V1 Untyped-retype has no V2 equivalent: PT_ALLOC mints a zeroed frame
     * cap for the caller (the V2 way to acquire memory). type/size select
     * nothing; dest slot is the caller's to manage. Only used by
     * host-linked code; no shipping ELF calls this. */
    register long r_a0 asm("a0") = MOONLIGHT_INV_PT_ALLOC;
    register long r_a1 asm("a1") = 0;
    register long r_a2 asm("a2") = 0;
    register long r_a3 asm("a3") = 0;
    register long r_a7 asm("a7") = MOONLIGHT_SYS_INVOKE;
    (void)untyped_cptr;
    (void)type;
    (void)size;
    (void)dest_cptr;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a7) : "memory");
    return (int)r_a0;
}

int moonlight_cnode_copy(uint32_t dst, uint32_t src, uint32_t rights)
{
    /* V2 MINT (op 1): v2_mint(st, caller, src=a1, rights=a2, dst=a3). */
    register long r_a0 asm("a0") = MOONLIGHT_INV_MINT;
    register long r_a1 asm("a1") = (long)src;
    register long r_a2 asm("a2") = (long)rights;
    register long r_a3 asm("a3") = (long)dst;
    register long r_a7 asm("a7") = MOONLIGHT_SYS_INVOKE;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a7) : "memory");
    return (int)r_a0;
}

long moonlight_invoke(uint32_t op, long a1, long a2, long a3)
{
    /* V2_INVOKE(op, a1, a2, a3): the capability ops whose arguments are all
     * words - GRANT(src, dst_tid, dst_slot), MAP(slot, vpn), UNMAP(vpn),
     * REVOKE(slot), PT_ALLOC. Same register convention as the wrappers above,
     * with four live arguments, so a client can move a frame between
     * compartments (the net socket RPC's payload path needs exactly that). */
    register long r_a0 asm("a0") = (long)op;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = MOONLIGHT_SYS_INVOKE;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a7) : "memory");
    return r_a0;
}

int moonlight_putc(char c)
{
    return (int)raw_ecall(MOONLIGHT_SYS_PUTC, (long)(unsigned char)c, 0, 0);
}

int moonlight_getc(void)
{
    /* No V2 console-input ecall exists (input arrives via virtio-input IRQ
     * -> NOTIFY, consumed by the input server, not by raw ecalls). Never
     * trap: report RX-empty (-1, never blocks) per the header contract. */
    return -1;
}

int moonlight_sysinfo(void *out, unsigned long len)
{
    /* V2_INVOKE(SYSINFO, buf, len). a3 is reserved (the kernel ignores it),
     * so raw_ecall's three-argument form is sufficient. */
    return (int)raw_ecall(MOONLIGHT_SYS_INVOKE, MOONLIGHT_INV_SYSINFO,
                          (long)out, (long)len);
}

int moonlight_klog(char *out, unsigned long cap)
{
    /* V2_INVOKE(KLOG, buf, cap): bytes copied, or negative kernel error. */
    return (int)raw_ecall(MOONLIGHT_SYS_INVOKE, MOONLIGHT_INV_KLOG,
                          (long)out, (long)cap);
}

#else /* host-sim: linkable no-ops for unit tests */
#include <stdio.h>

int moonlight_call(uint32_t ep_cptr, void *msg)
{
    (void)ep_cptr;
    (void)msg;
    return 0;
}
int moonlight_recv(uint32_t ep_cptr, void *msg)
{
    (void)ep_cptr;
    (void)msg;
    return 0;
}
int moonlight_send(uint32_t ep_cptr, void *msg)
{
    (void)ep_cptr;
    (void)msg;
    return 0;
}
int moonlight_asend(uint32_t ep_cptr, void *msg)
{
    (void)ep_cptr;
    (void)msg;
    return 0;
}
int moonlight_yield(void)
{
    return 0;
}
int moonlight_power(int do_reset)
{
    (void)do_reset;
    return -1; /* host-sim: there is no machine to halt */
}
int moonlight_retype(uint32_t untyped_cptr, uint32_t type, size_t size, uint32_t dest_cptr)
{
    (void)untyped_cptr;
    (void)type;
    (void)size;
    (void)dest_cptr;
    return 0;
}
int moonlight_cnode_copy(uint32_t dst, uint32_t src, uint32_t rights)
{
    (void)dst;
    (void)src;
    (void)rights;
    return 0;
}
int moonlight_sysinfo(void *out, unsigned long len)
{
    (void)out;
    (void)len;
    return -1; /* host-sim: there is no kernel to ask */
}
int moonlight_klog(char *out, unsigned long cap)
{
    (void)out;
    (void)cap;
    return -1; /* host-sim: there is no kernel log ring */
}
long moonlight_invoke(uint32_t op, long a1, long a2, long a3)
{
    /* Host-sim: no capability table, no frames. Fail closed so the shell's
     * frame-moving paths report unavailable instead of pretending. */
    (void)op;
    (void)a1;
    (void)a2;
    (void)a3;
    return -1;
}

/* Host-sim console reroutes to stdio so shell logic runs in unit tests.
 * Weak so tests can override with scripted input/output buffers. */
__attribute__((weak)) int moonlight_putc(char c)
{
    return putchar(c);
}
__attribute__((weak)) int moonlight_getc(void)
{
    return -1;
}

#endif
