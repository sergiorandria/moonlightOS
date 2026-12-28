/*
 * syscall_proc_elf_check.h - ELF_CHECK INVOKE operation.
 *
 * Verbatim split from syscall_proc.c; included only by
 * syscall_proc.c inside the INVOKE switch. Not standalone: shares
 * thread table, capability state and loader helpers in this TU.
 */
#ifndef SYSCALL_PROC_ELF_CHECK_H
#define SYSCALL_PROC_ELF_CHECK_H

    case V2_INV_ELF_CHECK:
        /* R1.8/K4: the phdr array is C-ABI data in the caller's VSpace, so
         * validate the pointer/count before v2_elf_ok() dereferences it
         * (otherwise ph[i] is an unbounded S-mode read). */
        if (!v2_elf_check_args((uintptr_t)a2, (unsigned long)a3))
        {
            rc = V2_ERR_INVALID;
            break;
        }
        rc = v2_elf_ok((int)a1, (const v2_phdr_t *)a2, a3) ? V2_OK : V2_ERR_INVALID;
        break;

#endif /* SYSCALL_PROC_ELF_CHECK_H */
