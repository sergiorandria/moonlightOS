/* shell_linux.h - `linux` applet: run a Linux program via the ABI personality.
 *
 * This is the user-facing half of how a microkernel runs Linux binaries. The
 * three established answers (documented in kernel/linux_abi.h and
 * docs/ARCHITECTURE.md) all put the Linux ABI *outside* the kernel's native
 * syscall path; what differs is where the translator lives. MoonlightOS
 * stage 1 translates in the kernel but keeps it behind a per-thread tag, and
 * this command is what sets that tag for a fresh thread:
 *
 *     V2_INVOKE(LINUX_SPAWN, initrd index)  ->  child tagged Linux
 *
 * The program is loaded from the initrd, not from a path: SPAWN is
 * initrd-indexed and there is no path-based loader yet, which is also why
 * `pkg` cannot install native binaries. That is the next step (see
 * docs/ARCHITECTURE.md), not something this command pretends to do.
 *
 * Requires a free thread slot. NTHREADS is 11 and every slot is spoken for at
 * boot - except the capability scratch thread (tid 7), which the R1.1
 * cross-thread probe intentionally faults and the kernel reclaims as T_DEAD.
 * So a `linux` typed at the prompt works; two at once do not, and the error
 * says which.
 */

#include "../../lib/moonlight.h" /* MOONLIGHT_INV_LINUX_SPAWN (the ABI numbers) */

#define SH_LINUX_INDEX 5        /* initrd index of linuxdemo.elf (tools/mkinitrd.sh) */
#define SH_LINUX_NATIVE_INDEX 11 /* initrd index of native.elf: a real musl binary */

/* `linux` runs the ABI demo (index 5); `linux <n>` runs initrd slot n, which
 * is how the unmodified Linux binary gets run: `linux 11`. A number is only
 * accepted when it names a slot; the kernel's initrd_lookup is the final
 * authority (an empty slot is rejected there, not here). */
static inline int cmd_linux(int argc, char **argv)
{
    long tid;
    unsigned long idx = SH_LINUX_INDEX;

    if (argc > 1)
    {
        const char *s = argv[1];
        unsigned long v = 0;
        int digits = 0;
        while (*s >= '0' && *s <= '9')
        {
            v = v * 10u + (unsigned long)(*s - '0');
            if (v > 64u)
            {
                sh_puts("linux: no such initrd slot\n");
                return 1;
            }
            s++;
            digits = 1;
        }
        if (!digits || *s != '\0')
        {
            sh_puts("usage: linux [initrd-index]   (default 5 = ABI demo, 11 = native musl binary)\n");
            return 1;
        }
        idx = v;
    }

    /* Weak hook: present in moonsh.elf (sh/shell_invoke.c), NULL in the
     * host-sim build. Nothing here pretends to have a kernel. */
    if (!moonsh_invoke)
    {
        sh_puts("linux: no kernel invoke hook in this build\n");
        return 1;
    }

    tid = moonsh_invoke(MOONLIGHT_INV_LINUX_SPAWN, (long)idx, 0, 0);
    if (tid < 0)
    {
        sh_puts("linux: cannot start the ABI demo (no free thread slot, or the\n"
                "       image is missing from the initrd)\n");
        return 1;
    }
    sh_puts("linux: spawned the Linux ABI demo on tid ");
    sh_print_ulong((unsigned long)tid);
    sh_putc('\n');
    return 0;
}
