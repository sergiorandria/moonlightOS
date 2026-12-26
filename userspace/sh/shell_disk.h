/*
 * shell_disk.h - persistent filesystem: `sync` and `mount`
 *
 * The shell's VFS (shell_vfs.h) lives in RAM. cryptblk owns a sealed
 * 48 KiB region on the virtio disk (CR_FILE_DISK) that survives reboots,
 * because the volume is wrapped under a reboot-stable password (see
 * userspace/cryptblk/v2_main.c: crypt_boot_pass). These applets move the
 * whole node array across that region, word by word (the V2 IPC argument
 * width is 8 bytes), with a two-word header:
 *
 *   word 0: magic "MLVFS1" (0x314653564C4D)
 *   word 1: image length in bytes (must equal sizeof(vfs_nodes))
 *   word 2..: the raw vfs_nodes[] bytes
 *
 * mount  -> disk -> vfs_nodes  (refuses a blank or foreign image)
 * sync   -> vfs_nodes -> disk  (commit + explicit DSYNC flush)
 *
 * Raw words, not ipc_send_sync: that helper injects a msg_id into bytes
 * 4-7 of word 0, and cryptblk matches its T_CALL tag on the whole word.
 * Replies are matched on the kernel-stamped sender instead.
 */

#ifndef SHELL_DISK_H
#define SHELL_DISK_H

#include "../lib/moonlight.h"

#define SH_DISK_TID 9  /* cryptblk qube 7 thread 9 */
#define SH_DISK_EP 1   /* our receive endpoint: the shell's own TID */
#define SH_T_CALL 1
#define SH_DISK_GET 7
#define SH_DISK_PUT 8
#define SH_DISK_SYNC 9

#define SH_DISK_MAGIC 0x314653564C4DUL /* "MLVFS1" LE, 6 bytes */
#define SH_DISK_HDR_WORDS 2UL
#define SH_DISK_WORDS ((sizeof(vfs_nodes) + 7UL) / 8UL)

/* One request/reply round trip. Returns 0 on a clean reply, -1 otherwise.
 * Stray traffic from another sender is skipped (bounded), never consumed
 * as this caller's reply. */
/* Transport seam. On target these are lib/moonlight's V2 ecalls; in the host
 * build (unit tests include shell_core.h without linking lib/moonlight.c)
 * they fail closed, so the applets link and report "disk unavailable". */
#if defined(__riscv)
static inline int sh_disk_send(uint32_t ep, void *m) { return moonlight_send(ep, m); }
static inline int sh_disk_recv(uint32_t ep, void *m) { return moonlight_recv(ep, m); }
#else
static inline int sh_disk_send(uint32_t ep, void *m)
{
    (void)ep;
    (void)m;
    return -1;
}
static inline int sh_disk_recv(uint32_t ep, void *m)
{
    (void)ep;
    (void)m;
    return -1;
}
#endif

/* Last transport failure code (0 when the last call succeeded): printed by
 * the applets so a denied send or a missing reply is diagnosable instead
 * of a bare "unreachable". */
static int sh_disk_rc;

/* Set when the reply carried the status word but no payload. cryptblk's
 * boot handoff answers early probes with a bare ack, which must not be
 * mistaken for a blank volume. */
static int sh_disk_short;

static int sh_disk_call(uint64_t op, uint64_t a, uint64_t b, uint64_t *out)
{
    moonlight_msg_t m;
    moonlight_msg_t r;
    unsigned long spins;
    int rc;

    m = (moonlight_msg_t){0};
    m.label = SH_T_CALL;
    m.length = 4;
    m.words[0] = SH_T_CALL;
    m.words[1] = op;
    m.words[2] = a;
    m.words[3] = b;
    sh_disk_short = 0;
    rc = sh_disk_send(SH_DISK_TID, &m);
    if (rc < 0) {
        sh_disk_rc = rc;
        return -1;
    }
    for (spins = 0; spins < 4096UL; spins++) { /* bound: 4096 */
        rc = sh_disk_recv(SH_DISK_EP, &r);
        if (rc < 0) {
            sh_disk_rc = rc;
            return -1;
        }
        if (r.sender_tcb != SH_DISK_TID)
            continue;
        if (r.length < 1 || r.words[0] != 0) {
            sh_disk_rc = r.length >= 1 ? (int)r.words[0] : -100;
            return -1;
        }
        if (r.length < 2)
            sh_disk_short = 1; /* bare ack: no payload in this reply */
        if (out && r.length >= 2)
            *out = r.words[1];
        sh_disk_rc = 0;
        return 0;
    }
    sh_disk_rc = -101; /* replies were all from other senders */
    return -1;
}

/* Pack/unpack 8 bytes of a caller buffer as one little-endian word. */
static uint64_t sh_disk_pack(const uint8_t *p)
{
    uint64_t w = 0;
    unsigned long i;
    for (i = 0; i < 8UL; i++) /* bound: 8 */
        w |= (uint64_t)p[i] << (8u * i);
    return w;
}

static void sh_disk_unpack(uint8_t *p, uint64_t w)
{
    unsigned long i;
    for (i = 0; i < 8UL; i++) /* bound: 8 */
        p[i] = (uint8_t)(w >> (8u * i));
}

/* Restore the on-disk image into the RAM VFS. Returns 0 restored, 1 blank
 * or foreign volume (nothing written), -1 transport/read failure. verbose
 * prints the reason; the boot path stays quiet unless it succeeded. */
static int sh_disk_mount(int verbose)
{
    uint8_t *img = (uint8_t *)vfs_nodes;
    uint64_t magic = 0, len = 0;
    unsigned long i;

    if (sh_disk_call(SH_DISK_GET, 0, 0, &magic) != 0) {
        if (verbose) {
            sh_puts("mount: no disk (cryptblk rc=");
            sh_print_ulong((unsigned long)(unsigned int)sh_disk_rc);
            sh_puts(")\n");
        }
        return -1;
    }
    if (sh_disk_short)
        return 2; /* answered before the volume was up: not ready yet */
    if (magic != SH_DISK_MAGIC) {
        if (verbose)
            sh_puts("mount: no saved filesystem\n");
        return 1;
    }
    if (sh_disk_call(SH_DISK_GET, 1, 0, &len) != 0 ||
        len != (uint64_t)sizeof(vfs_nodes)) {
        if (verbose)
            sh_puts("mount: image size mismatch, not mounted\n");
        return 1;
    }
    for (i = 0; i < SH_DISK_WORDS; i++) { /* bound: SH_DISK_WORDS */
        uint64_t w = 0;
        unsigned long off = i * 8UL;
        if (sh_disk_call(SH_DISK_GET, SH_DISK_HDR_WORDS + i, 0, &w) != 0) {
            if (verbose)
                sh_puts("mount: read failed, VFS left untouched\n");
            return -1;
        }
        if (off + 8UL <= sizeof(vfs_nodes))
            sh_disk_unpack(img + off, w);
    }
    vfs_initialized = 1;
    if (verbose) {
        sh_puts("mount: filesystem restored from disk (");
        sh_print_ulong((unsigned long)sizeof(vfs_nodes));
        sh_puts(" bytes)\n");
    }
    return 0;
}

/* `mount` applet: restore, with the reason when there is nothing to
 * restore. */
static inline int cmd_mount(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return sh_disk_mount(1) == 0 ? 0 : 1;
}

/* Current rdtime tick (DTB timebase on target), for a bounded boot retry. */
static inline uint64_t sh_disk_now(void)
{
#ifdef __riscv
    uint64_t t;
    asm volatile("rdtime %0" : "=r"(t));
    return t;
#else
    return 0;
#endif
}

/* How long the boot path waits for cryptblk to finish its seed/format/
 * unlock demo: ~3 s at the DTB timebase (10 MHz fallback). The probe
 * above can complete while cryptblk is still inside its handoff, which
 * answers with a bare ack; retrying past that window is what makes the
 * restore reliable. */
static inline uint64_t sh_disk_ready_budget(void)
{
    static uint64_t budget;
    if (budget == 0)
    {
        uint64_t hz = 10000000UL;
#if defined(__riscv)
        if (moonsh_invoke)
        {
            long r = moonsh_invoke(SH_INV_TIMEBASE, 0, 0, 0);
            if (r > 0)
                hz = (uint64_t)r;
        }
#endif
        budget = 3UL * hz;
    }
    return budget;
}

/* Boot restore: bring back the saved filesystem when there is one, else
 * install the stock RAM VFS so the shell is usable either way. Called once
 * from shell_main after the service probe. */
static inline void sh_disk_automount(void)
{
#if defined(__riscv)
    uint64_t t0 = sh_disk_now();
#endif
    int r;

    for (;;) {
        r = sh_disk_mount(0);
        if (r == 0) {
            shell_platform_write("mount: filesystem restored from disk\n", 37);
            return;
        }
        if (r == 1)
            break; /* a real, blank volume: nothing to restore */
#if defined(__riscv)
        if (sh_disk_now() - t0 < sh_disk_ready_budget()) {
            moonlight_yield();
            continue; /* cryptblk not serving the volume yet */
        }
#endif
        break; /* transport error or service still down */
    }
    vfs_init();
}

/* `sync` -> commit the RAM VFS to the on-disk image. */
static inline int cmd_sync(int argc, char **argv)
{
    const uint8_t *img = (const uint8_t *)vfs_nodes;
    unsigned long i;

    (void)argc;
    (void)argv;
    if (!vfs_initialized)
        vfs_init();
    if (sh_disk_call(SH_DISK_PUT, 0, SH_DISK_MAGIC, 0) != 0) {
        sh_puts("sync: disk unavailable (cryptblk rc=");
        sh_print_ulong((unsigned long)(unsigned int)sh_disk_rc);
        sh_puts(")\n");
        return 1;
    }
    if (sh_disk_call(SH_DISK_PUT, 1, (uint64_t)sizeof(vfs_nodes), 0) != 0) {
        sh_puts("sync: disk unavailable (cryptblk rc=");
        sh_print_ulong((unsigned long)(unsigned int)sh_disk_rc);
        sh_puts(")\n");
        return 1;
    }
    for (i = 0; i < SH_DISK_WORDS; i++) { /* bound: SH_DISK_WORDS */
        unsigned long off = i * 8UL;
        uint8_t tail[8];
        uint64_t w;
        unsigned long k;
        /* The final word past the array is padded from a zero tail so the
         * read never runs off the node array. */
        for (k = 0; k < 8UL; k++) /* bound: 8 */
            tail[k] = (off + k < sizeof(vfs_nodes)) ? img[off + k] : 0;
        w = sh_disk_pack(tail);
        if (sh_disk_call(SH_DISK_PUT, SH_DISK_HDR_WORDS + i, w, 0) != 0) {
            sh_puts("sync: write failed, filesystem not committed\n");
            return 1;
        }
    }
    if (sh_disk_call(SH_DISK_SYNC, 0, 0, 0) != 0) {
        sh_puts("sync: commit failed (data buffered, not sealed)\n");
        return 1;
    }
    sh_puts("sync: filesystem committed to disk\n");
    return 0;
}

#endif /* SHELL_DISK_H */
