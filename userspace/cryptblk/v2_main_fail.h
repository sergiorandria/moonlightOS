/*
 * v2_main_fail.h - fail-closed demo abort helper.
 *
 * Verbatim split from cryptblk/v2_main.c; included only by v2_main.c in the cryptblk single-TU build.
 */
#ifndef CRYPTBLK_MAIN_FAIL_H
#define CRYPTBLK_MAIN_FAIL_H

/* Fail-closed demo abort: report, deny crypto data ops, and fall through to
 * the service loop. Every demo failure jumps to the `demo_fail` label, which
 * wipes the seed and calls this. Parking here used to wedge the boot liveness
 * probe (the shell waits for every service's pong before it prints its
 * prompt), so one transient block-I/O error took the whole appliance UI down
 * with it. The service still answers MSG_PING and refuses crypto ops
 * (vmk_valid = 0), while the smoke gate fails on the missing demo markers and
 * on this line. */
static void cr_demo_fail(crypt_state_t *st)
{
    u_puts("CRYPT: demo fail\n");
    if (st)
    {
        crypt_wipe(st->vmk, sizeof(st->vmk));
        st->vmk_valid = 0;
        st->hdr_valid = 0;
    }
}

#endif /* CRYPTBLK_MAIN_FAIL_H */
