/*
 * ipc_deadlock_check.h - cycle-only and timeout-aware deadlock checks.
 *
 * Verbatim split from ipc_deadlock.c; included only by
 * ipc_deadlock.c inside the IPC_DEADLOCK_ENABLED gate. Not
 * standalone: shares wait-for graph state in this TU.
 */
#ifndef IPC_DEADLOCK_CHECK_H
#define IPC_DEADLOCK_CHECK_H

/* ============================================================================
 * Deadlock Check
 * ============================================================================ */
/* Cycle-only detection: the DFS half of ipc_deadlock_check, with no
 * long-wait timeout. sched_tick uses this so a legitimately slow but
 * acyclic wait is never broken (R2.5). */
int ipc_deadlock_check_cycle(void) {
    /* Check for circular wait (cycle detection) */
    for (int i = 0; i < IPC_DEADLOCK_MAX_THREADS; i++) {
        /* Reset visited array */
        for (int j = 0; j < IPC_DEADLOCK_MAX_THREADS; j++) {
            visited[j] = 0;
        }
        stack_depth = 0;

        /* Start DFS from each thread */
        if (dfs_cycle_detection(i, i)) {
            /* Cycle found */
            state.deadlock_detected = 1;
            state.cycle_length = stack_depth;
            for (int j = 0; j < stack_depth; j++) {
                state.deadlock_cycle[j] = recursion_stack[j];
            }
            return 1;
        }
    }

    return 0;
}

int ipc_deadlock_check(void) {
    /* Check for timeout deadlocks first */
    uint64_t current_tick = state.tick;

    for (int i = 0; i < state.edge_count; i++) {
        if (state.edges[i].active) {
            uint64_t wait_duration = current_tick - state.edges[i].start;
            if (wait_duration > IPC_DEADLOCK_TIMEOUT_TICKS) {
                /* Timeout detected - likely deadlock */
                state.deadlock_detected = 1;
                state.deadlock_cycle[0] = state.edges[i].waiter;
                state.deadlock_cycle[1] = state.edges[i].target;
                state.cycle_length = 2;
                return 1;
            }
        }
    }

    return ipc_deadlock_check_cycle();
}

#endif /* IPC_DEADLOCK_CHECK_H */
