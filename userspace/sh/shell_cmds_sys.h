/*
 * shell_cmds_sys.h - system information and control applets.
 *
 * Verbatim split from shell_core.h; included only by shell_core.h after
 * the engine state and helpers it depends on. Not standalone.
 */
#ifndef SHELL_CMDS_SYS_H
#define SHELL_CMDS_SYS_H

static inline int cmd_uptime(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    uint64_t t = vfs_get_time();
    sh_puts("ticks: ");
    sh_print_ulong((unsigned long)t);
    uint32_t secs = (uint32_t)(t / 10000000ULL);
    uint32_t mins = secs / 60;
    uint32_t hrs = mins / 60;
    sh_puts(" (up ");
    if (hrs > 0)
    {
        sh_print_ulong((unsigned long)hrs);
        sh_puts("h ");
    }
    sh_print_ulong((unsigned long)(mins % 60));
    sh_puts("m ");
    sh_print_ulong((unsigned long)(secs % 60));
    sh_puts("s)\n");
    return 0;
}

static inline int cmd_uname(int argc, char **argv)
{
    int opt_a = 0;
    for (int i = 1; i < argc; i++)
    {
        if (vfs_strcmp(argv[i], "-a") == 0)
            opt_a = 1;
    }
    if (opt_a)
    {
        sh_puts("MoonlightOS moonlight 0.3.0 rv64 Sv39 riscv64 GNU/Moonlight\n");
    }
    else
    {
        sh_puts("MoonlightOS 0.3 (rv64 Sv39 microkernel)\n");
    }
    return 0;
}

static inline int cmd_kbd(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    char kb[160];
    for (int i = 0; i < 160; i++)
        kb[i] = '\0';
    if (moonsh_kbd_status)
    {
        int n = moonsh_kbd_status(kb, sizeof(kb));
        if (n > 0)
        {
            sh_puts("kbd: ");
            sh_puts(kb);
            sh_putc('\n');
        }
        else
        {
            sh_puts("kbd: driver present, status unavailable\n");
        }
    }
    else
    {
        sh_puts("kbd: merged virtio-input + UART ring (kernel status needs INFO path)\n");
    }
    sh_puts("shell input: lines=");
    sh_print_ulong(sh_stat_lines);
    sh_puts(" chars=");
    sh_print_ulong(sh_stat_chars);
    sh_putc('\n');
    return 0;
}

static inline int cmd_ps(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (moonsh_ps_line)
    {
        char pb[256];
        unsigned cur = 0;
        int any = 0;
        sh_puts("TID NAME         STATE     QUBE  CAPS FRAMES  PC\n");
        while (moonsh_ps_line(pb, sizeof(pb), &cur))
        {
            sh_puts(pb);
            any = 1;
        }
        if (!any)
            sh_puts("ps: kernel introspection unavailable (SYSINFO refused)\n");
        sh_puts("shell: hart0 M-mode idle (outside TCB table)\n");
    }
    else
    {
        /* No fabricated table: an invented process list is worse than an
         * honest gap (production-readiness S4/R4.2). The shipped shell
         * installs the SYSINFO hook; only host-sim shells land here. */
        sh_puts("ps: kernel introspection unavailable in this build\n");
    }
    return 0;
}

static inline int cmd_kill(int argc, char **argv)
{
    int op = 0;
    int start = 1;
    if (start < argc && argv[start][0] == '-')
    {
        if (vfs_strcmp(argv[start], "-STOP") == 0)
            op = 1;
        else if (vfs_strcmp(argv[start], "-CONT") == 0)
            op = 2;
        start++;
    }
    if (start >= argc)
    {
        sh_puts("usage: kill [-STOP|-CONT] <tid>\n");
        return 1;
    }
    int64_t tid = 0;
    if (shell_eval_expr(argv[start], &tid) != 0 || tid <= 0)
    {
        sh_puts("usage: kill [-STOP|-CONT] <tid>\n");
        return 1;
    }

    if (!moonsh_kill_tid)
    {
        sh_puts("kill: unsupported by the V2 UABI (no process-control syscall)\n");
        return 1;
    }
    int r = moonsh_kill_tid((long)tid, op);
    if (r == 0)
    {
        sh_puts(op == 0 ? "killed tid " : op == 1 ? "stopped tid " : "resumed tid ");
        sh_print_ulong((unsigned long)tid);
        sh_putc('\n');
    }
    else
    {
        sh_puts("kill: no such thread: ");
        sh_print_ulong((unsigned long)tid);
        sh_putc('\n');
    }
    return 0;
}

/* `sigtest` - end-to-end proof of the kernel's native (personality-less)
 * signal syscalls from this thread: kill/tkill/tgkill enqueue into the
 * kernel pending set, rt_sigpending reports it, rt_sigtimedwait dequeues
 * (0 when empty - the poll contract Moonlight libc's __ml_poll_signals
 * spins on). The shell thread is tid 1, so pid 0 is self and pid 2 is
 * self by the tid+1 convention lin_kill uses. Raw riscv ecalls only; the
 * host-sim build has no kernel and says so. */
#ifdef __riscv
static inline long sh_sig_ecall(long nr, long a0, long a1, long a2)
{
    register long r10 __asm__("a0") = a0;
    register long r11 __asm__("a1") = a1;
    register long r12 __asm__("a2") = a2;
    register long r17 __asm__("a7") = nr;
    __asm__ volatile("ecall" : "+r"(r10) : "r"(r11), "r"(r12), "r"(r17) : "memory");
    return r10;
}
#endif

static inline int cmd_sigtest(int argc, char **argv)
{
    (void)argc;
    (void)argv;
#ifndef __riscv
    sh_puts("sigtest: native signal syscalls unavailable in this build\n");
    return 1;
#else
    uint64_t pend = 0;
    long r;
    int stage = 0;
    /* kill(0, SIGUSR1=10) -> pending; sigpending shows bit 9. */
    r = sh_sig_ecall(129, 0, 10, 0);
    if (r != 0) stage = 1;
    pend = ~0ULL;
    if (!stage && (sh_sig_ecall(136, (long)&pend, 8, 0) != 0 ||
                   !(pend & (1ULL << 9)))) stage = 2;
    /* sigtimedwait dequeues USR1, then reports empty as 0. */
    if (!stage && sh_sig_ecall(137, 0, 0, 0) != 10) stage = 3;
    pend = ~0ULL;
    if (!stage && (sh_sig_ecall(136, (long)&pend, 8, 0) != 0 ||
                   (pend & (1ULL << 9)))) stage = 4;
    if (!stage && sh_sig_ecall(137, 0, 0, 0) != 0) stage = 5;
    /* tgkill(2, 2, SIGUSR2=12); tkill(2, SIGURG=23). Both are dequeued
     * below without delivery, so the choice of signal is inert. */
    if (!stage && sh_sig_ecall(131, 2, 2, 12) != 0) stage = 6;
    if (!stage && sh_sig_ecall(137, 0, 0, 0) != 12) stage = 7;
    if (!stage && sh_sig_ecall(130, 2, 23, 0) != 0) stage = 8;
    if (!stage && sh_sig_ecall(137, 0, 0, 0) != 23) stage = 9;
    /* Existence check, bad target (-ESRCH) and bad signal (-EINVAL). */
    if (!stage && sh_sig_ecall(129, 0, 0, 0) != 0) stage = 10;
    if (!stage && sh_sig_ecall(129, 9999, 10, 0) != -3) stage = 11;
    if (!stage && sh_sig_ecall(129, 0, 99, 0) != -22) stage = 12;
    /* Identity: getpid/gettid answer tid+1=2 here, and that value is a
     * working kill target (not just a printed number). */
    r = sh_sig_ecall(172, 0, 0, 0);
    if (!stage && r != 2) stage = 13;
    if (!stage && sh_sig_ecall(178, 0, 0, 0) != 2) stage = 14;
    if (!stage && sh_sig_ecall(129, r, 10, 0) != 0) stage = 15;
    if (!stage && sh_sig_ecall(137, 0, 0, 0) != 10) stage = 16;
    /* Native clone(220), the pthread_create shape: VM|FILES|SIGHAND|
     * PARENT_SETTID|CHILDCLEARTID|17 on a dedicated child stack. The
     * child (a0==0) prints its marker and parks on its own stack; the
     * parent must see settid written and the returned pid kill-alive. */
    {
        static uint8_t clone_stack[8192] __attribute__((aligned(16)));
        static uint64_t clone_pid_slot;
        register long c_a0 __asm__("a0") = 0x300B11L;
        register long c_a1 __asm__("a1") = (long)(clone_stack + sizeof(clone_stack));
        register long c_a2 __asm__("a2") = (long)&clone_pid_slot;
        register long c_a3 __asm__("a3") = 0;
        register long c_a7 __asm__("a7") = 220;
        long cr;
        __asm__ volatile("ecall"
                         : "+r"(c_a0)
                         : "r"(c_a1), "r"(c_a2), "r"(c_a3), "r"(c_a7)
                         : "memory");
        cr = c_a0;
        if (!stage && cr == 0)
        {
            sh_puts("CLONE: child ran\n");
            for (;;)
            {
                register long p_a7 __asm__("a7") = 2; /* V2_PARK */
                __asm__ volatile("ecall" ::"r"(p_a7) : "memory");
            }
        }
        if (!stage && !(cr > 0)) stage = 17;
        if (!stage && clone_pid_slot != (uint64_t)cr) stage = 18;
        if (!stage && sh_sig_ecall(129, cr, 0, 0) != 0) stage = 19;
        /* Let the child run to its park point before printing the verdict,
         * or the two per-byte printers interleave mid-line. */
        {
            int yi;
            for (yi = 0; yi < 50 && !stage; yi++)
                moonlight_yield();
        }
    }
    if (stage)
    {
        sh_puts("SIGTEST: FAIL stage ");
        sh_print_ulong((unsigned long)stage);
        sh_putc('\n');
        return 1;
    }
    sh_puts("SIGTEST: native signals ok\n");
    return 0;
#endif
}

static inline int cmd_nice(int argc, char **argv)
{
    if (argc < 3)
    {
        sh_puts("usage: nice <tid> <prio 0-255>\n");
        return 1;
    }
    int64_t tid = 0, prio = 0;
    if (shell_eval_expr(argv[1], &tid) != 0 || shell_eval_expr(argv[2], &prio) != 0 || prio < 0 ||
        prio > 255)
    {
        sh_puts("usage: nice <tid> <prio 0-255>\n");
        return 1;
    }

    if (!moonsh_nice_tid)
    {
        sh_puts("nice: unsupported by the V2 UABI (no priority syscall)\n");
        return 1;
    }
    int r = moonsh_nice_tid((long)tid, (int)prio);
    if (r == 0)
    {
        sh_puts("tid ");
        sh_print_ulong((unsigned long)tid);
        sh_puts(" now prio ");
        sh_print_ulong((unsigned long)prio);
        sh_putc('\n');
    }
    return 0;
}

/* Print what a weak status hook filled in, or an honest gap. Never invent
 * numbers (production-readiness S4/R4.2); host-sim shells have no hook. */
static inline int sh_status_hook(int (*hook)(char *, unsigned), char *buf, unsigned cap,
                                 const char *fallback)
{
    if (hook && hook(buf, cap) > 0)
        sh_puts(buf);
    else
        sh_puts(fallback);
    return 0;
}

static inline int cmd_mem(int argc, char **argv)
{
    char mb[256];
    (void)argc;
    (void)argv;
    return sh_status_hook(moonsh_mem_status, mb, sizeof(mb),
                          "mem: kernel introspection unavailable in this build\n");
}

static inline int cmd_ipc(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    sh_puts("Microkernel IPC Registry:\n");
    sh_puts("  EP 1  : moonsh (Shell Application)\n");
    sh_puts("  EP 2  : mem_server (VSpace Frame Management)\n");
    sh_puts("  EP 3  : console (Text Rendering Engine)\n");
    sh_puts("  EP 4  : tty (Line Discipline & Buffer Management)\n");
    sh_puts("  EP 8  : vault (Key/Secret Service)\n");
    sh_puts("  EP 9  : cryptblk (Encrypted Block Device)\n");
    sh_puts("  EP 10 : gui (VirtIO Display & Input Driver)\n");
    char ib[192];
    return sh_status_hook(moonsh_ipc_status, ib, sizeof(ib),
                          "ipc: live queue depths unavailable in this build\n");
}

static inline int cmd_dmesg(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    char pbuf[VFS_FILE_MAX];
    vfs_read_proc("version", pbuf, sizeof(pbuf));
    sh_puts(pbuf);
    /* Drain the kernel log ring (console.c, V2_INV_KLOG) via the platform
     * hook; host-sim shells have no hook and keep the honest fallback. */
    {
        static char buf[4096] __attribute__((aligned(8))); /* KLOG range check needs 8B alignment */
        int n = moonsh_dmesg ? moonsh_dmesg(buf, sizeof(buf)) : -1;
        if (n > 0)
        {
            int i;
            for (i = 0; i < n; i++) /* bound: hook returns <= sizeof(buf) */
                sh_putc(buf[i]);
            if (n == 0 || buf[n - 1] != '\n')
                sh_putc('\n');
        }
        else
        {
            sh_puts("dmesg: kernel log ring unavailable in this build\n");
            sh_puts("dmesg: boot messages were written to the serial console\n");
        }
    }
    return 0;
}

/* respawn <tid>: reclaim + respawn a supervised stateless service
 * (mem/console/tty/net/gui) via V2_INV_RESPAWN. Exercises the same
 * budget path as the kernel fault hook; vault/cryptblk refuse. */
static inline int cmd_respawn(int argc, char **argv)
{
    long tid = -1;
    long rc;
    if (argc < 2 || sh_parse_int(argv[1], &tid) != 0 || tid < 0)
    {
        sh_puts("usage: respawn <tid>\n");
        return 1;
    }
    if (!moonsh_invoke)
    {
        sh_puts("respawn: no kernel invoke hook\n");
        return 1;
    }
    rc = moonsh_invoke(SH_INV_RESPAWN, tid, 0, 0);
    if (rc == 0)
        sh_puts("respawn: ok (see serial [supervise] line)\n");
    else
        sh_puts("respawn: refused (not supervised or budget exhausted)\n");
    return rc == 0 ? 0 : 1;
}

static inline int cmd_poweroff(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (moonsh_system_reset)
    {
        sh_puts("powering off...\n");
        moonsh_system_reset(0);
        sh_puts("moonsh: kernel refused the reset request\n");
    }
    else
    {
        sh_puts("poweroff: no kernel power hook\n");
    }
    return 0;
}

static inline int cmd_reboot(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (moonsh_system_reset)
    {
        sh_puts("rebooting...\n");
        moonsh_system_reset(1);
        sh_puts("moonsh: kernel refused the reset request\n");
    }
    else
    {
        sh_puts("reboot: no kernel power hook\n");
    }
    return 0;
}

static inline int cmd_exit(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    sh_puts("Goodbye!\n");
    sh_exit_requested = 1;
    return 0;
}

#endif /* SHELL_CMDS_SYS_H */
