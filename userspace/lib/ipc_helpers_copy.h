/*
 * ipc_helpers_copy.h - bounded inline-word copy-out helper.
 *
 * Verbatim split from ipc_helpers.c; included only by ipc_helpers.c
 * in each userspace single-TU build. Not standalone: shares sender
 * state, flow-control latch and stash helpers in this TU.
 */
#ifndef LIB_IPC_HELPERS_COPY_H
#define LIB_IPC_HELPERS_COPY_H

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

#endif /* LIB_IPC_HELPERS_COPY_H */
