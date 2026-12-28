/*
 * ipc_helpers_reply.h - reply shim and flow-control latch read.
 *
 * Verbatim split from ipc_helpers.c; included only by ipc_helpers.c
 * in each userspace single-TU build. Not standalone: shares sender
 * state, flow-control latch and stash helpers in this TU.
 */
#ifndef LIB_IPC_HELPERS_REPLY_H
#define LIB_IPC_HELPERS_REPLY_H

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

#endif /* LIB_IPC_HELPERS_REPLY_H */
