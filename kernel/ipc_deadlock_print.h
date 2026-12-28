/*
 * ipc_deadlock_print.h - deadlock report printing.
 *
 * Verbatim split from ipc_deadlock.c; included only by
 * ipc_deadlock.c inside the IPC_DEADLOCK_ENABLED gate. Not
 * standalone: shares wait-for graph state in this TU.
 */
#ifndef IPC_DEADLOCK_PRINT_H
#define IPC_DEADLOCK_PRINT_H

/* ============================================================================
 * Print Deadlock Report
 * ============================================================================ */
void ipc_deadlock_print_report(void) {
    kputs("\n=== DEADLOCK DETECTED ===\n");

    if (state.deadlock_detected) {
        kputs("Deadlock cycle: ");
        for (int i = 0; i < state.cycle_length; i++) {
            kputdec((unsigned long)state.deadlock_cycle[i]);
            if (i < state.cycle_length - 1) {
                kputs(" -> ");
            }
        }
        kputs(" -> ");
        kputdec((unsigned long)state.deadlock_cycle[0]);
        kputs("\n");

        kputs("Active wait-for edges:\n");
        for (int i = 0; i < state.edge_count; i++) {
            if (state.edges[i].active) {
                kputs("  Thread ");
                kputdec((unsigned long)state.edges[i].waiter);
                kputs(" waits for thread ");
                kputdec((unsigned long)state.edges[i].target);
                kputs(" (duration: ");
                kputdec(state.tick - state.edges[i].start);
                kputs(" ticks)\n");
            }
        }
    } else {
        kputs("No deadlock detected\n");
    }

    kputs("=== END DEADLOCK REPORT ===\n");
}

#endif /* IPC_DEADLOCK_PRINT_H */
