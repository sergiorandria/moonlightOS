/*
 * gui_main_present.h - composite, tray clock, deferred-present watchdog and self-test release.
 *
 * Verbatim split from gui_hw.c; included only inside gui_main in gui_hw.c. Not standalone: uses gui_main notify locals.
 */
#ifndef GUI_MAIN_PRESENT_H
#define GUI_MAIN_PRESENT_H

        /* One composite per wake: console paint marked terminal rows, or a
         * window call/raise marked the frame. The composite is always a full
         * recompose into the back frame plus a flip, and the pointer is part
         * of that frame - so motion marks the frame dirty rather than patching
         * the scanout buffer. Every event of this wake is already collapsed
         * into `mouse_moved`, so a burst of motion still costs one composite. */
        if (mouse_moved)
            frame_dirty = 1;
        /* Tray clock: the kernel's tick hands out CLOCK_IRQ_BIT once a second
         * even while the desktop is idle. Only a changed minute marks the
         * frame dirty, so an idle desktop costs one RTC read per second and
         * no composite. */
        if ((unsigned long)notify & CLOCK_IRQ_BIT)
        {
            if (tray_clock_sync())
                frame_dirty = 1;
            frd_tick();
        }

        /* A silent paint batch holds its composite until the COMPOSE that
         * ends it; the watchdog releases a batch whose app never finished. */
        if (defer_present && ++defer_quiet > DEFER_QUIET_MAX)
        {
            defer_present = 0;
            defer_quiet = 0;
        }
        if ((frame_dirty || dirty_y0 < dirty_y1) && !defer_present)
        {
            /* A self-test window exists: the frame is building, not showing.
             * The watchdog releases a desktop whose demo never finished, so
             * a broken self-test cannot leave the display frozen. */
            if (selftest_windows == 0)
                gui_present();
            else if (++selftest_quiet > SELFTEST_QUIET_MAX)
                selftest_windows = 0;
        }

#endif /* GUI_MAIN_PRESENT_H */
