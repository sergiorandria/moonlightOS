/*
 * ipc_helpers_recv.h - receive entry point draining stashed messages first.
 *
 * Verbatim split from ipc_helpers.c; included only by ipc_helpers.c
 * in each userspace single-TU build. Not standalone: shares sender
 * state, flow-control latch and stash helpers in this TU.
 */
#ifndef LIB_IPC_HELPERS_RECV_H
#define LIB_IPC_HELPERS_RECV_H

/**
 * Wait for incoming message from any service.
 *
 * @param my_tid     This thread's TID (receive endpoint)
 * @param msg        Buffer to receive message
 * @param msg_size   Size of receive buffer
 * @param sender     Output: sender's TID
 * @return Number of bytes received, or negative on error
 */
int ipc_recv(uint32_t my_tid, void *msg, uint32_t msg_size, uint32_t *sender)
{
    moonlight_msg_t ipc_msg = {0};

    /* Deliver anything ipc_send_sync() deferred while waiting for a reply
     * before touching the kernel endpoint: those messages are already off
     * the wire and would otherwise be lost forever. */
    if (!ipc_stash_take(my_tid, &ipc_msg))
    {
        /* Receive on our own endpoint */
        int ret = moonlight_recv(my_tid, &ipc_msg);
        if (ret < 0)
            return ret;
    }

    /* Fill sender TID */
    if (sender)
        *sender = ipc_msg.sender_tcb;

    /* Copy inline words to output buffer */
    return (int)ipc_copy_out(&ipc_msg, msg, msg_size);
}

#endif /* LIB_IPC_HELPERS_RECV_H */
