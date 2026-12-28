/*
 * dev_wire_discover.h - owner discovery order, alias guard and virtio leaf installation.
 *
 * Verbatim split from dev_wire.c; included only inside vm_wire_device_leaves in dev_wire.c.
 */
#ifndef DEV_WIRE_DISCOVER_H
#define DEV_WIRE_DISCOVER_H

    /* Discovery order matches the window catalog: net, blk, rng, kbd, mouse. */
    idx[0] = dev_transport_idx("net");
    idx[1] = dev_transport_idx("blk");
    idx[2] = dev_transport_idx("rng");
    idx[3] = dev_transport_idx("kbd");
    idx[4] = dev_transport_idx("mouse");
    /* Boot evidence (ungated): the discovered transport index per owner. */
    kputs("DEVMMIO: idx net=");
    kputdec(idx[0]);
    kputs(" blk=");
    kputdec(idx[1]);
    kputs(" rng=");
    kputdec(idx[2]);
    kputs(" kbd=");
    kputdec(idx[3]);
    kputs(" mouse=");
    kputdec(idx[4]);
    kputs("\n");
    /* R1.2 invariant, fail closed: the five owners' discovered indices must
     * be pairwise distinct (equal indices would map one device page into two
     * owners). On violation map zero pages everywhere so neither owner can
     * touch the device, and print the marker the gate pins ABSENT. */
    distinct = dev_leaf_indices_distinct(idx, DEV_LEAF_WINDOWS_MAX);
    if (distinct)
        kputs("DEVMMIO: owner pages distinct\n");
    else
    {
        kputs("DEVMMIO: owner pages ALIAS\n");
        for (int i = 0; i < DEV_LEAF_WINDOWS_MAX; i++) /* bound: 5 */
            idx[i] = (unsigned)DEV_LEAF_ABSENT;
    }
    leaf_pa_n = 0; /* R1.4: rebuild the (owner, vpn1) -> PA table below */
    dev_leaf_install(l0_netmmio, idx[0], T_NET, 5u);
    dev_leaf_install(l0_blkmmio, idx[1], T_CRYPTBLK, 6u);
    dev_leaf_install(l0_rngmmio, idx[2], T_VAULT, 5u);
    dev_leaf_install(l0_kbdmmio, idx[3], T_GUI, 9u);
    dev_leaf_install(l0_mousemmio, idx[4], T_GUI, 10u);

#endif /* DEV_WIRE_DISCOVER_H */
