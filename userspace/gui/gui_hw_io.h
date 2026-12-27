/*
 * gui_hw_io.h - tray wall clock and UART serial input.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_IO_H
#define GUI_HW_IO_H

/* ---- wall clock (taskbar tray) -----------------------------------------
 * One read-only MMIO page (clock.h) and the string last painted. The kernel
 * maps the Goldfish RTC here; nothing in this file writes it. */
static volatile uint32_t *const rtc_regs = (volatile uint32_t *)RTC_MMIO_UVA;
static char tray_clock[9] = CLOCK_NO_TIME;

static int clock_text_equal(const char *a, const char *b)
{
    int i;
    for (i = 0; i < 8; i++) /* bound: tray_clock capacity */
    {
        if (a[i] != b[i])
            return 0;
        if (a[i] == '\0')
            return 1;
    }
    return 1;
}

/* Re-read the wall clock; returns 1 when the painted text changed.
 *
 * A minute is the smallest unit the tray shows, so a poll that lands inside
 * the same minute returns 0 and the frame stays clean: the 6 s tick wake
 * costs one RTC read and no recomposite. An unusable sample paints
 * CLOCK_NO_TIME (clock.h) rather than a made-up time. */
static int tray_clock_sync(void)
{
    char buf[9];
    int i;

    if (!clock_format(buf, (int)sizeof(buf), clock_rtc_ns(rtc_regs)))
    {
        for (i = 0; i < 5; i++) /* bound: CLOCK_NO_TIME is 5 chars */
            buf[i] = CLOCK_NO_TIME[i];
        buf[5] = '\0';
    }
    if (clock_text_equal(buf, tray_clock))
        return 0;
    for (i = 0; i < 9; i++) /* bound: tray_clock capacity */
    {
        tray_clock[i] = buf[i];
        if (buf[i] == '\0')
            break;
    }
    return 1;
}

/* Open the UART's data-available interrupt. The kernel maps the page RW and
 * routes IRQ 10 to this thread; a stale byte left in the FIFO is dropped so
 * it cannot fabricate a phantom key at boot. */
static int serial_input_init(void)
{
    (void)serial_regs[UART_LSR];
    (void)serial_regs[UART_RBR];
    serial_regs[UART_IER] = UART_IER_RX;
    return 1;
}

/* Turn one serial byte into the same key event a virtio key produces.
 * Terminals send CR for Enter and DEL for Backspace; the line discipline
 * (TTY) expects the canonical control codes keycode_to_ascii() emits. */
static void gui_send_serial_key(uint8_t ch)
{
    if (ch == '\r')
        ch = '\n';
    else if (ch == 0x7Fu)
        ch = 0x08u;
    /* No marker here: this byte came from the UART, so a marker would echo
     * "GUI: KEY" into the very terminal the user is typing in and corrupt
     * the line. The console's own mirror/echo is the observable proof. */
    gui_send_key_event(0, (uint32_t)ch, 0u, 1u);
}

/* Drain every pending RX byte (bounded: a stuck LSR cannot spin forever). */
static void serial_input_drain(void)
{
    unsigned guard = 0;
    while ((serial_regs[UART_LSR] & UART_LSR_DR) && guard++ < 256u)
        gui_send_serial_key(serial_regs[UART_RBR]);
}

#endif /* GUI_HW_IO_H */
