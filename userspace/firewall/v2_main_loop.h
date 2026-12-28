/*
 * v2_main_loop.h - service-loop receive, short-message guard and tag extraction.
 *
 * Verbatim split from firewall/v2_main.c; included only inside the firewall_main service loop. Not standalone: uses loop locals.
 */
#ifndef FIREWALL_LOOP_H
#define FIREWALL_LOOP_H

        uint64_t buf[4];
        unsigned long snd = 0;
        unsigned long sqb = 0;
        unsigned long ovf = 0;
        unsigned long tag;
        long n = u_recv(5, buf, 4, &snd, &sqb, &ovf);

        if (n < 1) {
            u_reply(snd, R_INVALID);
            continue;
        }
        tag = (unsigned long)buf[0];

#endif /* FIREWALL_LOOP_H */
