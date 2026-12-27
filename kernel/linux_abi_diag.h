/*
 * linux_abi_diag.h - unknown-syscall dedup diagnostics.
 *
 * Verbatim split from linux_abi.c; included only by linux_abi.c as
 * the single kernel translation unit. Not standalone: shares file-
 * scope statics and helpers with earlier sections of the TU.
 */
#ifndef LINUX_ABI_DIAG_H
#define LINUX_ABI_DIAG_H

/* A number this personality does not translate is a *porting signal*, not
 * noise: it is the one line that tells you why a real binary stopped. Printed
 * once per distinct number (a program that loops on one must not flood the
 * log the user reads as dmesg). Numbers >= 512 share the last dedup bit: at
 * most one line for the whole high range, and the message still names it. */
#define LIN_UNKNOWN_TRACK 512u
static uint64_t lin_unknown_seen[LIN_UNKNOWN_TRACK / 64u];

static void lin_note_unknown(int tid, uint64_t nr)
{
    unsigned bit = (unsigned)(nr < LIN_UNKNOWN_TRACK ? nr : LIN_UNKNOWN_TRACK - 1u);
    uint64_t mask = 1UL << (bit & 63u);
    if (lin_unknown_seen[bit >> 6] & mask)
        return;
    lin_unknown_seen[bit >> 6] |= mask;
    kputs("LINUX: unimplemented syscall ");
    kputdec(nr);
    {
        const char *name = lin_abi_syscall_name(nr);
        if (name[0] != 0)
        {
            kputs(" (");
            kputs(name);
            kputs(")");
        }
    }
    {
        /* The arguments too: "mmap" with a 128 KiB length is a libc
         * allocator; ioctl with 0x5413 is the isatty probe. Without them the
         * reader has a number and no idea what the program lost. */
        uint64_t a0 = threads[tid].regs[10], a1 = threads[tid].regs[11], a2 = threads[tid].regs[12];
        if (a0 | a1 | a2)
        {
            kputs(" a0=");
            kputhex(a0);
            kputs(" a1=");
            kputhex(a1);
            kputs(" a2=");
            kputhex(a2);
        }
    }
    kputs(" (tid ");
    kputdec((unsigned long)tid);
    kputs(")\n");
}

#endif /* LINUX_ABI_DIAG_H */
