/*
 * ipc_deadlock_state.h - wait-for graph storage.
 *
 * Verbatim split from ipc_deadlock.c; included only by
 * ipc_deadlock.c inside the IPC_DEADLOCK_ENABLED gate. Not
 * standalone: shares wait-for graph state in this TU.
 */
#ifndef IPC_DEADLOCK_STATE_H
#define IPC_DEADLOCK_STATE_H

static ipc_deadlock_state_t state;

#endif /* IPC_DEADLOCK_STATE_H */
