/*
 * shell_tty.c - moonsh Shell Application (Production Microkernel Version)
 *
 * Pure application - no direct hardware access, no console logic.
 * All I/O goes through TTY service via IPC.
 *
 * Command execution comes from the BusyBox-style engine in shell_core.h
 * (50+ applets on the embedded VFS); this file only owns the TTY
 * session: open, banner, prompt/read loop, and the three extern hooks
 * the engine needs (platform_write/putc/yield).
 *
 * Thread 1: Shell (moonsh)
 */

#include "services/ipc_helpers.h"
#include "services/ipc_protocol.h"
#include "services/v2_uabi.h"
#include "../lib/moonlight.h"
#include <stdint.h>

/* moonlight_yield comes from ipc_helpers.h (lib). */
#define TTY_LINE_MAX 256
#define SHELL_TTY_ID 0 /* Use TTY 0 (console F1) */
#define SHELL_TID 1    /* Shell is thread 1 */

/* Engine I/O hooks (shell_core.h externs), TTY-backed. Only
 * shell_platform_write and moonlight_yield are used on target
 * (the engine's putc declaration is currently uncalled). */
__attribute__((noinline)) static void shell_platform_write(const char *s, int len)
{
    if (s && len > 0)
    {
        /* Pacing now lives inside tty_write (one yield per 16-byte chunk:
         * 1:1 producer discipline, see there). */
        tty_write(SHELL_TID, SHELL_TTY_ID, s, (uint32_t)len);
    }
}

#include "shell_core.h"
#include "services/sysinfo.h"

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

/* Read one line from TTY (blocking). TTY returns at most TTY_BUF_SIZE
 * bytes per IPC round trip, so long lines arrive as multiple fragments:
 * keep reading until newline or the buffer is full. */
static int shell_read_line(char *buf, int max_len)
{
    int total = 0;
    int done = 0;

    while (!done && total < max_len - 1)
    {
        char frag[TTY_BUF_SIZE];
        int len = tty_read(SHELL_TID, SHELL_TTY_ID, frag, sizeof(frag));
        int i;

        if (len <= 0)
            break;
        for (i = 0; i < len && total < max_len - 1; i++)
        {
            buf[total++] = frag[i];
            if (frag[i] == '\n')
            {
                done = 1;
                break;
            }
        }
    }
    /* Over-long tail: discard through the newline so the next read starts
     * fresh instead of executing the tail as a new command. */
    while (!done)
    {
        char frag[TTY_BUF_SIZE];
        int len = tty_read(SHELL_TID, SHELL_TTY_ID, frag, sizeof(frag));
        int j;

        if (len <= 0)
            break;
        for (j = 0; j < len; j++)
        {
            if (frag[j] == '\n')
            {
                done = 1;
                break;
            }
        }
    }

    /* Remove trailing newline */
    while (total > 0 && (buf[total - 1] == '\n' || buf[total - 1] == '\r'))
    {
        total--;
    }

    buf[total] = '\0';
    return total;
}

/* Print one liveness marker as an exact whole line: "LIVE: tid=N ok\n".
 * Emitted straight to the UART (moonlight_putc), not through TTY/console,
 * so a probe marker survives a dead TTY/console service. tools/verify.sh
 * asserts each with grep -qxF. */
static void shell_live_marker(uint32_t tid)
{
    moonlight_putc('L');
    moonlight_putc('I');
    moonlight_putc('V');
    moonlight_putc('E');
    moonlight_putc(':');
    moonlight_putc(' ');
    moonlight_putc('t');
    moonlight_putc('i');
    moonlight_putc('d');
    moonlight_putc('=');
    if (tid >= 10)
        moonlight_putc((char)('0' + (tid / 10) % 10));
    moonlight_putc((char)('0' + (tid % 10)));
    moonlight_putc(' ');
    moonlight_putc('o');
    moonlight_putc('k');
    moonlight_putc('\n');
}

/* Boot liveness round-trips (R0.5). Ping every IPC-serving service and wait
 * for its pong; print one whole-line marker per answered service. This
 * proves the service RUNS and SERVES IPC, which the load-time
 * "[spawn] X ELF ok" marker cannot.
 *
 * Pinged targets: mem_server (2), console (3), tty (4), vault (8), and
 * cryptblk (9) — all five are expected to answer, and all five are part of
 * the drain's completion set. cryptblk (9) reaches its service loop after the
 * R1.9/S10 fix (qube 6/7 + QX, see kernel/kboot.c); while it is still in its
 * one-time vault-seed handoff it answers a probe that lands on endpoint 9 and
 * keeps waiting for the vault (userspace/cryptblk/v2_main.c crypt_get_seed),
 * so the marker is deterministic rather than timing-dependent.
 *   - gui (10): not an IPC server (no receive loop); covered by its three
 *     readiness markers.
 *
 * All pings are sent before the first wait so a service that never answers
 * leaves only its OWN marker missing. The wait is bounded by the five
 * expected replies; a wedged service is bounded by the gate's QEMU timeout,
 * since V2 has no timer-armed receive. */
static void shell_probe_services(void)
{
    static const uint32_t targets[] = {SERVICE_MEM, SERVICE_CONSOLE, SERVICE_TTY, SERVICE_VAULT, SERVICE_CRYPTBLK};
    const uint32_t n = (uint32_t)(sizeof(targets) / sizeof(targets[0]));
    /* Every pinged service is expected to answer. cryptblk runs its one-time
     * seed/format/unlock demo before opening its service loop, but it answers
     * a probe that lands in the seed handoff, and a demo error now falls
     * through to the service loop (deny-only) instead of parking (see
     * cr_demo_fail in userspace/cryptblk/v2_main.c). Draining all five is
     * therefore bounded: a volume from a previous boot is re-provisioned, and
     * even a failed re-provision still answers this probe. Gating only the
     * first three used to leave "LIVE: tid=9 ok" timing-dependent: a late
     * pong arrived after the shell had moved on and was dropped. */
    const uint32_t want = (1u << n) - 1u;
    ipc_msg_header_t ping = {.msg_type = MSG_PING, .msg_id = 0};
    uint32_t seen = 0;
    uint32_t i;

    for (i = 0; i < n; i++)
        (void)ipc_send_async(targets[i], &ping, sizeof(ping));

    while ((seen & want) != want)
    {
        ipc_message_t resp;
        uint32_t sender = 0;
        int len = ipc_recv(SHELL_TID, &resp, sizeof(resp), &sender);

        if (len < 0)
            break; /* receive error: report what already answered */
        if (resp.msg_type != MSG_PONG)
            continue; /* unrelated message: ignore. Assumes nothing sends to
                       * the shell before the MSG_APP_OPEN sync send below;
                       * an early-boot message would be dropped here. */

        for (i = 0; i < n; i++)
        {
            if (targets[i] == sender && !(seen & (1u << i)))
            {
                seen |= (1u << i);
                shell_live_marker(targets[i]);
            }
        }
    }
}

/* NOTE on serial markers: the console service now mirrors its output to
 * the UART, so it is the single writer of application text. A marker
 * emitted with V2_PUTC from this thread can land in the middle of the
 * console's banner chunks (the timer preempts either writer between any
 * two bytes) and corrupt both lines. The prompt marker below therefore
 * rides the same TTY stream as the banner; boot liveness probes still use
 * V2_PUTC because they run before the TTY has any output to emit.
 *
 * R1.1 (private per-thread stacks) is NO LONGER probed from this thread:
 * a cross-thread read traps and the kernel retires the offender, which
 * would park the shell before its prompt. The probe now runs in the
 * kernel's throwaway U-mode scratch thread (kernel/user.c test_cap_thread,
 * tid 7), whose retirement is harmless. See tools/verify.sh for the pins. */

/*
 * Shell main entry point
 */
void shell_main(void)
{
    char line_buf[TTY_LINE_MAX];

    /* Prove each IPC service is live before anything else runs at the
     * prompt (and before the shell->TTY open send the gate polls for). */
    shell_probe_services();

    /* Restore the saved filesystem before the banner, so the prompt appears
     * on the same filesystem the previous boot left. cryptblk answered the
     * probe above, so the volume is mounted; a blank volume or a dead
     * service falls back to the stock RAM VFS (see shell_disk.h). */
    sh_disk_automount();

    /* Open TTY 0 */
    msg_app_open_t open_msg = {.msg_type = MSG_APP_OPEN, .tty_id = SHELL_TTY_ID, .flags = 0};

    msg_response_t resp;

    /* Send MSG_APP_OPEN - ipc_send_sync will receive first response */
    int ret = ipc_send_sync(SHELL_TID, SERVICE_TTY, &open_msg, sizeof(open_msg), &resp, sizeof(resp));

    if (ret < 0 || resp.msg_type != MSG_ACK)
    {
        /* Failed - yield forever */
        for (;;)
        {
            moonlight_yield();
        }
    }

    /* Print banner */
    shell_platform_write("\n", 1);
    shell_platform_write("=====================================\n", 38);
    shell_platform_write("  moonsh 0.3 - MoonlightOS Shell\n", 32);
    shell_platform_write("  Production Microkernel Architecture\n", 39);
    shell_platform_write("=====================================\n", 38);
    shell_platform_write("\n", 1);
    shell_platform_write("Type 'help' or 'busybox' for available commands\n", 48);
    shell_platform_write("\n", 1);

    /* R1.1 proof that tid 1 survived boot and reached its interactive
     * prompt. The prompt itself renders only to the GUI framebuffer; the
     * console mirrors this stream to the UART, so one whole line reaches
     * the gate. If the shell is parked again (e.g. a cross-thread probe
     * moved back here), this line never prints and verify.sh's
     * "SHELL: moonsh prompt up" pin fails. */
    shell_platform_write("SHELL: moonsh prompt up\n", 24);
    /* End-to-end pin for the introspection ABI: proves the kernel snapshot
     * really crosses into this thread (the ps/mem/ipc hooks depend on it).
     * Rides the same TTY stream as the banner for the single-writer reason
     * above. */
    if (sh_info_fetch())
        shell_platform_write("SYSINFO: ok\n", 12);
    else
        shell_platform_write("SYSINFO: FAIL\n", 14);

    /* Main shell loop */
    for (;;)
    {
        /* Print prompt */
        shell_platform_write("moonsh> ", 8);

        /* Read line (blocking) */
        int len = shell_read_line(line_buf, TTY_LINE_MAX);

        if (len < 0)
        {
            /* Read error - retry */
            continue;
        }

        /* Execute via the BusyBox engine (empty lines are no-ops) */
        if (len > 0)
            shell_exec_line(line_buf);

        /* `exit`/`quit`: the builtin asked for the session to end, so stop
         * instead of printing a prompt the user just declined. */
        if (sh_exit_requested)
            break;
    }

    /* Terminate this compartment (PARK a0=1 is u_exit): the slot becomes
     * reusable and the terminal window stays, with no session behind it. */
    u_exit();
}

/* Wrapper for v2_start.S compatibility */
void mem_server_main(void)
{
    shell_main();
}
