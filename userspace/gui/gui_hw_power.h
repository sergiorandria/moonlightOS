/*
 * gui_hw_power.h - desktop machine-lifecycle request through shell typing.
 *
 * Verbatim split from gui_hw_desktop.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_POWER_H
#define GUI_HW_POWER_H


/* Desktop machine-lifecycle request.
 *
 * V2_POWER is init-only by design (kernel/power.h): a display server is an
 * unprivileged compartment and must not be able to halt the machine, so this
 * does NOT widen that rule. It does what a user would instead - it TYPES the
 * command at the shell prompt, through the same console key path the
 * keyboard and the serial line use. The shell (V2_T_INIT) is then the thread
 * that issues the SBI SRST, exactly as it does for a typed `reboot`. */
static void desktop_power_request(const char *cmd)
{
    uint32_t i;
    /* Bound is the Run dialog's field (the largest string this path can
     * receive); the shell owns the real line limit. */
    for (i = 0; cmd[i] != '\0' && i < (uint32_t)CHROME_RUN_TEXT_MAX; i++) /* bound: 38 */
        gui_send_key_event(0, (uint32_t)(uint8_t)cmd[i], 0u, 1u);
    gui_send_key_event(0, (uint32_t)'\n', 0u, 1u);
}

#endif /* GUI_HW_POWER_H */
