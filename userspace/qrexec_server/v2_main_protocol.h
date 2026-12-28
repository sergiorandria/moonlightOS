/*
 * v2_main_protocol.h - addressed-EP tags, replies and routing notes.
 *
 * Verbatim split from qrexec_server/v2_main.c; included only by v2_main.c in the qrexec single-TU build.
 */
#ifndef QREXEC_PROTOCOL_H
#define QREXEC_PROTOCOL_H

#define T_CALL 1
#define T_DECIDE 2
#define T_ASK 3
#define T_HELLO 4
#define T_DELIVER 5

/* Routing (services/topology.h): ml_rpc_qube_of(rpc) names the qube that must
 * receive the call, ml_svc_tid(qube) names its owning tid (= its EP). They
 * return 0 for "no route" / "no service", and 0 is never a service tid, so
 * both failures share one guard and are audited as a deny. Written in catalog
 * names, so a renumbered tid or qube cannot leave this file stale. */

#define R_OK 0L
#define R_PENDING 1L
#define R_DENY (-1L)

#endif /* QREXEC_PROTOCOL_H */
