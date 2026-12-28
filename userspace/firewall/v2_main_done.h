/*
 * v2_main_done.h - net completion audit handler.
 *
 * Verbatim split from firewall/v2_main.c; included only inside the firewall_main service loop. Not standalone: uses loop locals.
 */
#ifndef FIREWALL_DONE_H
#define FIREWALL_DONE_H

        if (tag == (unsigned long)T_DONE) {
            /* Net completion: net is never waiting (its SEND completed
             * at our RECV), so no reply is sent. Closes the audit trail. */
            if (sqb == (unsigned long)QUBE_NET)
                u_puts("FW: done\n");
            continue;
        }

#endif /* FIREWALL_DONE_H */
