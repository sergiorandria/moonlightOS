/*
 * ipc_helpers_state.h - freestanding memset, message-id counter and overflow latch.
 *
 * Verbatim split from ipc_helpers.c; included only by ipc_helpers.c
 * in each userspace single-TU build. Not standalone: shares sender
 * state, flow-control latch and stash helpers in this TU.
 */
#ifndef LIB_IPC_HELPERS_STATE_H
#define LIB_IPC_HELPERS_STATE_H

/* Simple memset implementation (freestanding) */
void *memset(void *s, int c, unsigned long n)
{
    unsigned char *p = (unsigned char *)s;
    while (n--)
        *p++ = (unsigned char)c;
    return s;
}

/* Per-thread message ID counter for request-response matching */
static uint32_t ipc_msg_id_counter = 1;

/* V2 kernel error for a full endpoint queue (kernel/ipc.h V2_ERR_OVERFLOW). */
#define IPC_HELPER_ERR_OVERFLOW (-2)

/* Conservative backpressure signal: V2 has no non-blocking way to read the
 * kernel's flow-control notify bit (WAIT always parks when no bits are
 * pending), but a send that returns OVERFLOW is the same event observed at
 * the call site. Latch it so ipc_check_flow_control() can report and clear
 * it without a spinning sender. */
static uint32_t ipc_overflow_pending;

static void ipc_note_send_result(int rc)
{
    if (rc == IPC_HELPER_ERR_OVERFLOW)
        ipc_overflow_pending = 1u;
}

#endif /* LIB_IPC_HELPERS_STATE_H */
