/*
 * syscall_proc_exec.h - EXEC INVOKE operation.
 *
 * Verbatim split from syscall_proc.c; included only by
 * syscall_proc.c inside the INVOKE switch. Not standalone: shares
 * thread table, capability state and loader helpers in this TU.
 */
#ifndef SYSCALL_PROC_EXEC_H
#define SYSCALL_PROC_EXEC_H

    case V2_INV_EXEC: {
        /* EXEC (a1=initrd index, a2/a3 reserved):
         * Replace current thread's image: unmap all user mappings, free frames,
         * clear user caps, load a new initrd ELF.
         * a1 = initrd index (0 = mem_server.elf, see mkinitrd.sh)
         * a2/a3 are reserved and must be zero (unused).
         * Returns 0 on success.
         * FAIL CLOSED: any validation error -> V2_ERR_INVALID. */
        const uint8_t *elf_data;
        uint32_t elf_size;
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
        /* Tear down all user mappings and reclaim their frames.
         * Snapshot first (teardown mutates later aliasing slots).
         * Shared-with-sibling frames (COW fork child) are unmapped
         * on our side only and NOT freed — a system-wide release
         * here would destroy the sibling's live mappings. */
        unsigned long exec_frames[V2_VPN_SLOTS];
        int exec_nframes = 0;
        for (int i = 0; i < V2_VPN_SLOTS; i++)
        {
            if (caps.vm[cur][i].valid)
                exec_frames[exec_nframes++] = caps.vm[cur][i].frame;
        }
        for (int i = 0; i < exec_nframes; i++)
            frame_teardown_owned((unsigned long)cur, exec_frames[i]);
        v2_sfence_all();
        /* Clear user caps (slots 0..V2_CAP_SLOTS-1, keep root caps) */
        for (int s = 0; s < V2_CAP_SLOTS; s++)
        {
            if (!caps.caps[cur][s].root)
                caps.caps[cur][s].valid = 0;
        }
        /* Load new ELF into current VSpace */
        {
            uint64_t entry = 0, brk = 0;
            rc = v2_elf_load(elf_data, (size_t)elf_size, &caps, (unsigned long)cur, &entry, &brk);
            if (rc == V2_OK && entry != 0)
            {
                v2_pte_sync((unsigned long)cur);
                threads[cur].regs[2] = u_sp[cur];
                threads[cur].sepc = entry;
                /* Reset registers to clean state */
                for (int r = 0; r < 32; r++)
                    threads[cur].regs[r] = 0;
                threads[cur].regs[2] = u_sp[cur];
                rc = 0; /* return 0 on success */
            }
            else if (rc == V2_OK)
            {
                rc = V2_ERR_INVALID;
            }
        }
        break;
    }

#endif /* SYSCALL_PROC_EXEC_H */
