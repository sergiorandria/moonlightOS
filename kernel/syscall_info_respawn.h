/*
 * syscall_info_respawn.h - RESPAWN INVOKE operation.
 *
 * Verbatim split from syscall_info.c; included only inside syscall_info_invoke in syscall_info.c.
 */
#ifndef SYSCALL_INFO_RESPAWN_H
#define SYSCALL_INFO_RESPAWN_H

    /* RESPAWN: init-driven reclaim+respawn of a supervised service.
     * Same budget/eligibility as the fault and park-exit hooks
     * (elf_loader.c); exists so supervision is exercisable live
     * (shell `respawn <tid>`) instead of only on a real fault. */
    if (op == V2_INV_RESPAWN)
    {
        unsigned tid;
        if (cur != V2_T_INIT)
            return V2_ERR_INVALID;
        tid = (unsigned)a1;
        if (a1 < 0 || a1 >= (long)NTHREADS)
            return V2_ERR_INVALID;
        if (!v2_respawn_eligible(tid))
        {
            kputs("[supervise] tid=");
            kputdec((unsigned long)tid);
            kputs(" not supervised\n");
            return V2_ERR_INVALID;
        }
        (void)v2_tid_reclaim((unsigned long)tid);
        return elf_loader_respawn(tid) ? 0 : V2_ERR_OVERFLOW;
    }

#endif /* SYSCALL_INFO_RESPAWN_H */
