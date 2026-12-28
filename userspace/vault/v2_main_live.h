/*
 * v2_main_live.h - keys.sign live-traffic probe and drop comment.
 *
 * Verbatim split from vault v2_main.c; included only by v2_main.c
 * in the vault single-TU build. Not standalone: shares KEK table,
 * VMK state and RNG hooks defined in this TU.
 */
#ifndef V2_MAIN_LIVE_H
#define V2_MAIN_LIVE_H

        if ((unsigned long)buf[1] == KEYSSIGN_LIVE)
        { /* keys.sign:
           * live-traffic probe (S2 row), NOT an unwrap — print the
           * end-to-end marker, no state change, no handoff (handoff
           * runs only for VAULT_UNWRAP). Boot unlock uses rpc 7, so
           * this marker is honest. */
            u_puts("VAULT: live ok\n");
            continue;
        }

        /* VOL_FORMAT (rpc 9) and any other rpc: not ours in this task.
         * Task 4 cryptblk consumes format delivers and writes the header;
         * silent drop, no reply (no waiter on deliver paths). */

#endif /* V2_MAIN_LIVE_H */
