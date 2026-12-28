/*
 * virtio_input_fence.h - device-kick memory fence.
 *
 * Verbatim split from virtio_input.c; included only by virtio_input.c
 * in the GUI single-TU build. Not standalone: shares ring state and
 * fence helper defined in earlier unity headers.
 */
#ifndef VIRTIO_INPUT_FENCE_H
#define VIRTIO_INPUT_FENCE_H

/* Memory fence for device-kick ordering */
static inline void virtio_fence(void) {
#ifdef __riscv
    asm volatile("fence rw,rw" ::: "memory");
#else
    __asm__ volatile("" ::: "memory");
#endif
}

#endif /* VIRTIO_INPUT_FENCE_H */
