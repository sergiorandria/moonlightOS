/*
 * syscall_info_klog.h - KLOG INVOKE operation.
 *
 * Verbatim split from syscall_info.c; included only inside syscall_info_invoke in syscall_info.c. Not standalone: shares klog staging buffer.
 */
#ifndef SYSCALL_INFO_KLOG_H
#define SYSCALL_INFO_KLOG_H

    /* KLOG: drain the kernel log ring (console.c) into the caller's
     * frame-window buffer. tid1 only, like SYSINFO: boot/fault history
     * is init's business. cap must be a whole-word multiple <= ring. */
    if (op == V2_INV_KLOG)
    {
        unsigned long n;
        if (cur != V2_T_INIT)
            return V2_ERR_INVALID;
        if (a2 == 0 || (a2 % 8u) != 0 || a2 > (uint64_t)sizeof(klog_snapshot))
            return V2_ERR_INVALID;
        if (!v2_u_range_ok((uintptr_t)a1, (unsigned long)(a2 / 8u)))
            return V2_ERR_INVALID;
        n = klog_ring_snapshot(klog_snapshot, (unsigned long)a2);
        for (unsigned long i = n; i < (unsigned long)a2; i++) /* bound: a2 <= 8192 */
            klog_snapshot[i] = 0;
        u_copy_out((uintptr_t)a1, (const uint64_t *)klog_snapshot, (unsigned long)(a2 / 8u));
        return (long)n;
    }

#endif /* SYSCALL_INFO_KLOG_H */
