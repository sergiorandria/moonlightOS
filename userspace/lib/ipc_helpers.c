/*
 * ipc_helpers.c - IPC helper function implementations
 *
 * Uses the V2 IPC ABI with moonlight_msg_t structures.
 * ALL messages are sent inline (≤ 4 words = 32 bytes).
 * The shared memory path at 0x80700000 is removed — the kernel never
 * mapped that region, so any access would page-fault.
 *
 * Callers must ensure all IPC structs fit in 32 bytes by using
 * TTY_BUF_SIZE = 16 and chunking larger transfers across multiple sends.
 */

#include "services/ipc_helpers.h"
#include "moonlight.h"
#include "services/ipc_protocol.h"
#include <stdint.h>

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

/* Deferred inbound messages: ipc_send_sync may receive traffic from other
 * senders (or a stale reply from the target) while waiting for its own
 * response. Dropping those permanently loses work; keep a small bounded
 * FIFO per receiving thread and let ipc_recv() drain it first. When the
 * table is full the oldest entry is evicted, so memory is fixed and a
 * noisy peer cannot starve the waiter forever. */
#define IPC_STASH_MAX 16
#define IPC_STASH_WORDS MOONLIGHT_SEND_WORDS

typedef struct
{
    uint32_t owner;  /* receiving TID (sender_tid / my_tid) */
    uint32_t sender;
    uint32_t length; /* word count as reported by RECV */
    uint64_t words[IPC_STASH_WORDS];
    uint64_t seq;
    uint8_t used;
} ipc_stash_entry_t;

static ipc_stash_entry_t ipc_stash[IPC_STASH_MAX];
static uint64_t ipc_stash_seq;

static void ipc_stash_push(uint32_t owner, const moonlight_msg_t *msg)
{
    int slot = -1;
    int oldest = 0;
    uint32_t n = msg->length;

    if (n > IPC_STASH_WORDS)
        n = IPC_STASH_WORDS;
    for (int i = 0; i < IPC_STASH_MAX; i++)
    {
        if (!ipc_stash[i].used)
        {
            slot = i;
            break;
        }
        if (ipc_stash[i].seq < ipc_stash[oldest].seq)
            oldest = i;
    }
    if (slot < 0)
        slot = oldest; /* bounded: evict oldest, never grow */
    ipc_stash[slot].used = 1;
    ipc_stash[slot].owner = owner;
    ipc_stash[slot].sender = msg->sender_tcb;
    ipc_stash[slot].length = n;
    for (uint32_t i = 0; i < IPC_STASH_WORDS; i++)
        ipc_stash[slot].words[i] = i < n ? msg->words[i] : 0;
    ipc_stash[slot].seq = ++ipc_stash_seq;
}

/* Take the oldest stashed message for owner. Returns 1 when one was found. */
static int ipc_stash_take(uint32_t owner, moonlight_msg_t *out)
{
    int best = -1;
    for (int i = 0; i < IPC_STASH_MAX; i++)
    {
        if (!ipc_stash[i].used || ipc_stash[i].owner != owner)
            continue;
        if (best < 0 || ipc_stash[i].seq < ipc_stash[best].seq)
            best = i;
    }
    if (best < 0)
        return 0;
    memset(out, 0, sizeof(*out));
    out->sender_tcb = ipc_stash[best].sender;
    out->length = ipc_stash[best].length;
    for (uint32_t i = 0; i < ipc_stash[best].length; i++)
        out->words[i] = ipc_stash[best].words[i];
    ipc_stash[best].used = 0;
    return 1;
}

/* Copy inline words to a caller buffer, bounded by both the received word
 * count and the caller's byte capacity. Returns bytes copied. */
static uint32_t ipc_copy_out(const moonlight_msg_t *msg, void *buf, uint32_t size)
{
    uint32_t words = msg->length > MOONLIGHT_SEND_WORDS ? MOONLIGHT_SEND_WORDS : msg->length;
    uint32_t bytes = words * 8u;
    uint8_t *dst = (uint8_t *)buf;
    const uint8_t *src = (const uint8_t *)msg->words;

    if (bytes > size)
        bytes = size;
    for (uint32_t i = 0; i < bytes; i++)
        dst[i] = src[i];
    return bytes;
}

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

/**
 * Reply to a received message (fire-and-forget).
 */
int ipc_reply(uint32_t target_tid, const void *resp, uint32_t resp_size)
{
    return ipc_send_async(target_tid, resp, resp_size);
}

/**
 * Check flow control status.
 *
 * V2 cannot sample the kernel's pending-notify word without blocking, so
 * this reports the event userspace can observe without a new ABI: a SEND /
 * ASEND that returned V2_ERR_OVERFLOW since the previous call. The latch is
 * process-wide (ipc_send_async has no sender TID to key it by) and clears
 * on read, matching the one-shot backpressure contract: bit 0 set means
 * "slow down, the last burst overran a queue".
 */
uint32_t ipc_check_flow_control(uint32_t my_tid)
{
    uint32_t pending;
    (void)my_tid;
    pending = ipc_overflow_pending & 1u;
    ipc_overflow_pending = 0;
    return pending;
}
