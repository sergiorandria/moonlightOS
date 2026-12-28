/*
 * v2_main_call.h - DENY-direct T_CALL handler.
 *
 * Verbatim split from vault v2_main.c; included only by v2_main.c
 * in the vault single-TU build. Not standalone: shares KEK table,
 * VMK state and RNG hooks defined in this TU.
 */
#ifndef V2_MAIN_CALL_H
#define V2_MAIN_CALL_H

        if (tag == (unsigned long)T_CALL)
        {
            /* DENY-direct (firewall precedent, cited above): direct
             * calls never carry approval. No T_CALL form is honored. */
            u_puts("VAULT: deny\n");
            u_reply(snd, R_INVALID);
            continue;
        }

#endif /* V2_MAIN_CALL_H */
