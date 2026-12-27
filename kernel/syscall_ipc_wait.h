/*
 * syscall_ipc_wait.h - WAIT: pending bits delivery and race-closed park.
 *
 * Verbatim split from syscall_ipc.c; included only by syscall_ipc.c as
 * the single kernel translation unit. Not standalone: shares thread
 * table, endpoint and scheduler helpers defined in other kernel TUs.
 */
#ifndef SYSCALL_IPC_WAIT_H
#define SYSCALL_IPC_WAIT_H

void sys_wait(void)
{
    /* WAIT (mirrors V2_C c_wait): take bits or block, with race-closed
     * park (same stale-waiter class as RECV: a notify/message landing
     * between the check and the park must not strand us asleep). */
    threads[cur].sepc += 4;
    ipc_monitor_syscall(IPC_SYSCALL_WAIT);
    for (;;) /* bound: exits on bits-ready or park; wakes re-enter via scheduler */
    {
        if (threads[cur].notify != 0 || (cur < V2_NEP && eps[cur].send_len > 0))
        {
            uint64_t ret_bits = threads[cur].notify;
            if (cur < V2_NEP && eps[cur].send_len > 0)
                ret_bits |= V2_NOTIFY_MSG; /* queued message pending */
            threads[cur].regs[10] = ret_bits;
            threads[cur].notify = 0;
            threads[cur].wait_kind = V2_WK_NONE;
            klog("[ipc] wait tcb=");
            klog_char('0' + cur);
            klog(" bits=");
            klog_hex(threads[cur].regs[10]);
            klog_char('\n');
            return;
        }
        asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* mask STIE+SEIE: no preemption on UP */
        if (threads[cur].notify != 0 || (cur < V2_NEP && eps[cur].send_len > 0))
        {
            /* Signalled between our check and now: loop back and deliver. */
            asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory");
            continue;
        }
        threads[cur].state = T_BLOCKED;
        threads[cur].wait_kind = V2_WK_WAIT;
        break;
    }
    asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* re-enable before schedule */
    klog("[ipc] wait tcb=");
    klog_char('0' + cur);
    klog(" blocked\n");
    int n = pick_next();
    if (n < 0)
        halt_no_runnable();
    enter_thread(n);
}

#endif /* SYSCALL_IPC_WAIT_H */
