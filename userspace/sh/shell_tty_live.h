/*
 * shell_tty_live.h - service liveness markers and boot probe.
 *
 * Verbatim split from shell_tty.c; included only by shell_tty.c in
 * the shell single-TU build. Not standalone: shares TTY constants,
 * shell engine state and helpers defined in earlier headers.
 */
#ifndef SHELL_TTY_LIVE_H
#define SHELL_TTY_LIVE_H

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
 * Pinged targets: mem_server (2), console (20), tty (21), vault (8), and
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
    /* Every pinged service is expected to answer. cryptblk opens its
     * service loop locked (no boot-time format/unlock), so its pong proves
     * liveness only, never unlock state. Draining all five is
     * therefore bounded. Gating only the
     * first three used to leave "LIVE: tid=9 ok" timing-dependent: a late
     * pong arrived after the shell had moved on and was dropped. */
    const uint32_t want = (1u << n) - 1u;
    ipc_msg_header_t ping = {.msg_type = MSG_PING, .msg_id = 0};
    uint32_t seen = 0;
    uint32_t i;

    /* Send every ping before waiting, retrying transient send failures
     * (endpoint queue full while a service is still spawning): a single
     * lost ping would leave that service's marker permanently missing.
     * Bounded: 100 yield-retries per target, then give up on it only. */
    for (i = 0; i < n; i++)
    {
        int rc = ipc_send_async(targets[i], &ping, sizeof(ping));
        int tries = 0;
        while (rc < 0 && tries < 100)
        {
            moonlight_yield();
            rc = ipc_send_async(targets[i], &ping, sizeof(ping));
            tries++;
        }
    }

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
                /* Emit twice, yield-separated: the marker goes out one
                 * PUTC syscall per byte, so a tick preemption mid-line
                 * lets another service's serial output interleave and
                 * corrupt the whole line (observed: "LIVE:NET: rx ok").
                 * Two independent emissions make a clean copy
                 * overwhelmingly likely; duplicate lines are harmless
                 * (the gate asserts presence, not uniqueness). */
                shell_live_marker(targets[i]);
                moonlight_yield();
                shell_live_marker(targets[i]);
            }
        }
    }
}

#endif /* SHELL_TTY_LIVE_H */
