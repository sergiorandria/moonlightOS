/*
 * syscall_qube_qcreate.h - QCREATE INVOKE operation.
 *
 * Verbatim split from syscall_qube.c; included only by
 * syscall_qube.c in the kernel single-TU build. Not standalone:
 * shares thread and qube state defined in this TU.
 */
#ifndef SYSCALL_QUBE_QCREATE_H
#define SYSCALL_QUBE_QCREATE_H

    case V2_INV_QCREATE: {
        /* QCREATE (a1=initrd index, a2/a3 reserved=0): new thread
         * in a fresh qube label. Mirrors SPAWN's slot setup, then
         * stamps the fresh label. FAIL CLOSED: any validation
         * error -> V2_ERR_INVALID/OVERFLOW with no partial state. */
        const uint8_t *elf_data;
        uint32_t elf_size;
        uint64_t entry = 0, brk = 0;
        int child = -1;
        unsigned char label;
        if (!(a2 == 0 && a3 == 0))
        {
            rc = V2_ERR_INVALID;
            break;
        }
        /* Take the next label the boot placement does not own (0 = catalog
         * full). Resolved before any state is touched: a refusal leaves the
         * child slot and qube_next untouched, so there is no partial spawn. */
        label = v2_qube_label_next((unsigned char)qube_next);
        if (label == 0)
        {
            rc = V2_ERR_OVERFLOW;
            break;
        }
        if (initrd_lookup((uint32_t)a1, &elf_data, &elf_size) != 0)
        {
            rc = V2_ERR_INVALID;
            break;
        }
        for (int t = 0; t < NTHREADS; t++)
        { /* bound: NTHREADS */
            /* deferred-C: T_DEAD is distinct; state alone frees the slot */
            if (threads[t].state == T_DEAD)
            {
                child = t;
                break;
            }
        }
        if (child < 0)
        {
            rc = V2_ERR_OVERFLOW;
            break;
        }
        /* A reused slot may hold a previous life's caps/mappings:
         * reclaim frames first (same leak SPAWN-reuse had), then
         * clear so the load starts fresh (fail closed). Shared
         * frames are spared by teardown_owned. */
        {
            unsigned long qc_frames[V2_VPN_SLOTS + V2_CAP_SLOTS];
            int qc_n = 0;
            for (int i = 0; i < V2_VPN_SLOTS; i++)
            {
                if (caps.vm[child][i].valid)
                    qc_frames[qc_n++] = caps.vm[child][i].frame;
            }
            for (int s = 0; s < V2_CAP_SLOTS; s++)
            {
                if (caps.caps[child][s].valid && !caps.caps[child][s].root)
                    qc_frames[qc_n++] = caps.caps[child][s].obj;
            }
            for (int i = 0; i < qc_n; i++)
                frame_teardown_owned((unsigned long)child, qc_frames[i]);
        }
        for (int s = 0; s < V2_CAP_SLOTS; s++) /* bound: V2_CAP_SLOTS */
            caps.caps[child][s].valid = 0;
        for (int i = 0; i < V2_VPN_SLOTS; i++) /* bound: V2_VPN_SLOTS */
            caps.vm[child][i].valid = 0;
        {
            unsigned long child_root = build_child_vspace((unsigned long)cur, (unsigned long)child);
            if (!child_root)
            {
                rc = V2_ERR_OVERFLOW;
                break;
            }
            threads[child].vspace_root_ppn = child_root;
        }
        /* Fresh IPC/notify state: a reused slot must not inherit
         * the previous life's blocked sends or pending signals. */
        threads[child].ipc_ptr = 0;
        threads[child].ipc_cap = 0;
        threads[child].notify = 0;
        threads[child].wait_kind = V2_WK_NONE;
        /* Fresh registers: no stale-word leak into the new image. */
        for (int r = 0; r < 32; r++) /* bound: 32 */
            threads[child].regs[r] = 0;
        rc = v2_elf_load(elf_data, (size_t)elf_size, &caps, (unsigned long)child, &entry, &brk);
        if (rc == V2_OK && entry != 0)
        {
            threads[child].state = T_RUNNABLE;
            v2_pte_sync((unsigned long)child);
            threads[child].regs[2] = u_sp[child];
            threads[child].sepc = entry;
            qube_of[child] = (uint8_t)label;
            qube_next = (unsigned long)label + 1;
            kputs("QUB: qube");
            kputdec((unsigned long)qube_of[child]);
            kputs(" up\n");
            rc = V2_OK;
        }
        else
        {
            threads[child].state = T_DEAD; /* cleanup on failure */
            if (rc == V2_OK)
                rc = V2_ERR_INVALID;
        }
        break;
    }

#endif /* SYSCALL_QUBE_QCREATE_H */
