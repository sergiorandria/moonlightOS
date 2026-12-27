/*
 * syscall_ipc_notify.h - NOTIFY: qube gate, badge and waiter wake.
 *
 * Verbatim split from syscall_ipc.c; included only by syscall_ipc.c as
 * the single kernel translation unit. Not standalone: shares thread
 * table, endpoint and scheduler helpers defined in other kernel TUs.
 */
#ifndef SYSCALL_IPC_NOTIFY_H
#define SYSCALL_IPC_NOTIFY_H

void sys_notify(void)
{
    /* NOTIFY (mirrors V2_C c_notify): OR-accumulate, wake only
     * genuine waiters (wk == WAIT); rendezvous blocks untouched.
     * R2.4: enforce qube policy - cross-qube notify requires QX. */
    unsigned long t = (unsigned long)threads[cur].regs[10];
    uint64_t bits = threads[cur].regs[11];
    int woke = 0;
    threads[cur].sepc += 4;
    ipc_monitor_syscall(IPC_SYSCALL_NOTIFY);
    if (t >= (unsigned long)NTHREADS)
    {
        ipc_monitor_error(t, IPC_ERROR_INVALID_EP);
        threads[cur].regs[10] = (uint64_t)(long)V2_ERR_INVALID;
        return;
    }
    /* R2.4: qube gate for cross-qube notify */
    if (!qube_gate((unsigned long)cur, t))
    {
        ipc_monitor_error(t, IPC_ERROR_QUBE_DENIED);
        threads[cur].regs[10] = (uint64_t)(long)V2_ERR_INVALID;
        kputs("QUB: notify denied\n");
        return;
    }
    /* R2.6: only the kernel may raise the backpressure badge; strip it
     * from user input so a user signal can never be mistaken for flow
     * control (nor the reverse). */
    bits = v2_notify_user_bits(bits);
    threads[t].notify |= bits;
    /* Disable interrupts during state transition to prevent race. */
    if (threads[t].state == T_BLOCKED && threads[t].wait_kind == V2_WK_WAIT)
    {
        asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Disable STIE+SEIE */
        threads[t].state = T_RUNNABLE;
        threads[t].wait_kind = V2_WK_NONE;
        /* Wake-delivery: a thread woken from WAIT resumes past
         * the ecall with whatever a0 it blocked with (stale).
         * Pre-deliver the pending bits as its WAIT return
         * (UABI: a0 = bits); pending is preserved, so a
         * re-WAIT still collects — level-triggered parties
         * (admin loop) observe zero behavior change. Without
         * this, the first woken-WAIT consumer (thread A live
         * legs, Task 5) sees a stale return and parks. */
        threads[t].regs[10] = threads[t].notify;
        asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Re-enable STIE+SEIE */
        woke = 1;
    }
    threads[cur].regs[10] = (uint64_t)V2_OK;
    klog("[ipc] notify ");
    klog_char('0' + cur);
    klog(" -> ");
    klog_char('0' + (char)t);
    klog(" bits=");
    klog_hex(bits);
    klog(" wake=");
    klog_char(woke ? '1' : '0');
    klog_char('\n');
    return;
}

#endif /* SYSCALL_IPC_NOTIFY_H */
