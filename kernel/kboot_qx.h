/*
 * kboot_qx.h - boot QX capability grant helper.
 *
 * Verbatim split from kboot.c; included only by kboot.c in the kernel single-TU build.
 */
#ifndef KBOOT_QX_H
#define KBOOT_QX_H

/* R1.9/S10: grant one QX capability (the qube-cross IPC gate bit) to `tid`.
 * The IPC raw gate (qube_raw_ok) denies a cross-qube delivery unless the
 * SENDER holds QX, so a service placed in a non-zero qube needs QX both to
 * reach its peer and to be reached by it. QX is an IPC gate bit only, never a
 * memory right (caps.h): the cap names no frame (V2_QX_OBJ) and carries no
 * R/W/X. Fails silently (no free slot) rather than corrupting a frame cap. */
static void qube_grant_qx(int tid)
{
    int s;
    if (tid < 0 || tid >= NTHREADS)
        return;
    for (s = 0; s < V2_CAP_SLOTS; s++)
    { /* bound: V2_CAP_SLOTS */
        if (!caps.caps[tid][s].valid)
        {
            caps.caps[tid][s].valid = 1;
            caps.caps[tid][s].obj = V2_QX_OBJ;
            caps.caps[tid][s].rights = V2_RIGHT_QX;
            caps.caps[tid][s].root = 0;
            return;
        }
    }
}

#endif /* KBOOT_QX_H */
