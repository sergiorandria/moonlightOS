/*
 * syscall_mem_write.h - WRITE INVOKE operation.
 *
 * Verbatim split from syscall_mem.c; included only by syscall_mem.c inside the INVOKE switch.
 */
#ifndef SYSCALL_MEM_WRITE_H
#define SYSCALL_MEM_WRITE_H

    case V2_INV_WRITE: {
        /* WRITE (a1=vpn, a2=u_src): one 8-byte word. Range-check +
         * copy the user word into a kernel temp, run the model
         * write on fdata (rights gate + shadow), then — only on
         * V2_OK — store that same word into the real frame PA
         * (Write-Through Mirror: real memory and fdata stay
         * identical). FAIL CLOSED: real memory is never touched
         * on model error. */
        uint64_t kbuf[1];
        if (a1 >= (uint64_t)V2_VPN_SLOTS)
        {
            rc = V2_ERR_INVALID;
            break;
        }
        if (!v2_send_range_ok((uintptr_t)a2, 1))
        {
            rc = V2_ERR_INVALID;
            break;
        }
        u_copy_in(kbuf, (uintptr_t)a2, 1);
        rc = v2_write(&caps, (unsigned long)cur, a1, kbuf[0]);
        if (rc == V2_OK)
        {
            int m = v2_vm_find(&caps, (unsigned long)cur, a1);
            if (m >= 0) /* model wrote it: mapping must be findable */
                v2_real_write(caps.vm[cur][m].frame, (const uint8_t *)kbuf, V2_WORD_BYTES);
        }
        break;
    }

#endif /* SYSCALL_MEM_WRITE_H */
