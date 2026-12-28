/*
 * moonlight_ipc.h - RISC-V call, receive, send, asend, yield and power stubs.
 *
 * Verbatim split from moonlight.c; included only by moonlight.c
 * in the relevant RISC-V or host-sim branch. Not standalone:
 * shares syscall helpers defined in earlier unity headers.
 */
#ifndef LIB_MOONLIGHT_IPC_H
#define LIB_MOONLIGHT_IPC_H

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

#endif /* LIB_MOONLIGHT_IPC_H */
