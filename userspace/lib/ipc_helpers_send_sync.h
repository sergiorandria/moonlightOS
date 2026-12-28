/*
 * ipc_helpers_send_sync.h - synchronous request and matched-reply wait.
 *
 * Verbatim split from ipc_helpers.c; included only by ipc_helpers.c
 * in each userspace single-TU build. Not standalone: shares sender
 * state, flow-control latch and stash helpers in this TU.
 */
#ifndef LIB_IPC_HELPERS_SEND_SYNC_H
#define LIB_IPC_HELPERS_SEND_SYNC_H

/**
 * Send a message to a service and wait for response.
 * Uses moonlight_send + moonlight_recv under the hood.
 *
 * @param sender_tid  This thread's TID (receive endpoint)
 * @param target_tid  Target service TID
 * @param msg         Message to send (must be ≤ 32 bytes)
 * @param msg_size    Size of message
 * @param resp        Response buffer (NULL if no response needed)
 * @param resp_size   Size of response buffer
 * @return Bytes copied to resp, or negative on error
 */
int ipc_send_sync(uint32_t sender_tid, uint32_t target_tid, const void *msg, uint32_t msg_size, void *resp,
                  uint32_t resp_size)
{
    moonlight_msg_t ipc_msg = {0};
    uint32_t req_msg_id;

    /* Generate message ID */
    req_msg_id = ipc_msg_id_counter++;
    if (ipc_msg_id_counter == 0)
        ipc_msg_id_counter = 1;

    /* Copy message struct to words (must fit in 32 bytes) */
    uint64_t msg_copy[4] = {0};
    const uint8_t *src_bytes = (const uint8_t *)msg;
    uint8_t *dst_bytes = (uint8_t *)msg_copy;
    uint32_t copy_len = msg_size > 32 ? 32 : msg_size;
    for (uint32_t i = 0; i < copy_len; i++)
    {
        dst_bytes[i] = src_bytes[i];
    }

    /* Inject msg_id at bytes 4-7 (after msg_type in every request struct) */
    msg_copy[0] = (msg_copy[0] & 0x00000000FFFFFFFFUL) | ((uint64_t)req_msg_id << 32);

    ipc_msg.label = (uint32_t)(msg_copy[0] & 0xFFFFFFFFUL);
    ipc_msg.length = 4; /* Always send 4 words */

    for (uint32_t i = 0; i < 4; i++)
    {
        ipc_msg.words[i] = msg_copy[i];
    }

    /* Send message */
    int send_ret = moonlight_send(target_tid, &ipc_msg);
    ipc_note_send_result(send_ret);
    if (send_ret < 0)
    {
        return send_ret;
    }

    /* Wait for response if requested */
    if (resp && resp_size > 0)
    {
        moonlight_msg_t resp_msg = {0};

        /* Block until our reply arrives. A message is accepted when it is
         * from the target and (a) it carries our msg_id, (b) it carries no
         * msg_id (0: services that do not echo), or (c) it has no payload
         * words. Anything else is traffic for another caller (or a stale
         * reply) and is stashed for ipc_recv() instead of being dropped. */
        while (1)
        {
            uint32_t reply_id;
            int recv_ret = moonlight_recv(sender_tid, &resp_msg);
            if (recv_ret < 0)
            {
                return recv_ret;
            }

            reply_id = resp_msg.length >= 1 ? (uint32_t)(resp_msg.words[0] >> 32) : 0;
            if (resp_msg.sender_tcb == target_tid &&
                (resp_msg.length == 0 || reply_id == 0 || reply_id == req_msg_id))
            {
                break;
            }
            ipc_stash_push(sender_tid, &resp_msg);
        }

        /* Copy inline response to caller's buffer */
        return (int)ipc_copy_out(&resp_msg, resp, resp_size);
    }

    return 0;
}

#endif /* LIB_IPC_HELPERS_SEND_SYNC_H */
