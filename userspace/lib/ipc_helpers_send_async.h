/*
 * ipc_helpers_send_async.h - fire-and-forget asynchronous send.
 *
 * Verbatim split from ipc_helpers.c; included only by ipc_helpers.c
 * in each userspace single-TU build. Not standalone: shares sender
 * state, flow-control latch and stash helpers in this TU.
 */
#ifndef LIB_IPC_HELPERS_SEND_ASYNC_H
#define LIB_IPC_HELPERS_SEND_ASYNC_H

/**
 * Send a message to a service without waiting for response (fire-and-forget).
 *
 * @param target_tid  Target service TID
 * @param msg         Message to send (must be ≤ 32 bytes)
 * @param msg_size    Size of message
 * @return 0 on success, negative on error
 */
int ipc_send_async(uint32_t target_tid, const void *msg, uint32_t msg_size)
{
    moonlight_msg_t ipc_msg = {0};

    ipc_msg.label = ((const ipc_message_t *)msg)->msg_type;
    /* Preserve the logical word count.  Struct protocols historically
     * accept four words, but raw-word protocols use length to distinguish
     * a one-word MSG_PING from a four-word seed reply. */
    ipc_msg.length = (msg_size + 7u) / 8u;
    if (ipc_msg.length > 4u)
        ipc_msg.length = 4u;

    /* Copy message bytes to words */
    const uint8_t *src = (const uint8_t *)msg;
    uint8_t *dst = (uint8_t *)ipc_msg.words;
    uint32_t copy_len = msg_size > 32 ? 32 : msg_size;
    for (uint32_t i = 0; i < copy_len; i++)
    {
        dst[i] = src[i];
    }

    /* Fire-and-forget: ASEND never parks (a blocking SEND here would
     * deadlock push-style servers against each other). OVERFLOW when
     * the target queue is full. */
    int rc = moonlight_asend(target_tid, &ipc_msg);
    ipc_note_send_result(rc);
    return rc;
}

#endif /* LIB_IPC_HELPERS_SEND_ASYNC_H */
