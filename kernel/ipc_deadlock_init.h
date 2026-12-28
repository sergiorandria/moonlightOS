/*
 * ipc_deadlock_init.h - graph initialization.
 *
 * Verbatim split from ipc_deadlock.c; included only by
 * ipc_deadlock.c inside the IPC_DEADLOCK_ENABLED gate. Not
 * standalone: shares wait-for graph state in this TU.
 */
#ifndef IPC_DEADLOCK_INIT_H
#define IPC_DEADLOCK_INIT_H

/* ============================================================================
 * Initialization
 * ============================================================================ */
void ipc_deadlock_init(void) {
    for (int i = 0; i < IPC_DEADLOCK_MAX_THREADS * IPC_DEADLOCK_MAX_THREADS; i++) {
        state.edges[i].waiter = -1;
        state.edges[i].target = -1;
        state.edges[i].start = 0;
        state.edges[i].active = 0;
    }
    state.edge_count = 0;
    state.tick = 0;
    state.deadlock_detected = 0;
    state.cycle_length = 0;
    for (int i = 0; i < IPC_DEADLOCK_MAX_THREADS; i++) {
        state.deadlock_cycle[i] = -1;
    }
}

#endif /* IPC_DEADLOCK_INIT_H */
