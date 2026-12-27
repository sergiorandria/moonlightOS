/*
 * gui_hw_rpc_dispatch.h - top-level GUI RPC tag dispatch.
 *
 * Verbatim split from gui_hw_wm_rpc.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_RPC_DISPATCH_H
#define GUI_HW_RPC_DISPATCH_H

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

#endif /* GUI_HW_RPC_DISPATCH_H */
