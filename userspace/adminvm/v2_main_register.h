/*
 * v2_main_register.h - broker HELLO registration and live-client wake.
 *
 * Verbatim split from adminvm/v2_main.c; included only inside adminvm_main in v2_main.c. Not standalone: uses adminvm_main locals.
 */
#ifndef ADMINVM_REGISTER_H
#define ADMINVM_REGISTER_H

    uint64_t hello[1];

    u_puts("ADMIN: up\n");

    /* Register with the broker, then wake the live client. SEND pairs
     * with the broker's EP3 RECV (queues + blocks otherwise); the
     * broker's [R_OK] reply needs THIS RECV — without it the reply
     * SEND wedges the broker while we WAIT below. On [0] the broker
     * is live, so notify the live client (thread 0, ADMIN_LIVE_BIT 2
     * — distinct from thread B's bit-1 ping notify, already consumed
     * by A's first WAIT); else fall into WAIT without notifying and
     * the gate fails on the missing markers. */
    hello[0] = T_HELLO;
    if (u_send(3, hello, 1) == 0) {
        uint64_t rep[4];
        unsigned long s = 0, q = 0, o = 0;
        if (u_recv(4, rep, 4, &s, &q, &o) >= 1 && rep[0] == 0)
            u_notify(LIVE_CLIENT_TID, ADMIN_LIVE_BIT);
    }

#endif /* ADMINVM_REGISTER_H */
