/*
 * v2_main_protocol.h - local syscall numbers, broker tags and live-client wiring.
 *
 * Verbatim split from adminvm/v2_main.c; included only by v2_main.c in the adminvm single-TU build.
 */
#ifndef ADMINVM_PROTOCOL_H
#define ADMINVM_PROTOCOL_H

#define V2_PUTC 1
#define V2_PARK 2
#define V2_SEND 3
#define V2_RECV 4
#define V2_NOTIFY 5
#define V2_WAIT 6

#define T_DECIDE 2
#define T_ASK 3
#define T_HELLO 4
#define T_VERDICT 12 /* shell -> adminvm operator verdict [12, idx, approve, hash] */

#endif /* ADMINVM_PROTOCOL_H */
