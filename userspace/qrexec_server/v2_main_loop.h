/*
 * v2_main_loop.h - service-loop receive and short-message guard.
 *
 * Verbatim split from qrexec_server/v2_main.c; included only inside the qrexec_main service loop. Not standalone: uses loop locals.
 */
#ifndef QREXEC_LOOP_H
#define QREXEC_LOOP_H

        uint64_t buf[4];
        unsigned long snd = 0;
        unsigned long sqb = 0;
        unsigned long ovf = 0;
        long n = u_recv(T_QREXEC, buf, 4, &snd, &sqb, &ovf);

        if (n < 1) {
            u_reply(snd, R_DENY);
            continue;
        }

#endif /* QREXEC_LOOP_H */
