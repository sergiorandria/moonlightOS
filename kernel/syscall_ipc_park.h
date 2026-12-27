/*
 * syscall_ipc_park.h - yield, putc and park/exit syscalls.
 *
 * Verbatim split from syscall_ipc.c; included only by syscall_ipc.c as
 * the single kernel translation unit. Not standalone: shares thread
 * table, endpoint and scheduler helpers defined in other kernel TUs.
 */
#ifndef SYSCALL_IPC_PARK_H
#define SYSCALL_IPC_PARK_H

void sys_yield(void)
{
#if KERNEL_MONITOR_ENABLED
    sched_switches_voluntary++;
#endif
    threads[cur].sepc += 4;
    int n = pick_next();
    if (n < 0)
        halt_no_runnable();
    enter_thread(n);
}

void sys_putc(void)
{
    /* Forward through real SBI (M-mode): U prints via SBI. */
    sbi_putchar((char)threads[cur].regs[10]); /* a0 */
    threads[cur].sepc += 4;
    return;
}

void sys_park(void)
{
    /* Blocking primitive (mirrors V2_B UPark): park self.
     * Exit convention: a0==1 means "terminate" (Unix exit()).
     * The slot becomes T_DEAD and reusable by SPAWN/FORK/QCREATE
     * (slot selection scans on state alone); anything else parks.
     * a0 was previously ignored, so this is backward compatible.
     * WITHOUT an exit path every thread lives forever and dynamic
     * creation is dead (first SPAWN always OVERFLOWs). The exiting
     * thread's frames are NOT freed here — the reusing SPAWN (or
     * QDESTROY) reclaims them; see the reuse block in V2_INV_SPAWN.
     * qube_of is left stamped: reuse re-stamps (SPAWN/FORK inherit,
     * QCREATE mints fresh), so no stale-label window. */
    threads[cur].sepc += 4;
    if (threads[cur].regs[10] == 1)
    {
        threads[cur].state = T_DEAD;
        threads[cur].wait_kind = V2_WK_NONE;
        threads[cur].ipc_ptr = 0;
        threads[cur].ipc_cap = 0;
        threads[cur].notify = 0;
        klog("[sched] exited ");
        /* Supervised exit: respawn within budget (elf_loader.c). */
        elf_loader_on_clean_exit((unsigned)cur);
    }
    else
    {
        threads[cur].state = T_PARKED;
        klog("[sched] parked ");
    }
    klog_char('0' + cur);
    klog_char('\n');
    int n = pick_next();
    if (n < 0)
        halt_no_runnable();
    enter_thread(n);
}

#endif /* SYSCALL_IPC_PARK_H */
