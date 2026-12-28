/*
 * syscall_proc_elf_map.h - ELF_MAP INVOKE operation.
 *
 * Verbatim split from syscall_proc.c; included only by
 * syscall_proc.c inside the INVOKE switch. Not standalone: shares
 * thread table, capability state and loader helpers in this TU.
 */
#ifndef SYSCALL_PROC_ELF_MAP_H
#define SYSCALL_PROC_ELF_MAP_H

    case V2_INV_ELF_MAP: {
        /* ELF_MAP (a1=initrd index, a2/a3 reserved):
         * Load an initrd ELF into the caller's VSpace.
         * a1 = initrd index (0 = mem_server.elf, see mkinitrd.sh)
         * a2/a3 are reserved and must be zero (unused).
         * Returns entry point in rc (a0 on return).
         * FAIL CLOSED: any validation error -> V2_ERR_INVALID. */
        const uint8_t *elf_data;
        uint32_t elf_size;
        uint64_t entry, brk = 0;
        if (!((a2 == 0 && a3 == 0) || v2_recv_range_ok((uintptr_t)a2, a3)))
        {
            rc = V2_ERR_INVALID;
            break;
        }
        if (initrd_lookup((uint32_t)a1, &elf_data, &elf_size) != 0)
        {
            rc = V2_ERR_INVALID;
            break;
        }
        rc = v2_elf_load(elf_data, (size_t)elf_size, &caps, (unsigned long)cur, &entry, &brk);
        if (rc == V2_OK)
        {
            v2_pte_sync((unsigned long)cur);
            /* K10: user VAs are >= 0x80000000, so an int cast sign-extends
             * the returned pointer into the non-canonical high half. */
            rc = (long)entry; /* return entry point as rc */
        }
        break;
    }

#endif /* SYSCALL_PROC_ELF_MAP_H */
