/*
 * user_defs.h - syscall, liveness and invoke operation constants.
 *
 * Verbatim split from user.c; included only by user.c as the single
 * kernel translation unit. Not standalone: shares file-scope
 * helpers and stack symbols defined earlier in the TU.
 */
#ifndef USER_DEFS_H
#define USER_DEFS_H

#define V2_YIELD 0
#define V2_PUTC 1
#define V2_PARK 2
#define V2_SEND 3
#define V2_RECV 4
#define V2_NOTIFY 5
#define V2_INVOKE 7

/* Liveness probe (mirrors services/ipc_protocol.h: the kernel cannot include
 * the userspace header). */
#define MSG_PING 0xF002
#define MSG_PONG 0xF003
#define RESP_ERR -1

/* V2_INVOKE sub-operations (must match kernel kboot.c) */
#define V2_INV_PT_ALLOC 6
#define V2_INV_ELF_CHECK 7
#define V2_INV_ELF_MAP 8
#define V2_INV_SPAWN 9
#define V2_INV_FORK 10
#define V2_INV_EXEC 11
#define V2_INV_WRITE 12
#define V2_INV_READ 13

#define V2_INV_MAP 3
#define V2_INV_UNMAP 4
#define V2_INV_REVOKE 5
#define V2_INV_PT_FREE 19

#endif /* USER_DEFS_H */
