/*
 * shell_tty_info.h - kernel introspection hooks for ps, mem and ipc.
 *
 * Verbatim split from shell_tty.c; included only by shell_tty.c in
 * the shell single-TU build. Not standalone: shares TTY constants,
 * shell engine state and helpers defined in earlier headers.
 */
#ifndef SHELL_TTY_INFO_H
#define SHELL_TTY_INFO_H

/* ---- Kernel introspection hooks (ps / mem / ipc) ------------------------
 * These replace the fabricated fallback tables the engine used to print
 * (production-readiness S4/R4.2). The kernel side is V2_INV_SYSINFO
 * (kernel/syscall_info.c); the layout is pinned against the kernel copy by
 * tests/test_abi_sync.c.
 *
 * The snapshot lives in .bss, not on this thread's stack: it is 1.1 KiB and
 * the shell only ever asks once per command. */
static ml_sysinfo_t sh_info;

static int sh_info_fetch(void)
{
    int rc = moonlight_sysinfo(&sh_info, sizeof(sh_info));
    return rc == (int)sizeof(sh_info) && sh_info.magic == ML_SYSINFO_MAGIC &&
           sh_info.version == ML_SYSINFO_VERSION;
}

/* Generic INVOKE passthrough for shell builtins that the kernel gates
 * to init (respawn). Implemented here so shell_core.h stays host-testable
 * (weak hook is NULL in host-sim builds). */
long moonsh_invoke(uint32_t op, long a1, long a2, long a3)
{
    return moonlight_invoke(op, a1, a2, a3);
}

/* dmesg hook: drain the kernel log ring (V2_INV_KLOG). The kernel
 * requires cap to be a multiple of 8; round the caller's cap down. */
int moonsh_dmesg(char *buf, unsigned len)
{
    unsigned cap = len & ~7u;
    int n;
    if (!buf || cap == 0)
        return -1;
    n = moonlight_klog(buf, cap);
    return n > 0 ? n : -1;
}

/* Bounded appenders for the fixed-line hooks. Each copies at most cap-1
 * bytes, always NUL-terminates and returns the new length, so callers chain
 * them and hand the finished buffer to sh_puts(). Numbers reuse the engine's
 * sh_fmt_ulong/sh_fmt_hex (shell_core.h) instead of a second converter. */
static unsigned si_cat(char *b, unsigned cap, unsigned n, const char *s, unsigned slen)
{
    unsigned i;
    if (cap == 0)
        return 0;
    for (i = 0; i < slen && s[i] != '\0' && n + 1 < cap; i++)
        b[n++] = s[i];
    b[n] = '\0';
    return n;
}

static unsigned si_put(char *b, unsigned cap, unsigned n, const char *s)
{
    return si_cat(b, cap, n, s, 0xFFFFFFFFu);
}

static unsigned si_sp(char *b, unsigned cap, unsigned n, unsigned k)
{
    while (k-- > 0)
        n = si_cat(b, cap, n, " ", 1);
    return n;
}

static unsigned si_num(char *b, unsigned cap, unsigned n, unsigned long v)
{
    char tmp[24];
    return si_cat(b, cap, n, tmp, (unsigned)sh_fmt_ulong(tmp, v));
}

static unsigned si_hex(char *b, unsigned cap, unsigned n, unsigned long v)
{
    char tmp[24];
    n = si_put(b, cap, n, "0x");
    return si_cat(b, cap, n, tmp, (unsigned)sh_fmt_hex(tmp, v, 0));
}

/* "label<number>": the mem/ipc lines are nothing but these. */
static unsigned si_kv(char *b, unsigned cap, unsigned n, const char *label, unsigned long v)
{
    return si_num(b, cap, si_put(b, cap, n, label), v);
}

static unsigned si_pad(char *b, unsigned cap, unsigned n, const char *s, unsigned width)
{
    unsigned used = 0;
    while (s[used] != '\0' && used < width)
        used++;
    n = si_cat(b, cap, n, s, used);
    return si_sp(b, cap, n, width - used);
}

static const char *sh_task_name(unsigned tid)
{
    switch (tid)
    {
    case 0: return "kernel";
    case 1: return "moonsh";
    case 2: return "mem_server";
    case 3: return "console";
    case 4: return "tty";
    case 8: return "vault";
    case 9: return "cryptblk";
    case 10: return "gui";
    default: return "reserved";
    }
}

static const char *sh_state_name(unsigned long state)
{
    switch (state)
    {
    case ML_TASK_RUNNABLE: return "RUN";
    case ML_TASK_PARKED: return "PARK";
    case ML_TASK_BLOCKED: return "BLOCK";
    case ML_TASK_DEAD: return "DEAD";
    default: return "?";
    }
}

int moonsh_ps_line(char *buf, unsigned len, unsigned *cursor)
{
    if (!buf || !cursor || len == 0)
        return 0;
    if (*cursor == 0 && !sh_info_fetch())
        return 0;
    for (unsigned t = *cursor; t < sh_info.threads_total && t < ML_SYSINFO_TASKS; t++)
    {
        const ml_sysinfo_task_t *st = &sh_info.task[t];
        unsigned n = 0;
        *cursor = t + 1;
        if (st->state == ML_TASK_DEAD)
            continue; /* never spawned / reclaimed: not a live process */
        n = si_sp(buf, len, n, 3); /* TID, then the fixed-width columns */
        n = si_num(buf, len, n, t);
        n = si_put(buf, len, n, " ");
        n = si_pad(buf, len, n, sh_task_name(t), 13);
        n = si_pad(buf, len, n, sh_state_name((unsigned long)st->state), 8);
        n = si_num(buf, len, n, (unsigned long)st->qube);
        n = si_sp(buf, len, n, 6);
        n = si_num(buf, len, n, (unsigned long)st->caps_used);
        n = si_sp(buf, len, n, 7);
        n = si_num(buf, len, n, (unsigned long)st->frames_used);
        n = si_put(buf, len, n, "  ");
        n = si_hex(buf, len, n, (unsigned long)st->sepc);
        si_put(buf, len, n, "\n");
        return 1;
    }
    return 0;
}

int moonsh_mem_status(char *buf, unsigned len)
{
    unsigned n = 0;
    unsigned long total;
    if (!buf || len == 0 || !sh_info_fetch())
        return 0;
    total = (unsigned long)sh_info.frames_total;
    n = si_kv(buf, len, n, "frames: used=", total - (unsigned long)sh_info.frames_free);
    n = si_kv(buf, len, n, " free=", (unsigned long)sh_info.frames_free);
    n = si_kv(buf, len, n, " total=", total);
    n = si_kv(buf, len, n, " (", total * 4UL);
    n = si_kv(buf, len, n, " KiB pool)\nthreads=", (unsigned long)sh_info.threads_total);
    n = si_kv(buf, len, n, " uptime=", (unsigned long)sh_info.uptime_ms);
    n = si_put(buf, len, n, " ms\n");
    return (int)n;
}

int moonsh_ipc_status(char *buf, unsigned len)
{
    unsigned n = 0;
    if (!buf || len == 0 || !sh_info_fetch())
        return 0;
    n = si_kv(buf, len, n, "ipc: endpoints=", (unsigned long)sh_info.endpoints_total);
    n = si_kv(buf, len, n, " sendq=", (unsigned long)sh_info.ipc_send_queued);
    n = si_kv(buf, len, n, " recvq-blocked=", (unsigned long)sh_info.ipc_recv_waiting);
    n = si_put(buf, len, n, "\n");
    return (int)n;
}

#endif /* SHELL_TTY_INFO_H */
