/*
 * gui_hw_wm_rpc.h - window-manager RPC dispatch.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_WM_RPC_H
#define GUI_HW_WM_RPC_H

/* One window call: authorize by ownership, then paint. The reply is the
 * window id for WM_CREATE and a status for every other call. */
static void gui_window_rpc(uint32_t tag, uint32_t id, const uint64_t *m,
                           unsigned long sender, int silent)
{
    wm_info_t wi;
    uint32_t w1 = gui_rw(m, 8), w2 = gui_rw(m, 16), w3 = gui_rw(m, 24);

    if (tag == GUI_RPC_WM_CREATE)
    {
        uint32_t xy = w1, wh = w2;
        int menubar = (w3 & GUI_WM_MENUBAR) != 0u;
        uint32_t cw = wm_client_w(wh >> 16), ch = wm_client_h_menu(wh & 0xFFFFu, menubar);
        if (id == GUI_WM_ANY_ID)
            id = (uint32_t)wm_alloc_id();
        /* The client size must be legal and fit the arena pool (S4h: the
         * surface is allocated for exactly this client, so a create the
         * arena cannot hold is denied before any window exists). A menu
         * band is non-client height, already subtracted into ch above; an
         * app's client size never grows with its menu. The console is
         * server-only (no surface) and never reaches this RPC path. */
        if (id == GUI_WM_ANY_ID || id == WM_CONSOLE_ID ||
            !surf_window_ok(id, cw, ch) ||
            surf_acquire(id, cw, ch) != 0)
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        if (wm_create_owned(id, xy >> 16, xy & 0xFFFFu, wh >> 16, wh & 0xFFFFu,
                            (uint8_t)sender) != 0 ||
            wm_get(id, &wi) != 0)
        {
            surf_pool_free(&surf_pool, id); /* create refused: hand RAM back */
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        (void)wm_set_menubar(id, menubar);
        wi.menubar = menubar ? 1u : 0u;
        menu_forget(id);
        {
            app_slot_t *s = app_by_tid(sender);
            if (s != 0)
            {
                /* A recycled compartment may still own the window of a
                 * previous life that died without a close event. Only this
                 * tid's FIRST create after a spawn may say so, and reaping
                 * here cannot race the child's first create. The app's own
                 * later creates keep their earlier windows. */
                if (s->fresh)
                {
                    s->fresh = 0;
                    (void)wm_destroy_owned_except((uint8_t)sender, id);
                    gui_surfaces_gc(); /* reaped windows give their RAM back */
                }
                if (s->win == APP_WIN_NONE)
                    s->win = id;
            }
        }
        /* Neutral default: the arena is not guaranteed zero on reuse. */
        wm_paint_color[id] = 0x00303030u;
        surf_fill_rect(id, 0, 0, wm_client_w(wi.w), win_client_h(&wi),
                       wm_paint_color[id]);
        /* Thread 0 is the compositor self-test, not an app: its windows must
         * not reach the screen (see selftest_windows). */
        if (sender == 0u && selftest_windows < WM_N)
        {
            selftest_windows++;
            selftest_quiet = 0;
        }
        /* A reaped window must not leave its menu (or an open popup) behind:
         * drop the model of every id the desktop no longer holds. */
        {
            uint32_t k;
            wm_info_t t;
            for (k = 0; k < (uint32_t)WM_N; k++) /* bound: WM_N */
                if (wm_get(k, &t) != 0)
                    menu_forget(k);
        }
        frame_dirty = 1;
        window_reply(sender, (long)id, silent);
        return;
    }

    if (tag == GUI_RPC_COMPOSE)
    {
        int visible = wm_compose();
        static int announced;
        frame_dirty = 1;
        if (visible > 0 && !announced)
        {
            /* One line, once: proves a client created a window, the server
             * stored it and the compositor counted it. */
            u_puts("GUI: composed ok\n");
            announced = 1;
        }
        window_reply(sender, GUI_R_OK, silent);
        return;
    }

    if (wm_get(id, &wi) != 0)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    /* Every other call names a window and must come from its owner. This is
     * the whole isolation story: an app can only paint its own surface. */
    if (wm_owner(id) != (int)sender)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }

    if (tag == GUI_RPC_WM_DESTROY)
    {
        if (wm_destroy(id) != 0)
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        wm_paint_color[id] = 0x00303030u;
        menu_forget(id);
        gui_surfaces_gc(); /* the destroyed window's surface is free again */
        if (mbox_open && mbox_win == id)
        {
            mbox_open = 0;
            mbox_len = 0u;
            mbox_text[0] = '\0';
            mbox_owner = 0;
        }
        fdlg_cancel_for(id); /* its owner's dialog dies with the window */
        app_window_gone(sender); /* the ownership check above made it the owner */
        if (sender == 0u && selftest_windows > 0)
        {
            selftest_windows--;
            if (selftest_windows == 0)
                selftest_quiet = 0;
        }
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_MENU)
    {
        if (!wi.menubar || menu_store(&menus[id], (uint32_t)w1, gui_rq(m, 16),
                                      gui_rq(m, 24)) != 0)
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        /* Model state, not pixels: the band is composed from menus[] on the
         * next present. A menu is declared in WM_CREATE's wake, before the
         * app's first paint, so the whole bar and client appear in one frame
         * instead of one composite per record. */
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_MSG)
    {
        mbox_chunk(id, (uint32_t)w1, gui_rq(m, 16), gui_rq(m, 24), sender, silent);
    }
    else if (tag == GUI_RPC_WM_FILL)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t w = (w2 >> 10) & 0x3FFu, h = w2 & 0x3FFu;
        if (!surf_fill_ok(id, wm_client_w(wi.w), win_client_h(&wi), x, y, w, h))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_fill_rect(id, x, y, w, h, GUI_RGB12_EXPAND(w2 >> 20));
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_COLOR)
    {
        wm_paint_color[id] = w1 & 0x00FFFFFFu;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_RECT)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t w = w2 >> 16, h = w2 & 0xFFFFu;
        if (!surf_fill_ok(id, wm_client_w(wi.w), win_client_h(&wi), x, y, w, h))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_fill_rect(id, x, y, w, h, wm_paint_color[id]);
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_PAINT)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t w = w2 >> 16, h = w2 & 0xFFFFu;
        if (!surf_fill_ok(id, wm_client_w(wi.w), win_client_h(&wi), x, y, w, h))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_fill_rect(id, x, y, w, h, w3 & 0x00FFFFFFu);
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_TEXT)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t len = (w2 >> 16) & 0xFFu, bg = (w2 >> 8) & 0xFu, fg = w2 & 0xFu;
        char buf[4];
        uint32_t i;
        if (len > 4u)
            len = 4u;
        for (i = 0; i < len; i++) /* bound: 4 */
            buf[i] = (char)(w3 >> (8u * i));
        if (x + ui_text_n_w(buf, len) > wm_client_w(wi.w) ||
            y + (uint32_t)FONT_H > win_client_h(&wi))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_text_run(id, x, y, buf, len, gui_palette[fg], gui_palette[bg]);
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_TEXT_RGB)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t len = (w2 >> 24) & 0xFFu, fg = w2 & 0x00FFFFFFu;
        char buf[4];
        uint32_t i;
        if (len > 4u)
            len = 4u;
        for (i = 0; i < len; i++) /* bound: 4 */
            buf[i] = (char)(w3 >> (8u * i));
        if (x + ui_text_n_w(buf, len) > wm_client_w(wi.w) ||
            y + (uint32_t)FONT_H > win_client_h(&wi))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_text_run_rgb(id, x, y, buf, len, fg);
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_RAISE)
    {
        int okay = wm_raise(id) == 0;
        if (okay)
        {
            /* Raising is the app asking for the user's attention - the Files
             * app raises the window a role maps to - so it also takes the
             * keyboard, exactly like a click on its title bar. */
            (void)wm_set_focus((int)id);
            frame_dirty = 1;
        }
        window_reply(sender, okay ? GUI_R_OK : GUI_R_DENY, silent);
    }
    else if (tag == GUI_RPC_WM_TITLE)
    {
        int okay = wm_set_title(id, w1, w2) == 0;
        if (okay)
            frame_dirty = 1;
        window_reply(sender, okay ? GUI_R_OK : GUI_R_DENY, silent);
    }
    else if (tag == GUI_RPC_WM_RESIZE)
    {
        gui_window_resize(id, (uint32_t)(w1 >> 16), (uint32_t)(w1 & 0xFFFFu),
                          sender, silent);
    }
    else if (tag == GUI_RPC_CLIP_SET)
    {
        clip_chunk(w1, gui_rq(m, 16), gui_rq(m, 24), sender, silent);
    }
    else if (tag == GUI_RPC_CLIP_GET)
    {
        clip_get(w1, sender, silent);
    }
    else if (tag == GUI_RPC_FILEDLG)
    {
        if (chrome_win_modal_open())
            window_reply(sender, GUI_R_DENY, silent);
        else
        {
            fdlg_begin(w1 & 0xFFu, id, sender);
            window_reply(sender, GUI_R_OK, silent);
        }
    }
    else if (tag == GUI_RPC_FILEDLG_GET)
    {
        fdlg_get(w1, sender, silent);
    }
    else if (tag == GUI_RPC_FILE_READ)
    {
        frd_chunk(w1, gui_rq(m, 16), gui_rq(m, 24), id, sender, silent);
    }
    else if (tag == GUI_RPC_FILE_READ_GET)
    {
        frd_get(w1, sender, silent);
    }
    else
    {
        window_reply(sender, GUI_R_DENY, silent);
    }
}

/* Paint one console render RPC or one window-manager call. Tag shapes:
 * display.h (client calls) and ipc_protocol.h (console, 0x200x). Unknown
 * tags drop without a reply, which only a misbehaving sender can trigger. */
static void gui_rpc_dispatch(const uint64_t *m, unsigned long sender)
{
    uint64_t w0 = m[0];
    uint32_t tag = GUI_RPC_TAG(w0);
    uint32_t id = GUI_RPC_ID(w0);
    int silent = (tag & GUI_RPC_SILENT) != 0u;
    tag &= ~GUI_RPC_SILENT;
    /* A replying call ends any silent batch: it is the client's barrier.
     * DRAIN is the exception - it orders the paints already sent but keeps
     * the frame deferred, so only the COMPOSE that ends a repaint shows. */
    if (!silent && tag != GUI_RPC_DRAIN)
    {
        defer_present = 0;
        defer_quiet = 0;
    }
    /* Only paints may be silent: a silent CREATE would leave the client
     * waiting for the id it cannot get, so the flag is ignored there. */
    if (tag != GUI_RPC_WM_FILL && tag != GUI_RPC_WM_TEXT &&
        tag != GUI_RPC_WM_COLOR && tag != GUI_RPC_WM_RECT &&
        tag != GUI_RPC_WM_PAINT && tag != GUI_RPC_WM_TEXT_RGB)
        silent = 0;
    if (silent)
        defer_present = 1;
    if (tag == 0x2001u) /* MSG_CONSOLE_FILL: the console's own client box */
    {
        uint32_t fx = gui_rw(m, 8), fy = gui_rw(m, 12);
        uint32_t fw = gui_rw(m, 16), fh = gui_rw(m, 20);
        con_bg = gui_rw(m, 24) & 0x00FFFFFFu;
        con_fill(fx, fy, fw, fh, con_bg);
        /* Any console clear wipes the cursor underline: drop the tracking
         * so the next CURSOR does not erase a stale position over it. */
        last_cur_x = 0xFFFFFFFFu;
    }
    else if (tag == 0x2002u) /* MSG_CONSOLE_SCROLL: box lines */
    {
        uint32_t n = gui_rw(m, 8);
        if (n > (uint32_t)CONSOLE_GRID_ROWS)
            n = (uint32_t)CONSOLE_GRID_ROWS;
        con_scroll_n(n);
        /* Pixels (including the old cursor underline) moved up: follow the
         * tracking so the next erase hits the scrolled position. A cursor
         * that scrolled off the top invalidates. */
        if (last_cur_x != 0xFFFFFFFFu)
        {
            if (last_cur_y < n)
                last_cur_x = 0xFFFFFFFFu;
            else
                last_cur_y -= n;
        }
    }
    else if (tag == 0x2003u) /* MSG_CONSOLE_CURSOR */
    {
        if (gui_rw(m, 16))
            con_cursor_at(gui_rw(m, 8), gui_rw(m, 12));
        else
            con_cursor_erase(); /* hidden: erase the old underline */
    }
    else if (tag == 0x2005u) /* MSG_CONSOLE_PUTS: row run, xy=(x<<16)|y */
    {
        uint32_t xy = gui_rw(m, 8), lenpal = gui_rw(m, 12);
        uint32_t x = (xy >> 16) & 0xFFFFu, y = xy & 0xFFFFu;
        uint32_t len = lenpal & 0xFFu, pal = (lenpal >> 8) & 0xFFFFu;
        uint32_t fg = gui_palette[pal & 0xFu];
        uint32_t bg = gui_palette[(pal >> 4) & 0xFu];
        const uint8_t *b = (const uint8_t *)m + 16;
        uint32_t i;
        if (len > 16)
            len = 16;
        if (y >= (uint32_t)CONSOLE_GRID_ROWS)
            return;
        for (i = 0; i < len; i++)
        {
            if (x + i >= (uint32_t)CONSOLE_GRID_COLS)
                break;
            con_glyph((char)b[i], x + i, y, fg, bg);
        }
        /* The run end is the cursor: drawing it here saves one CURSOR
         * RPC per chunk on the hot path (explicit CURSOR still covers
         * jumps, switches, and repaints). */
        con_cursor_at(x + len, y);
    }
    else if (tag == GUI_RPC_DRAIN)
    {
        /* The client hit its ASEND-queue watermark mid-repaint. Replying
         * proves the earlier paints are applied, so it may keep going, and
         * resetting the watchdog keeps a long repaint deferred. The frame is
         * still not presented until COMPOSE. */
        defer_quiet = 0;
        window_reply(sender, GUI_R_OK, 0);
    }
    else if (tag >= GUI_RPC_FILL && tag <= GUI_RPC_WM_MSG)
    {
        gui_window_rpc(tag, id, m, sender, silent);
    }
    /* Unknown tags drop silently. Tags 0x2000 (PUTC) and 0x2004 (CLEAR)
     * were retired with their only senders: console output now goes out as
     * PUTS runs and FILL rectangles. */
}

#endif /* GUI_HW_WM_RPC_H */
