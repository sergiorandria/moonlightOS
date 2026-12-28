/*
 * ipc_deadlock_break.h - cycle reporting, clearing and breaking.
 *
 * Verbatim split from ipc_deadlock.c; included only by
 * ipc_deadlock.c inside the IPC_DEADLOCK_ENABLED gate. Not
 * standalone: shares wait-for graph state in this TU.
 */
#ifndef IPC_DEADLOCK_BREAK_H
#define IPC_DEADLOCK_BREAK_H

/* ============================================================================
 * Cycle Information
 * ============================================================================ */
int ipc_deadlock_get_cycle(int *cycle, int *length) {
    if (!state.deadlock_detected) {
        return 0;
    }

    if (cycle && length) {
        for (int i = 0; i < state.cycle_length; i++) {
            cycle[i] = state.deadlock_cycle[i];
        }
        *length = state.cycle_length;
    }

    return 1;
}

/* ============================================================================
 * Clear Deadlock State
 * ============================================================================ */
void ipc_deadlock_clear(void) {
    state.deadlock_detected = 0;
    state.cycle_length = 0;
    for (int i = 0; i < IPC_DEADLOCK_MAX_THREADS; i++) {
        state.deadlock_cycle[i] = -1;
    }
}

/* Break one cycle: release the first member whose newest queued send can be
 * withdrawn. Withdrawing the message keeps the peer's queue consistent (the
 * caller sees V2_ERR_DEADLOCK, not a phantom success), and ending the wait
 * edge lets the peer proceed when the released thread later receives. */
int ipc_deadlock_break(const ipc_deadlock_ops_t *ops) {
    int cycle[IPC_DEADLOCK_MAX_THREADS];
    int length = 0;
    int i, j;

    if (!ops || !ipc_deadlock_get_cycle(cycle, &length) || length <= 0)
        return 0;

    for (i = 0; i < length; i++) {
        int victim = cycle[i];
        int ep = -1;
        for (j = 0; j < state.edge_count; j++) {
            if (state.edges[j].active && state.edges[j].waiter == victim) {
                ep = state.edges[j].target;
                break;
            }
        }
        if (ep < 0 || !ops->drop_send)
            continue;
        if (!ops->drop_send(ep, victim))
            continue;
        ipc_deadlock_wait_end(victim);
        if (ops->wake)
            ops->wake(victim, V2_ERR_DEADLOCK);
        ipc_deadlock_clear();
        return 1;
    }

    /* A reported cycle with no withdrawable message is stale (the send was
     * taken or the waiter died): clear it so it cannot wedge detection. */
    ipc_deadlock_clear();
    return 0;
}

#endif /* IPC_DEADLOCK_BREAK_H */
