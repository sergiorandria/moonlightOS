/*
 * gui_main_boot.h - display bind, desktop paint, input discovery and first frame bring-up.
 *
 * Verbatim split from gui_hw.c; included only inside gui_main in gui_hw.c. Not standalone: uses gui_main locals.
 */
#ifndef GUI_MAIN_BOOT_H
#define GUI_MAIN_BOOT_H

    u_log_dbg("GUI: thread 10 starting\n");

    /* 1. Bind the Bochs display (fail closed: assign BARs + VBE mode).
     * Without a programmed display there is no desktop to claim, so park
     * before painting and before the "desktop ready" marker. */
    if (!gui_bind_display())
        u_park();

    /* 2. Paint the desktop: flat background, the console window, shortcuts.
     * The console service fills its own client box when it starts. The
     * surface pool starts empty: every client window takes its surface
     * from surf_acquire at create and returns it via gui_surfaces_gc. */
    surf_pool_init(&surf_pool);
    desktop_paint();
    desktop_console_create();
    for (uint32_t i = 0; i < (uint32_t)ICON_N; i++) /* bound: ICON_N */
        desktop_icon_paint(i);
    frame_dirty = 1;

    u_puts("GUI: framebuffer initialised\n");

    /* 3. Discover VirtIO input devices */
    volatile uint32_t *kbd_mmio_ptr;
    volatile uint32_t *mouse_mmio_ptr;
    gui_find_input(&mouse_mmio_ptr, &kbd_mmio_ptr);

    /* kbd_ready / mouse_ready are file-scope: the tray's status widgets
     * report exactly these two bindings, so the bar cannot claim a device
     * the server did not bring up. */
    if (kbd_mmio_ptr)
    {
        kbd_ready = virtio_input_init(&kbd_ring, kbd_mmio_ptr, KBD_L1_INDEX);
        if (kbd_ready)
            u_puts("GUI: keyboard ready\n");
        else
            u_puts("GUI: keyboard init failed\n");
    }
    else
    {
        u_puts("GUI: no keyboard transport found\n");
    }

    if (mouse_mmio_ptr)
    {
        mouse_ready = virtio_input_init(&mouse_ring, mouse_mmio_ptr, MOUSE_L1_INDEX);
        if (mouse_ready)
            u_puts("GUI: mouse ready\n");
        else
            u_puts("GUI: mouse init failed\n");
    }
    else
    {
        u_puts("GUI: no mouse transport found\n");
    }

    /* Serial keyboard: the UART0 page is always wired by the kernel, so a
     * serial terminal (or the appliance's local VT) can type even when no
     * virtio-input device exists. */
    serial_kbd_ready = serial_input_init();
    u_log_dbg("GUI: serial input ready\n");

    kbd_modifiers_init(&kbd_mods);
    mouse_init(&mouse);

    /* First frame: client windows from the boot demo may already be queued,
     * but the desktop is visible now even before they arrive. The tray clock
     * is sampled here so the very first frame already carries the time. */
    (void)tray_clock_sync();
    /* Boot evidence: the tray's first sample, or CLOCK_NO_TIME when the RTC
     * page is not there (the gate in clock.h). */
    u_puts("GUI: tray clock ");
    u_puts(tray_clock);
    u_puts("\n");
    frame_dirty = 1;
    gui_present();
    u_puts("GUI: desktop ready\n");

#endif /* GUI_MAIN_BOOT_H */
