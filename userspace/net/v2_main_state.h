/*
 * v2_main_state.h - parked datagram, pending send and reply-frame state initialization.
 *
 * Verbatim split from net/v2_main.c; included only inside net_main in v2_main.c. Not standalone: uses net_main locals.
 */
#ifndef NET_V2_MAIN_STATE_H
#define NET_V2_MAIN_STATE_H

    park_valid = 0;
    park_ip = 0;
    park_dport = 0;
    park_sport = 0;
    park_len = 0;
    park_t0 = 0;
    pend_valid = 0;
    pend_snd = 0;
    pend_sock = 0;
    pend_ip = 0;
    pend_port = 0;
    pend_t0 = 0;
    reply_slot = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    /* PT_ALLOC failure (~impossible: pool-sized): TRYRECV hits answer
     * S_ERR below; the server otherwise runs. The reply frame is never
     * persistently mapped (transient scratch MAP per hit) and never
     * revoked; grants copy the cap, the frame itself persists. */

#endif /* NET_V2_MAIN_STATE_H */
