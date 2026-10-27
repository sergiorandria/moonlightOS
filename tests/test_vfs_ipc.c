/* tests/test_vfs_ipc.c — drives the VFS server's IPC request/reply seam.
 *
 * Unlike test_vfs.c (which calls the vfs_* API directly), this includes
 * server.c so the real vfs_server_handle() dispatch is exercised: label
 * routing, the READ/WRITE frame-cap wire shape, reply lengths and the
 * unknown-sender fail-closed path. No kernel: moonlight_call/recv are
 * inert because the handler is called synchronously.
 *
 * Run: gcc -I userspace/abi -o /tmp/test_vfs_ipc tests/test_vfs_ipc.c \
 *          && /tmp/test_vfs_ipc
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#ifdef __linux__
#include <sys/mman.h>
#endif

#include "../userspace/vfs_server/server.c"

int moonlight_call(uint32_t ep, ipc_msg_t *msg)
{
    (void)ep;
    (void)msg;
    return 0;
}

int moonlight_recv(uint32_t ep, ipc_msg_t *msg)
{
    (void)ep;
    (void)msg;
    return 0;
}

#define A 1u
#define B 2u
#define UNK 0xFFFFFFFFu

/* Frame caps are integers on the host: use a low mapping (<4GB). */
static uint8_t *low_frame(void)
{
#ifdef __linux__
    void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (p == MAP_FAILED)
        return NULL;
    return p;
#else
    return NULL;
#endif
}

static int failures = 0;
#define CHECK(cond, why) do { \
    if (!(cond)) { printf("FAIL: %s (line %d)\n", why, __LINE__); failures++; } \
} while (0)

/* int result carried in words[0]; callers use the low 32 bits. */
static int reply_int(const ipc_msg_t *m)
{
    return (int)(uint32_t)m->words[0];
}

static void req(ipc_msg_t *m, uint32_t caller, uint32_t label, uint32_t len)
{
    memset(m, 0, sizeof(*m));
    m->sender_tcb = caller;
    m->label = label;
    m->length = len;
}

int main(void)
{
    printf("=== test_vfs_ipc ===\n");
    uint8_t *bk1 = low_frame();
    uint8_t *bk2 = low_frame();
    uint32_t cap1 = bk1 ? (uint32_t)(uintptr_t)bk1 : 0x10000000u;
    uint32_t cap2 = bk2 ? (uint32_t)(uintptr_t)bk2 : 0x10001000u;
    ipc_msg_t m;
    int fd;

    printf("backing %s\n", (bk1 && bk2) ? "low-mapped" : "UNAVAILABLE");

    /* Unknown sender: every label is denied before any table lookup. */
    req(&m, UNK, VFS_OP_READ, 3);
    m.words[0] = 0;
    m.words[1] = cap1;
    m.words[2] = 4;
    vfs_server_handle(&m);
    CHECK(m.length == 1 && reply_int(&m) == -1, "unknown sender denied");
    req(&m, A, 0xDEAD, 1);
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == -1, "unknown label denied");

    /* Owner RW, non-owner RW so B's rights path is exercised too. */
    CHECK(vfs_create(A, "ipc.txt", cap1, 4096, 0, VFS_RW) == 0, "create");
    fd = vfs_open(A, "ipc.txt", VFS_RW);
    CHECK(fd >= 0, "owner open RW");

    /* WRITE: words = {fd, caller frame cap, len}; reply is byte count. */
    memcpy((void *)(uintptr_t)cap2, "hello", 5);
    req(&m, A, VFS_OP_WRITE, 3);
    m.words[0] = (uint64_t)(uint32_t)fd;
    m.words[1] = cap2;
    m.words[2] = 5;
    vfs_server_handle(&m);
    CHECK(m.length == 1 && reply_int(&m) == 5, "ipc write bytes");
    CHECK(memcmp((void *)(uintptr_t)cap1, "hello", 5) == 0,
          "ipc write lands in file frame");

    /* READ: same shape, opposite direction. Rewind first. */
    CHECK(vfs_seek(A, fd, 0, VFS_SEEK_SET, NULL) == 0, "rewind");
    memset((void *)(uintptr_t)cap2, 0, 5);
    req(&m, A, VFS_OP_READ, 3);
    m.words[0] = (uint64_t)(uint32_t)fd;
    m.words[1] = cap2;
    m.words[2] = 5;
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == 5, "ipc read bytes");
    CHECK(memcmp((void *)(uintptr_t)cap2, "hello", 5) == 0,
          "ipc read copies into caller frame");

    /* EOF is a successful zero-byte read, not an error. */
    req(&m, A, VFS_OP_READ, 3);
    m.words[0] = (uint64_t)(uint32_t)fd;
    m.words[1] = cap2;
    m.words[2] = 5;
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == 0, "ipc read at EOF is 0");

    /* Zero length never touches the cap and is legal even with cap 0. */
    req(&m, A, VFS_OP_READ, 3);
    m.words[0] = (uint64_t)(uint32_t)fd;
    m.words[1] = 0;
    m.words[2] = 0;
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == 0, "zero-length read ok");

    /* Malformed / denied requests fail closed. */
    req(&m, A, VFS_OP_READ, 2); /* missing len word */
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == -1, "short read request denied");

    req(&m, A, VFS_OP_READ, 3);
    m.words[0] = (uint64_t)(uint32_t)fd;
    m.words[1] = 0; /* no frame cap */
    m.words[2] = 1;
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == -1, "null frame cap denied");

    req(&m, A, VFS_OP_READ, 3);
    m.words[0] = 99; /* never opened */
    m.words[1] = cap2;
    m.words[2] = 1;
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == -1, "bad fd denied");

    req(&m, A, VFS_OP_WRITE, 3);
    m.words[0] = (uint64_t)(uint32_t)fd;
    m.words[1] = cap2;
    m.words[2] = VFS_MAX_FILE_SIZE + 1u; /* over the cap bound */
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == -1, "oversized write denied");

    /* Non-owner with R-only fd cannot write through the IPC seam. */
    {
        int fb = vfs_open(B, "ipc.txt", VFS_READ);
        CHECK(fb >= 0, "B open R");
        req(&m, B, VFS_OP_WRITE, 3);
        m.words[0] = (uint64_t)(uint32_t)fb;
        m.words[1] = cap2;
        m.words[2] = 1;
        vfs_server_handle(&m);
        CHECK(reply_int(&m) == -1, "B ipc write denied");
        CHECK(vfs_close(B, fb) == 0, "B close");
    }

    /* Write truncation is reported as the short count, never overflow. */
    CHECK(vfs_seek(A, fd, 4095, VFS_SEEK_SET, NULL) == 0, "seek last byte");
    req(&m, A, VFS_OP_WRITE, 3);
    m.words[0] = (uint64_t)(uint32_t)fd;
    m.words[1] = cap2;
    m.words[2] = 8;
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == 1, "write clamps at file capacity");

    /* STAT reply carries the size/used pair in words[1..2]. */
    req(&m, A, VFS_OP_STAT, 4);
    memcpy(m.words, "ipc.txt", 8);
    vfs_server_handle(&m);
    CHECK(reply_int(&m) == 0, "ipc stat ok");
    CHECK(m.length == 3, "stat reply length");
    CHECK((uint32_t)m.words[1] == 4096 && (uint32_t)m.words[2] == 4096,
          "stat reply values");

    CHECK(vfs_close(A, fd) == 0, "close");

    if (failures == 0)
        printf("PASS: vfs ipc\n");
    else
        printf("FAIL: vfs ipc (%d)\n", failures);
    return failures ? 1 : 0;
}
