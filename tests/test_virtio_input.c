/* tests/test_virtio_input.c - GUI VirtIO-input ring model (R1.4 / Task 1.11).
 *
 * The driver no longer programs its own queue: the kernel DMA window writes
 * the descriptor chain + available entry into the driver's ring page and the
 * driver only polls its own used ring. These tests pin the ring PAGE LAYOUT
 * (the kernel's offsets: used @512, buffers @1024) and the pure completion
 * model (a POOL of armed buffers: up to qnum well-formed completions, each
 * naming the descriptor slot its event landed in). The submit itself
 * (virtio_input_arm) is a syscall and is covered by the kernel's
 * tests/test_dma_window.c.
 *
 * Run: gcc -Wall -Wextra -Werror -o /tmp/test_virtio_input \
 *          tests/test_virtio_input.c && /tmp/test_virtio_input
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "../userspace/gui/virtio_input.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL line %d: %s\n", __LINE__, #condition); \
        return 1; \
    } \
} while (0)

/* The kernel writes the split-ring metadata at fixed offsets
 * (kernel/dma_window.h: desc @0, avail @256, used @512) and the driver names
 * its event buffer past V2_DMA_RING_RESERVED (1024). Pin the layout AND that
 * the whole object stays inside the one 4K frame the kernel programs (so a
 * kbd/mouse ring pair can never share a device page). */
static int test_layout(void)
{
    CHECK(offsetof(virtio_input_ring_t, used) == 512);
    CHECK(offsetof(virtio_input_ring_t, events) == 1024);
    CHECK(offsetof(virtio_input_ring_t, last_used_idx) >= 1152);
    CHECK(offsetof(virtio_input_ring_t, events) +
              VI_SLOTS * sizeof(struct virtio_input_event) <= 4096);
    CHECK(sizeof(virtio_input_ring_t) <= 4096);
    CHECK(_Alignof(virtio_input_ring_t) == 4096);
    return 0;
}

static void complete_one(virtio_input_ring_t *ring, uint32_t id, uint32_t len)
{
    volatile virtq_used_t *u = &ring->used;
    u->ring[u->idx % ring->qnum].id = id;
    u->ring[u->idx % ring->qnum].len = len;
    u->idx++;
}

static int test_completion(void)
{
    virtio_input_ring_t ring;
    uint16_t id = 0xffffu;
    memset(&ring, 0, sizeof(ring));
    ring.qnum = 16;

    /* Empty: nothing pending. */
    CHECK(virtio_input_next(&ring, 16, &id) == 0);

    /* One well-formed completion (id 0, full event). */
    complete_one(&ring, 0u, sizeof(struct virtio_input_event));
    CHECK(virtio_input_next(&ring, 16, &id) == 1);
    CHECK(id == 0u);
    CHECK(virtio_input_complete(&ring, id) == 1);
    CHECK(ring.last_used_idx == 1);
    CHECK(virtio_input_next(&ring, 16, &id) == 0);

    /* A second completion re-arms cleanly. */
    complete_one(&ring, 0u, sizeof(struct virtio_input_event));
    CHECK(virtio_input_next(&ring, 16, &id) == 1);
    CHECK(virtio_input_complete(&ring, id) == 1);
    CHECK(ring.last_used_idx == 2);
    return 0;
}

/* The device needs a POOL of buffers, not one. One host event batch (a key
 * press AND its release, or a pointer move) is a single SYN_REPORT carrying
 * several events; virtio_input_send pops ONE descriptor per event and, if any
 * pop finds no buffer, unpop()s the whole batch and reports queue-full, so a
 * single in-flight buffer loses EVERY event (QEMU trace:
 * virtio_input_queue_full). The driver therefore keeps up to qnum chains
 * outstanding: each completion names the descriptor slot whose buffer holds
 * the event (the rotation the kernel programs), and the driver consumes them
 * in order. */
static int test_pool(void)
{
    virtio_input_ring_t ring;
    uint16_t id = 0xffffu;
    memset(&ring, 0, sizeof(ring));
    ring.qnum = 16;

    /* One batch of three events -> three completions, ids 0,1,2 (the rotating
     * descriptor slots the kernel hands out), consumed in order. */
    complete_one(&ring, 0u, sizeof(struct virtio_input_event));
    complete_one(&ring, 1u, sizeof(struct virtio_input_event));
    complete_one(&ring, 2u, sizeof(struct virtio_input_event));
    CHECK(virtio_input_pending(&ring) == 3);
    CHECK(virtio_input_next(&ring, 16, &id) == 1);
    CHECK(id == 0u);
    CHECK(virtio_input_complete(&ring, id) == 1);
    CHECK(virtio_input_next(&ring, 16, &id) == 1);
    CHECK(id == 1u);
    CHECK(virtio_input_complete(&ring, id) == 1);
    CHECK(virtio_input_next(&ring, 16, &id) == 1);
    CHECK(id == 2u);
    CHECK(virtio_input_complete(&ring, id) == 1);
    CHECK(ring.last_used_idx == 3);
    CHECK(virtio_input_pending(&ring) == 0);
    CHECK(virtio_input_next(&ring, 16, &id) == 0);

    /* The ids are descriptor slots, so a re-armed pool wraps: the 17th
     * completion lands in slot 16 % 16 == 0. */
    memset(&ring, 0, sizeof(ring));
    ring.qnum = 16;
    ring.last_used_idx = 16;
    ring.used.idx = 16;
    complete_one(&ring, 0u, sizeof(struct virtio_input_event));
    CHECK(virtio_input_pending(&ring) == 1);
    CHECK(virtio_input_next(&ring, 16, &id) == 1);
    CHECK(id == 0u);
    return 0;
}

static int test_fail_closed(void)
{
    virtio_input_ring_t ring;
    uint16_t id = 0xffffu;
    memset(&ring, 0, sizeof(ring));

    /* Uninitialised ring (qnum 0) is rejected. */
    CHECK(virtio_input_pending(&ring) == -1);

    /* A descriptor id at or past the real queue length can never have been
     * published by the kernel: corrupt. */
    ring.qnum = 16;
    complete_one(&ring, 16u, sizeof(struct virtio_input_event));
    CHECK(virtio_input_next(&ring, 16, &id) == -1);
    CHECK(virtio_input_complete(&ring, 0u) == 0);

    /* A short completion is corrupt. */
    memset(&ring, 0, sizeof(ring));
    ring.qnum = 16;
    complete_one(&ring, 0u, 4u);
    CHECK(virtio_input_next(&ring, 16, &id) == -1);

    /* The device cannot complete more chains than the queue holds. */
    memset(&ring, 0, sizeof(ring));
    ring.qnum = 16;
    ring.used.idx = 17;
    CHECK(virtio_input_pending(&ring) == -1);
    return 0;
}

int main(void)
{
    if (test_layout() != 0)
        return 1;
    if (test_completion() != 0)
        return 1;
    if (test_pool() != 0)
        return 1;
    if (test_fail_closed() != 0)
        return 1;
    puts("PASS: test_virtio_input");
    return 0;
}
