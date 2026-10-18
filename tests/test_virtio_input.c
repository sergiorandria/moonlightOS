/* tests/test_virtio_input.c - GUI VirtIO-input ring model (R1.4 / Task 1.11).
 *
 * The driver no longer programs its own queue: the kernel DMA window writes
 * the descriptor chain + available entry into the driver's ring page and the
 * driver only polls its own used ring. These tests pin the ring PAGE LAYOUT
 * (the kernel's offsets: used @512, buffers @1024) and the pure completion
 * model (exactly one well-formed completion pending at a time). The submit
 * itself (virtio_input_arm) is a syscall and is covered by the kernel's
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

static int test_fail_closed(void)
{
    virtio_input_ring_t ring;
    uint16_t id = 0xffffu;
    memset(&ring, 0, sizeof(ring));

    /* Uninitialised ring (qnum 0) is rejected. */
    CHECK(virtio_input_pending(&ring) == -1);

    /* A foreign descriptor id (only slot 0 is ever named) is corrupt. */
    ring.qnum = 16;
    complete_one(&ring, 3u, sizeof(struct virtio_input_event));
    CHECK(virtio_input_next(&ring, 16, &id) == -1);
    CHECK(virtio_input_complete(&ring, 0u) == 0);

    /* A short completion is corrupt. */
    memset(&ring, 0, sizeof(ring));
    ring.qnum = 16;
    complete_one(&ring, 0u, 4u);
    CHECK(virtio_input_next(&ring, 16, &id) == -1);

    /* More than one completion without a re-arm is corrupt (the window keeps
     * one chain in flight). */
    memset(&ring, 0, sizeof(ring));
    ring.qnum = 16;
    ring.used.idx = 2;
    CHECK(virtio_input_pending(&ring) == -1);
    return 0;
}

int main(void)
{
    if (test_layout() != 0)
        return 1;
    if (test_completion() != 0)
        return 1;
    if (test_fail_closed() != 0)
        return 1;
    puts("PASS: test_virtio_input");
    return 0;
}
