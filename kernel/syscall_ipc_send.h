/*
 * syscall_ipc_send.h - SEND: validation, direct handoff and queue park.
 *
 * Verbatim split from syscall_ipc.c; included only by syscall_ipc.c as
 * the single kernel translation unit. Not standalone: shares thread
 * table, endpoint and scheduler helpers defined in other kernel TUs.
 */
#ifndef SYSCALL_IPC_SEND_H
#define SYSCALL_IPC_SEND_H

#include "services.h" /* T_TTY: shell->tty live marker below */

void sys_send(void)
{
    /* SEND (mirrors V2_C c_send): validate (ep -> range) -> copy
     * IN -> handoff to oldest waiter or queue + block. */
    unsigned long ep = (unsigned long)threads[cur].regs[10];
    uintptr_t up = (uintptr_t)threads[cur].regs[11];
    unsigned long ln = (unsigned long)threads[cur].regs[12];
    uint64_t kb[V2_MSG_MAX];
    unsigned long r;
    threads[cur].sepc += 4;
    ipc_monitor_syscall(IPC_SYSCALL_SEND);
    if (!v2_ep_ok(ep) || !v2_send_range_ok(up, ln))
    {
        ipc_monitor_error(ep, IPC_ERROR_INVALID_EP);
        threads[cur].regs[10] = (uint64_t)(long)V2_ERR_INVALID;
        return;
    }
    if (ep >= (unsigned long)NTHREADS)
    {
        ipc_monitor_error(ep, IPC_ERROR_INVALID_EP);
        threads[cur].regs[10] = (uint64_t)(long)V2_ERR_INVALID;
        return;
    }
    v2_ep_t *e = &eps[ep];
    u_copy_in(kb, up, ln);
    ipc_monitor_queue_depth(ep, e->send_len);
    /* Raw gate (peek before dequeue: fail-closed, no state lost on
     * reject). Cross-qube handoff needs QX on the sender. */
    if (e->recv_len > 0)
    {
        unsigned long peek = e->recvq[e->recv_head];
        if (peek >= (unsigned long)NTHREADS || !qube_gate((unsigned long)cur, peek))
        {
            threads[cur].regs[10] = (uint64_t)(long)V2_ERR_INVALID;
            kputs("QUB: xread denied\n");
            return;
        }
    }
    if (v2_q_take_waiter(e, &r) == V2_OK && r < (unsigned long)NTHREADS)
    {
        /* Cross-qube gate (same as ASEND): validate the dequeued waiter
         * before handoff. The peek above covers the common case; this
         * closes the peek->take race (IRQs on) fail-closed. */
        if (r >= (unsigned long)NTHREADS || !qube_gate((unsigned long)cur, r))
        {
            threads[cur].regs[10] = (uint64_t)(long)V2_ERR_INVALID;
            kputs("QUB: xread denied\n");
            return;
        }
        /* Direct delivery: receiver is waiting, copy message and wake.
         * Disable interrupts during state transition to prevent race. */
        unsigned long cap = (unsigned long)threads[r].ipc_cap;
        unsigned long nw = ln < cap ? ln : cap;
        unsigned long ovf = ln > cap ? 1 : 0;
        u_copy_out_to(r, threads[r].ipc_ptr, kb, nw);
        threads[r].regs[10] = (uint64_t)nw;
        threads[r].regs[11] = (uint64_t)cur; /* kernel-stamped */
        threads[r].regs[12] = (uint64_t)qube_of[cur];
        threads[r].regs[13] = (uint64_t)ovf;
        /* Critical: atomic state transition during handoff */
        asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Disable STIE+SEIE */
        threads[r].state = T_RUNNABLE;
        threads[r].wait_kind = V2_WK_NONE;
        ipc_deadlock_wait_end(r);                                          /* Clear wait-for relationship */
        asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Re-enable STIE+SEIE */
        threads[cur].regs[10] = (uint64_t)V2_OK;
        ipc_monitor_direct_delivery();
        ipc_monitor_message_sent(ep);
        ipc_monitor_message_received(ep);
        ipc_monitor_waiter_dequeued(ep);
        static int shell_live_logged = 0;
        if (!shell_live_logged && cur == 1 && r == T_TTY)
        {
            shell_live_logged = 1;
            kputs("[ipc] send tcb=1 -> 21\n");
        }
        else if (boot_log_enabled)
        {
            kputs("[ipc] send tcb=");
            sbi_putchar('0' + cur);
            kputs(" -> ");
            sbi_putchar('0' + (char)r);
            kputs(" ep=");
            kputdec(ep);
            kputs(" len=");
            kputdec((unsigned long)nw);
            kputs(" ovf=");
            sbi_putchar(ovf ? '1' : '0');
            sbi_putchar('\n');
        }
        enter_thread((int)r);
        return; /* Exit SEND immediately after direct delivery */
    }
    /* Park-race discipline: claim BLOCKED+SEND before queueing. A receiver
     * that takes our message in the window below resumes us (RUNNABLE +
     * a0=V2_OK set by the taker); the post-queue check then returns
     * instead of stranding us in a park no take will ever wake (takes
     * only wake their own sender, and ours was already consumed). */
    threads[cur].state = T_BLOCKED;
    threads[cur].wait_kind = V2_WK_SEND;
    if (v2_q_send(e, (unsigned long)cur, kb, ln) != V2_OK)
    {
        ipc_monitor_error(ep, IPC_ERROR_OVERFLOW);
        ipc_monitor_message_dropped(ep);
        threads[cur].state = T_RUNNABLE;
        threads[cur].wait_kind = V2_WK_NONE;
        threads[cur].regs[10] = (uint64_t)(long)V2_ERR_OVERFLOW;
        return;
    }
    /* Flow control: notify sender if queue exceeds threshold */
    if (e->send_len == V2_FLOW_CONTROL_THRESHOLD + 1)
    {
        /* Just crossed threshold - latch the return-only badge */
        threads[cur].notify |= V2_NOTIFY_FLOW;
        ipc_monitor_flow_control_trigger(ep);
    }
    ipc_monitor_queued_delivery();
    ipc_monitor_message_sent(ep);
    /* If the receiving thread is waiting for notifications (V2_WK_WAIT),
     * signal that an IPC message is pending so it wakes up and can call recv.
     * Disable interrupts during state transition to prevent race. */
    if (threads[ep].state == T_BLOCKED && threads[ep].wait_kind == V2_WK_WAIT)
    {
        asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Disable STIE+SEIE */
        threads[ep].notify |= V2_NOTIFY_MSG;                               /* pending-message badge */
        threads[ep].regs[10] = threads[ep].notify;
        threads[ep].notify = 0;
        threads[ep].state = T_RUNNABLE;
        threads[ep].wait_kind = V2_WK_NONE;
        asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Re-enable STIE+SEIE */
    }
    /* If the receiving thread is blocked on RECV, wake it to handle the message.
     * Disable interrupts during state transition to prevent race. */
    if (threads[ep].state == T_BLOCKED && threads[ep].wait_kind == V2_WK_RECV)
    {
        asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Disable STIE+SEIE */
        threads[ep].state = T_RUNNABLE;
        threads[ep].wait_kind = V2_WK_NONE;
        asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Re-enable STIE+SEIE */
    }
    if (threads[cur].state != T_BLOCKED || threads[cur].wait_kind != V2_WK_SEND)
        return;                       /* taken between queue and park; taker set a0=V2_OK */
    ipc_deadlock_wait_begin(cur, ep); /* Track wait-for relationship */
    klog("[ipc] send tcb=");
    klog_char('0' + cur);
    klog(" queued ep=");
    klog_dec(ep);
    klog(" len=");
    klog_dec(ln);
    klog_char('\n');
    int n = pick_next();
    if (n < 0)
        halt_no_runnable();
    enter_thread(n);
}

#endif /* SYSCALL_IPC_SEND_H */
