/*
 * ipc_deadlock_wait.h - wait-edge begin, end and tick handling.
 *
 * Verbatim split from ipc_deadlock.c; included only by
 * ipc_deadlock.c inside the IPC_DEADLOCK_ENABLED gate. Not
 * standalone: shares wait-for graph state in this TU.
 */
#ifndef IPC_DEADLOCK_WAIT_H
#define IPC_DEADLOCK_WAIT_H

/* ============================================================================
 * Wait-for Graph Management
 * ============================================================================ */
void ipc_deadlock_wait_begin(int waiter, int target) {
    if (waiter < 0 || waiter >= IPC_DEADLOCK_MAX_THREADS ||
        target < 0 || target >= IPC_DEADLOCK_MAX_THREADS) {
        return;
    }

    /* Find existing edge or allocate new one */
    for (int i = 0; i < state.edge_count; i++) {
        if (state.edges[i].waiter == waiter && state.edges[i].target == target) {
            /* Re-activate existing edge */
            state.edges[i].active = 1;
            state.edges[i].start = state.tick;
            return;
        }
    }

    /* Allocate new edge */
    if (state.edge_count < IPC_DEADLOCK_MAX_THREADS * IPC_DEADLOCK_MAX_THREADS) {
        state.edges[state.edge_count].waiter = waiter;
        state.edges[state.edge_count].target = target;
        state.edges[state.edge_count].start = state.tick;
        state.edges[state.edge_count].active = 1;
        state.edge_count++;
    }
}

void ipc_deadlock_wait_end(int waiter) {
    if (waiter < 0 || waiter >= IPC_DEADLOCK_MAX_THREADS) {
        return;
    }

    /* Deactivate all edges where this thread is the waiter */
    for (int i = 0; i < state.edge_count; i++) {
        if (state.edges[i].waiter == waiter) {
            state.edges[i].active = 0;
        }
    }
}

/* ============================================================================
 * Tick Counter
 * ============================================================================ */
void ipc_deadlock_tick(void) {
    state.tick++;
}

#endif /* IPC_DEADLOCK_WAIT_H */
