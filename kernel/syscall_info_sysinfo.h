/*
 * syscall_info_sysinfo.h - SYSINFO INVOKE operation.
 *
 * Verbatim split from syscall_info.c; included only inside syscall_info_invoke in syscall_info.c. Not standalone: shares snapshot buffer.
 */
#ifndef SYSCALL_INFO_SYSINFO_H
#define SYSCALL_INFO_SYSINFO_H

    if (op != V2_INV_SYSINFO)
        return V2_ERR_INVALID;
    if (cur != V2_T_INIT)
        return V2_ERR_INVALID;
    /* Exact-size handshake: a caller built against another version gets
     * INVALID instead of a silently truncated/reinterpreted snapshot. */
    if (a2 != (uint64_t)sizeof(v2_sysinfo_t))
        return V2_ERR_INVALID;
    if (!v2_u_range_ok((uintptr_t)a1, (unsigned long)(sizeof(v2_sysinfo_t) / 8)))
        return V2_ERR_INVALID;

    sysinfo_fill();
    u_copy_out((uintptr_t)a1, (const uint64_t *)&sysinfo_snapshot,
               (unsigned long)(sizeof(v2_sysinfo_t) / 8));
    return (long)sizeof(v2_sysinfo_t);

#endif /* SYSCALL_INFO_SYSINFO_H */
