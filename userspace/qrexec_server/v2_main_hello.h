/*
 * v2_main_hello.h - AdminVM registration handler.
 *
 * Verbatim split from qrexec_server/v2_main.c; included only inside the qrexec_main service loop. Not standalone: uses loop locals.
 */
#ifndef QREXEC_HELLO_H
#define QREXEC_HELLO_H

        if (buf[0] == (uint64_t)T_HELLO) {
            /* AdminVM registration: kernel-stamped sender tid is the
             * notify target for future asks. */
            admin_tid = snd;
            admin_known = 1;
            u_puts("QREXEC: admin registered\n");
            u_reply(snd, R_OK);
            continue;
        }

#endif /* QREXEC_HELLO_H */
