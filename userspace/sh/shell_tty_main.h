/*
 * shell_tty_main.h - shell session entry and wrapper.
 *
 * Verbatim split from shell_tty.c; included only by shell_tty.c in
 * the shell single-TU build. Not standalone: shares TTY constants,
 * shell engine state and helpers defined in earlier headers.
 */
#ifndef SHELL_TTY_MAIN_H
#define SHELL_TTY_MAIN_H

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

#endif /* SHELL_TTY_MAIN_H */
