/*
 * ipc_helpers_stash.h - bounded deferred-message stash.
 *
 * Verbatim split from ipc_helpers.c; included only by ipc_helpers.c
 * in each userspace single-TU build. Not standalone: shares sender
 * state, flow-control latch and stash helpers in this TU.
 */
#ifndef LIB_IPC_HELPERS_STASH_H
#define LIB_IPC_HELPERS_STASH_H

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

#endif /* LIB_IPC_HELPERS_STASH_H */
