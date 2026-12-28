/*
 * ipc_deadlock_dfs.h - DFS cycle search state and walker.
 *
 * Verbatim split from ipc_deadlock.c; included only by
 * ipc_deadlock.c inside the IPC_DEADLOCK_ENABLED gate. Not
 * standalone: shares wait-for graph state in this TU.
 */
#ifndef IPC_DEADLOCK_DFS_H
#define IPC_DEADLOCK_DFS_H

/* ============================================================================
 * Cycle Detection (DFS-based)
 * ============================================================================ */
static int visited[IPC_DEADLOCK_MAX_THREADS];
static int recursion_stack[IPC_DEADLOCK_MAX_THREADS];
static int stack_depth;

static int dfs_cycle_detection(int node, int start_node) {
    if (visited[node]) {
        if (node == start_node) {
            /* Found cycle back to start */
            return 1;
        }
        return 0;
    }

    visited[node] = 1;
    recursion_stack[stack_depth++] = node;

    /* Find all edges from this node */
    for (int i = 0; i < state.edge_count; i++) {
        if (state.edges[i].active && state.edges[i].waiter == node) {
            int target = state.edges[i].target;
            if (dfs_cycle_detection(target, start_node)) {
                return 1;
            }
        }
    }

    stack_depth--;
    return 0;
}

#endif /* IPC_DEADLOCK_DFS_H */
