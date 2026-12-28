/*
 * syscall_mem_read.h - READ INVOKE operation.
 *
 * Verbatim split from syscall_mem.c; included only by syscall_mem.c inside the INVOKE switch.
 */
#ifndef SYSCALL_MEM_READ_H
#define SYSCALL_MEM_READ_H

    case V2_INV_READ: {
        /* READ (a1=vpn, a2=u_dst): mirror of WRITE. Run the model
         * read first (rights gate + shadow), then — only on V2_OK —
         * load the real 8-byte word from the frame PA into a kernel
         * temp and copy it out to the validated user destination.
         * FAIL CLOSED: the user destination is touched only on
         * model + range success. */
        uint64_t kbuf[1];
        if (a1 >= (uint64_t)V2_VPN_SLOTS)
        {
            rc = V2_ERR_INVALID;
            break;
        }
        if (!v2_recv_range_ok((uintptr_t)a2, 1))
        {
            rc = V2_ERR_INVALID;
            break;
        }
        rc = v2_read(&caps, (unsigned long)cur, a1, &kbuf[0]);
        if (rc == V2_OK)
        {
            int m = v2_vm_find(&caps, (unsigned long)cur, a1);
            if (m < 0)
            { /* model read succeeded: must be findable */
                rc = V2_ERR_INVALID;
                break;
            }
            v2_real_read(caps.vm[cur][m].frame, (uint8_t *)kbuf, V2_WORD_BYTES);
            u_copy_out((uintptr_t)a2, kbuf, 1);
        }
        break;
    }

#endif /* SYSCALL_MEM_READ_H */
