/*
 * main_shim.h - startup shim, uname and mprotect checks.
 *
 * Verbatim split from linuxdemo/main.c; included only inside linux_main in main.c.
 */
#ifndef LINUXDEMO_MAIN_SHIM_H
#define LINUXDEMO_MAIN_SHIM_H

    /* ---- the startup shim: what libc asks before main() ----
     * Grouped because a binary that fails any of these dies before it prints
     * anything, so "all four answered" is the property worth asserting. */
    {
        long tid = lin(LIN_SYS_SET_TID_ADDRESS, (long)&demo_bss, 0, 0);
        long robust = lin(LIN_SYS_SET_ROBUST_LIST, (long)&demo_bss, 24, 0);
        long mask = lin(LIN_SYS_RT_SIGPROCMASK, 0 /* SIG_BLOCK */, 0, 0);
        long ids = (lin(LIN_SYS_GETEUID, 0, 0, 0) == 0) + (lin(LIN_SYS_GETGID, 0, 0, 0) == 0) +
                   (lin(LIN_SYS_GETEGID, 0, 0, 0) == 0);
        if (tid > 0 && robust == 0 && mask == 0 && ids == 3)
            (void)SAY("LINUX: startup shim ok\n");
        else
            (void)SAY("LINUX: startup shim FAIL\n");
    }

    /* uname: sysname is the string programs branch on, machine selects their
     * own code paths - so both are checked here, not just the return code. */
    if (lin(LIN_SYS_UNAME, (long)demo_uts, LIN_UTS_BYTES, 0) == 0 && same(demo_uts, "Linux") &&
        same(demo_uts + 4 * LIN_UTS_FIELD_LEN, "riscv64"))
        (void)SAY("LINUX: uname ok\n");
    else
        (void)SAY("LINUX: uname FAIL\n");

    /* mprotect: a mapped, page-aligned range is accepted (protection is not
     * enforced - the caps model already decided what this thread may touch),
     * an unmapped one is -ENOMEM like Linux. */
    {
        long mapped = lin(LIN_SYS_MPROTECT, (long)&demo_bss & ~4095L, 4096, 1 /* READ */);
        long unmapped = lin(LIN_SYS_MPROTECT, 0x90000000L, 4096, 1);
        if (mapped == 0 && unmapped == -LIN_ENOMEM)
            (void)SAY("LINUX: mprotect ok\n");
        else
            (void)SAY("LINUX: mprotect FAIL\n");
    }

#endif /* LINUXDEMO_MAIN_SHIM_H */
