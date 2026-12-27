/*
 * syscall_ipc_recv.h - RECV: queued delivery, gating and park race.
 *
 * Verbatim split from syscall_ipc.c; included only by syscall_ipc.c as
 * the single kernel translation unit. Not standalone: shares thread
 * table, endpoint and scheduler helpers defined in other kernel TUs.
 */
#ifndef SYSCALL_IPC_RECV_H
#define SYSCALL_IPC_RECV_H

void sys_recv(void)
{
    /* RECV (mirrors V2_C c_recv): validate -> deliver oldest
     * queued send (resume sender, stamp sender id, flag
     * truncation) or park (ptr, cap) + block. */
    unsigned long ep = (unsigned long)threads[cur].regs[10];
    uintptr_t up = (uintptr_t)threads[cur].regs[11];
    unsigned long cap = (unsigned long)threads[cur].regs[12];
    v2_slot_t slot;
    threads[cur].sepc += 4;
    ipc_monitor_syscall(IPC_SYSCALL_RECV);
    if (!v2_ep_ok(ep) || !v2_recv_range_ok(up, cap))
    {
        ipc_monitor_error(ep, IPC_ERROR_INVALID_EP);
        threads[cur].regs[10] = (uint64_t)(long)V2_ERR_INVALID;
        return;
    }
    if (ep != (unsigned long)cur)
    {
        ipc_monitor_error(ep, IPC_ERROR_INVALID_EP);
        threads[cur].regs[10] = (uint64_t)(long)V2_ERR_INVALID;
        return;
    }
    v2_ep_t *e = &eps[ep];
    ipc_monitor_queue_depth(ep, e->send_len);
    /* Raw gate (peek before dequeue: fail-closed, no state lost on
     * reject). Queued sends gate at delivery: the destination is
     * unknown at send time, so the sender's qube is derived here
     * via qube_of[slot.sender] (v2_slot_t stays as-is).
     * R2.3: dequeue denied messages so the endpoint recovers. */
    if (e->send_len > 0)
    {
        unsigned long psrc = e->sendq[e->send_head].sender;
        if (psrc >= (unsigned long)NTHREADS || !qube_gate(psrc, (unsigned long)cur))
        {
            /* Drop the denied message so the queue doesn't fill */
            v2_slot_t denied;
            v2_q_take_send(e, &denied);
            threads[cur].regs[10] = (uint64_t)(long)V2_ERR_INVALID;
            kputs("QUB: xread denied\n");
            return;
        }
    }
    /* Take/park loop with race-closed park. The take above runs with IRQs
     * on (its copy can fault), so a sender may queue+wake us between the
     * empty check and the park below; parking anyway would strand a waiter
     * entry no handoff ever consumes (stale recvq entries accumulate and
     * later takes misdeliver to threads that are not waiting). The masked
     * re-check closes it: no preemption on UP while STIE+SEIE are masked
     * (SIE_MASK_STIE_SEIE in platform.h via kinternal.h). */
    for (;;) /* bound: exits on take-success or park; wakes re-enter via scheduler */
    {
        if (v2_q_take_send(e, &slot) == V2_OK)
        {
            unsigned long nw = slot.len < cap ? slot.len : cap;
            unsigned long ovf = slot.len > cap ? 1 : 0;
            unsigned long sq = (slot.sender < (unsigned long)NTHREADS) ? (unsigned long)qube_of[slot.sender] : 0;
            u_copy_out(up, slot.words, nw);
            threads[cur].regs[10] = (uint64_t)nw;
            threads[cur].regs[11] = (uint64_t)slot.sender;
            threads[cur].regs[12] = (uint64_t)sq;
            threads[cur].regs[13] = (uint64_t)ovf;

            if (ovf)
            {
                ipc_monitor_error(ep, IPC_ERROR_TRUNCATION);
            }

            /* Flow control: latch the return-only badge on the sender if
             * the queue dropped below the threshold. */
            if (e->send_len == V2_FLOW_CONTROL_THRESHOLD - 1 && slot.sender < (unsigned long)NTHREADS)
            {
                threads[slot.sender].notify |= V2_NOTIFY_FLOW;
                ipc_monitor_flow_control_clear(ep);
            }

            ipc_monitor_message_received(ep);

            if (slot.sender < (unsigned long)NTHREADS)
            {
                /* Resume the sender ONLY if it is actually SEND-blocked on
                 * this rendezvous. An unconditional resume would spuriously
                 * wake (and clobber regs of) a sender that is RUNNABLE or
                 * RECV-parked on a later exchange; the woken thread then
                 * re-parks, stranding a phantom waiter that later takes
                 * misdeliver into (message loss + regs clobber). */
                asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Disable STIE+SEIE */
                if (threads[slot.sender].state == T_BLOCKED && threads[slot.sender].wait_kind == V2_WK_SEND)
                {
                    threads[slot.sender].state = T_RUNNABLE;
                    threads[slot.sender].wait_kind = V2_WK_NONE;
                    ipc_deadlock_wait_end(slot.sender); /* Clear wait-for relationship */
                    threads[slot.sender].regs[10] = (uint64_t)V2_OK;
                }
                asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* Re-enable STIE+SEIE */
            }
            klog("[ipc] recv tcb=");
            klog_char('0' + cur);
            klog(" from=");
            klog_char('0' + (char)slot.sender);
            klog(" len=");
            klog_dec((unsigned long)nw);
            klog(" ovf=");
            klog_char(ovf ? '1' : '0');
            klog_char('\n');
            return;
        }
        /* Park-race discipline: re-check depth with STIE+SEIE masked. */
        asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory");
        if (e->send_len > 0)
        {
            /* Queued between our take and now: retake (unmasked) instead
             * of parking over a pending message. */
            asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory");
            continue;
        }
        threads[cur].ipc_ptr = up;
        threads[cur].ipc_cap = cap;
        threads[cur].state = T_BLOCKED;
        threads[cur].wait_kind = V2_WK_RECV;
        if (v2_q_wait(e, (unsigned long)cur) != V2_OK)
        {
            /* Practically unreachable at NTHREADS=11 (recvq would
             * need 11 waiters on one ep); fail closed rather than
             * lose the waiter. */
            asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory");
            ipc_monitor_error(ep, IPC_ERROR_OVERFLOW);
            threads[cur].state = T_RUNNABLE;
            threads[cur].wait_kind = V2_WK_NONE;
            threads[cur].regs[10] = (uint64_t)(long)V2_ERR_OVERFLOW;
            return;
        }
        break;
    }
    asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* re-enable before schedule */
    ipc_monitor_waiter_queued(ep);
    klog("[ipc] recv tcb=");
    klog_char('0' + cur);
    klog(" blocked ep=");
    klog_dec(ep);
    klog_char('\n');
    int n = pick_next();
    if (n < 0)
        halt_no_runnable();
    enter_thread(n);
}

#endif /* SYSCALL_IPC_RECV_H */
