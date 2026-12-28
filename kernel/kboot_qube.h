/*
 * kboot_qube.h - boot qube placement, QX grants and services-up marker.
 *
 * Verbatim split from kboot.c; included only inside kboot in kboot.c.
 */
#ifndef KBOOT_QUBE_H
#define KBOOT_QUBE_H

    /* Qube assignments (R1.9 / S10): the vault<->cryptblk seed handoff checks
     * the peer's qube (cryptblk requires the reply's sqb == 6; vault's RANDOM
     * arm requires the request's req_qb == 7), so those two services sit in the
     * qubes their own protocol requires. Every other service stays in qube 0.
     * The placement itself lives in kernel/services.h (V2_BOOT_ISOLATED): one
     * list feeds this loop and the topology test that cross-checks the qrexec
     * broker, so the two cannot drift. qube_next stays 1: boot consumes no
     * QCREATE label. */
#define V2_PLACE_QUBE(tid, q) qube_of[tid] = (q);
    V2_BOOT_ISOLATED(V2_PLACE_QUBE)
#undef V2_PLACE_QUBE
    qube_next = 1;   /* Next available qube for future isolation */
    /* QX grants (see qube_grant_qx): the IPC raw gate denies a cross-qube
     * delivery unless the sender holds QX, so the prober and both ends of the
     * vault<->cryptblk rendezvous are granted QX at boot. */
    qube_grant_qx(1);
    qube_grant_qx(8);
    qube_grant_qx(9);
    /* Packet-plane senders: qrexec delivers cross-qube, AdminVM decides
     * back, firewall forwards to net, net (qube 0) replies to firewall/
     * clients. Shell (1) already holds QX for its cross-qube sends. */
    qube_grant_qx(T_QREXEC);
    qube_grant_qx(T_ADMIN);
    qube_grant_qx(T_FIREWALL);
    qube_grant_qx(T_NET);

    /* Honest boot marker: the gate asserts this exact whole line. If any
     * spawn above failed, print a clearly-not-passing alternative so the
     * assertion fails instead of matching an unconditional success claim. */
    if (services_up)
        kputs("Services: mem+console+tty+qrexec+admin+fw+vault+cryptblk+gui+net up\n");
    else
        kputs("Services: INCOMPLETE\n");

#endif /* KBOOT_QUBE_H */
