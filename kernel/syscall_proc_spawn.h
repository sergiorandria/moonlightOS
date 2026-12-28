/*
 * syscall_proc_spawn.h - SPAWN and LINUX_SPAWN INVOKE operations.
 *
 * Verbatim split from syscall_proc.c; included only by
 * syscall_proc.c inside the INVOKE switch. Not standalone: shares
 * thread table, capability state and loader helpers in this TU.
 */
#ifndef SYSCALL_PROC_SPAWN_H
#define SYSCALL_PROC_SPAWN_H

    case V2_INV_LINUX_SPAWN:
    case V2_INV_SPAWN: {
        /* SPAWN (a1=initrd index, a2/a3 reserved):
         * Create a new thread, allocate its VSpace, load an
         * initrd ELF into it.
         * a1 = initrd index (0 = mem_server.elf, see mkinitrd.sh)
         * a2/a3 are reserved and must be zero (unused).
         * Returns child tid in rc on success.
         * FAIL CLOSED: any validation error -> V2_ERR_INVALID. */
        const uint8_t *elf_data;
        uint32_t elf_size;
        uint64_t entry, brk = 0;
        if (initrd_lookup((uint32_t)a1, &elf_data, &elf_size) != 0)
        {
            rc = V2_ERR_INVALID;
            break;
        }
        if (!((a2 == 0 && a3 == 0) || v2_recv_range_ok((uintptr_t)a2, a3)))
        {
            rc = V2_ERR_INVALID;
            break;
        }
        /* Find a free thread slot (threads[] has NTHREADS entries;
         * V2_CAP_THREADS is the model's bound, not ours). */
        int child = -1;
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
         * clear them so the load starts fresh (fail closed). The
         * child inherits the spawner's qube: without this a slot
         * recycled by QDESTROY (label cleared to 0) silently lands
         * the new thread in the ambient qube — or keeps a stale
         * non-zero label — and the raw gate decides on the wrong
         * labels. Set before any failure break below. */
        qube_of[child] = qube_of[cur];
        /* Reclaim the previous life's frames first: dropping caps
         * without freeing leaks the pool into OVERFLOW over spawn
         * cycles. Snapshot-then-teardown (EXEC precedent): shared
         * frames are unmapped on this slot's side only, never
         * freed under a live sibling. v2_frames_of_tid() names the
         * tid's WHOLE footprint - mappings AND non-root caps - so a
         * frame a past life held only by a cap is reclaimed, not
         * dropped when the reference is wiped below (FORK/QCREATE
         * shape; the old vm-only loop leaked it). */
        {
            unsigned long reuse_frames[V2_VPN_SLOTS + V2_CAP_SLOTS];
            int reuse_n = v2_frames_of_tid(&caps, (unsigned long)child, reuse_frames,
                                           (int)(V2_VPN_SLOTS + V2_CAP_SLOTS));
            for (int i = 0; i < reuse_n; i++)
                frame_teardown_owned((unsigned long)child, reuse_frames[i]);
        }
        for (int s = 0; s < V2_CAP_SLOTS; s++)
            caps.caps[child][s].valid = 0;
        for (int i = 0; i < V2_VPN_SLOTS; i++)
            caps.vm[child][i].valid = 0;
        /* Build child's VSpace: copy current thread's page tables for kernel mappings,
         * allocate fresh l0_u for user mappings */
        unsigned long child_root = build_child_vspace((unsigned long)cur, (unsigned long)child);
        if (!child_root)
        {
            rc = V2_ERR_OVERFLOW;
            break;
        }
        threads[child].vspace_root_ppn = child_root;
        /* Fresh IPC/notify state: a reused slot must not inherit
         * the previous life's blocked sends or pending signals. */
        threads[child].ipc_ptr = 0;
        threads[child].ipc_cap = 0;
        threads[child].notify = 0;
        threads[child].wait_kind = V2_WK_NONE;
        /* A reused slot is a NATIVE thread until LINUX_SPAWN says otherwise:
         * a previous life that ran the Linux personality must not leave its
         * tag (or its break) behind for the next occupant. */
        threads[child].personality = 0;
        threads[child].sig_pending = 0;
        threads[child].sig_ignored = 0;
        threads[child].sig_stopped = 0;
        threads[child].grnd_pending = 0;
        threads[child].grnd_inflight = 0;
        threads[child].brk = 0;
        /* Fresh registers: no stale-word leak into the new image. */
        for (int r = 0; r < 32; r++)
            threads[child].regs[r] = 0;
        threads[child].state = T_RUNNABLE;

        /* Load ELF into child's VSpace. Where it goes is decided by the
         * image, not by the personality: a static PIE (ET_DYN) is slid to the
         * Linux image base, above the native frame window, and its own
         * relocations finish the job; anything else loads in place, which is
         * what both a native compartment (our linker script) and a pre-PIE
         * Linux ET_EXEC require. Sliding an ET_EXEC would move addresses its
         * code already contains - the plan refuses it - so a non-PIE Linux image
         * must keep loading at its link-time base. */
        uint64_t img_base = 0;
        if (op == V2_INV_LINUX_SPAWN && v2_elf_is_pie(elf_data, (size_t)elf_size))
            img_base = (uint64_t)LINUX_IMAGE_BASE;
        rc = v2_elf_load_at(elf_data, (size_t)elf_size, &caps, (unsigned long)child, img_base, &entry,
                            &brk);
        if (rc == V2_OK && entry != 0)
        {
            v2_pte_sync((unsigned long)child);
            threads[child].regs[2] = u_sp[child];
            threads[child].sepc = entry;
            /* The loader's break is the heap base a Linux program asks about
             * (brk(0)); native threads ignore it. */
            threads[child].brk = (unsigned long)brk;
            /* A Linux program is entered the way Linux enters one: sp points
             * at argc/argv/envp/auxv, not at an empty stack. The tag is not
             * set yet (it is applied after this switch, for the whole
             * function), so ask by op, not by personality. */
            if (op == V2_INV_LINUX_SPAWN &&
                !linux_abi_prepare_startup(child, elf_data, elf_size,
                                           (a1 < initrd_num_files) ? initrd_files[a1].name : "linux",
                                           img_base))
            {
                /* Without a Linux startup stack the program cannot reach
                 * main(), so report a failed spawn now instead of handing the
                 * caller a thread that dies on its first instruction. The
                 * pages the load installed stay with the slot and are
                 * reclaimed on reuse (same contract as a faulted thread). */
                threads[child].state = T_DEAD;
                rc = V2_ERR_OVERFLOW;
                break;
            }
            rc = child; /* return child tid */
        }
        else
        {
            threads[child].state = T_DEAD; /* cleanup on failure */
            if (rc == V2_OK)
                rc = V2_ERR_INVALID;
        }
        break;
    }

#endif /* SYSCALL_PROC_SPAWN_H */
