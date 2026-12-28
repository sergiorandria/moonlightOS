/*
 * syscall_info_self.h - SELF and TIMEBASE INVOKE operations.
 *
 * Verbatim split from syscall_info.c; included only inside syscall_info_invoke in syscall_info.c.
 */
#ifndef SYSCALL_INFO_SELF_H
#define SYSCALL_INFO_SELF_H

    /* SELF: the caller's tid, which is also the only endpoint RECV will
     * accept for it. A spawned compartment cannot learn its slot number
     * any other way (SPAWN's return value goes to the spawner), and the
     * display server's client ABI needs it to address input events. */
    if (op == V2_INV_SELF)
    {
        if (a1 != 0 || a2 != 0)
            return V2_ERR_INVALID;
        return (long)cur;
    }
    /* TIMEBASE: rdtime Hz for deadline scaling. Not info-disclosive
     * (the DTB is firmware-public), so unlike SYSINFO every tid may
     * call it; services cache the answer instead of assuming 10 MHz. */
    if (op == V2_INV_TIMEBASE)
    {
        if (a1 != 0 || a2 != 0)
            return V2_ERR_INVALID;
        return (long)v2_tick_hz();
    }

#endif /* SYSCALL_INFO_SELF_H */
