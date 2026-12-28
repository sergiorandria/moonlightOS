/*
 * syscall_info_snapshot.h - BSS snapshot buffer and free-frame count.
 *
 * Verbatim split from syscall_info.c; included only by syscall_info.c in the kernel single-TU build.
 */
#ifndef SYSCALL_INFO_SNAPSHOT_H
#define SYSCALL_INFO_SNAPSHOT_H

/* The snapshot is a fixed 1.1 KiB: keep it in kernel BSS rather than on the
 * 4 KiB trap stack that also carries the whole syscall path (K9). Only
 * V2_T_INIT may call, and the kernel is single-hart here, so one buffer
 * cannot be observed half-written. */
static v2_sysinfo_t sysinfo_snapshot;

static uint64_t sysinfo_frames_free(void)
{
    uint64_t n = 0;
    for (int f = 0; f < V2_FRAME_TOTAL; f++) /* bound: V2_FRAME_TOTAL */
    {
        if (frame_bitmap[f])
            n++;
    }
    return n;
}

#endif /* SYSCALL_INFO_SNAPSHOT_H */
