/*
 * gui_hw_wm.h - window resize, maximize and surface copy helpers.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_WM_H
#define GUI_HW_WM_H

/* Copy the top-left cols x rows overlap between two live surfaces. Strides
 * are taken from the pool, so callers pass the copy size, not geometry. */
static void surf_copy_overlap(uint32_t dst, uint32_t src, uint32_t cols, uint32_t rows)
{
    uint32_t *d = surf_base(dst);
    const uint32_t *s = surf_base(src);
    uint32_t ds = surf_stride(dst);
    uint32_t ss = surf_stride(src);
    uint32_t r, c;
    if (!d || !s || ds == 0u || ss == 0u)
        return;
    if (cols > ds)
        cols = ds;
    if (cols > ss)
        cols = ss;
    for (r = 0; r < rows; r++) /* bound: SURF_MAX_H */
        for (c = 0; c < cols; c++) /* bound: SURF_MAX_W */
            d[r * ds + c] = s[r * ss + c];
}

/* Give a window a new outer rect and reallocate its client surface. The
 * caller has already checked the placement; this owns the RAM side: a new
 * client that does not fit is refused before anything changes, and the old
 * surface is handed back if the compositor rejects the rect. The old
 * pixels are preserved across the reallocation when the temp slot can hold
 * them (the common case): stash them aside, free/alloc, copy the overlap
 * back, and clear only the newly exposed strips — so a Paint drawing, or
 * the console's text, survives a drag. When the temp alloc fails the new
 * client is cleared whole, exactly as a refused preserve must be. Clear
 * colour is the page colour, except the console whose paper is con_bg.
 * Then the owner gets GUI_EV_SIZE. 0 on success, -1 when nothing changed. */
static int gui_window_apply_rect(uint32_t id, uint32_t x, uint32_t y,
                                 uint32_t w, uint32_t h)
{
    wm_info_t wi;
    uint32_t cw, ch, old_w, old_h, clear_rgb;
    int preserved;

    if (wm_get(id, &wi) != 0)
        return -1;
    if (!wm_place_ok_for(id, x, y, w, h))
        return -1;
    cw = wm_client_w(w);
    ch = wm_client_h_menu(h, wi.menubar);
    if (!surf_wh_ok((cw << 16) | ch))
        return -1;
    old_w = surf_pool_w(&surf_pool, id);
    old_h = surf_pool_h(&surf_pool, id);
    if (old_w == 0u || old_h == 0u)
        return -1; /* a client window without a surface is corrupt */
    /* A larger client is checked before the free: the pool must hold it on
     * top of everything else. A smaller one always fits the block it is
     * about to release, so free/alloc never strands the window. */
    if ((uint64_t)cw * (uint64_t)ch > (uint64_t)old_w * (uint64_t)old_h &&
        !surf_pool_fit(&surf_pool, cw, ch))
        return -1;
    clear_rgb = (id == (uint32_t)WM_CONSOLE_ID) ? con_bg : WIN98_CLIENT_BG;
    /* Stash the old pixels in the temp slot before the free. Failure only
     * costs the preserve, never the resize. */
    preserved = surf_pool_alloc(&surf_pool, SURF_TMP_ID, old_w, old_h) == 0;
    if (preserved)
        surf_copy_overlap(SURF_TMP_ID, id, old_w, old_h);
    surf_pool_free(&surf_pool, id);
    if (surf_pool_alloc(&surf_pool, id, cw, ch) != 0)
    {
        if (surf_pool_alloc(&surf_pool, id, old_w, old_h) == 0 && preserved)
            surf_copy_overlap(id, SURF_TMP_ID, old_w, old_h);
        if (preserved)
            surf_pool_free(&surf_pool, SURF_TMP_ID);
        return -1; /* rollback above */
    }
    if (wm_resize(id, x, y, w, h) != 0)
    {
        surf_pool_free(&surf_pool, id);
        if (surf_pool_alloc(&surf_pool, id, old_w, old_h) == 0 && preserved)
            surf_copy_overlap(id, SURF_TMP_ID, old_w, old_h);
        if (preserved)
            surf_pool_free(&surf_pool, SURF_TMP_ID);
        return -1;
    }
    /* A plain resize ends any maximized state (98 unmaximizes on a move);
     * the toggle path re-marks it via wm_commit_maximize when it wants it. */
    (void)wm_set_maximized(id, 0);
    if (preserved)
    {
        uint32_t cols = cw < old_w ? cw : old_w;
        uint32_t rows = ch < old_h ? ch : old_h;
        surf_copy_overlap(id, SURF_TMP_ID, cols, rows);
        surf_pool_free(&surf_pool, SURF_TMP_ID);
        /* Only the newly exposed strips take the clear colour: the right
         * strip (full new height) and the bottom strip (preserved width). */
        if (cw > old_w)
            surf_fill_rect(id, old_w, 0, cw - old_w, ch, clear_rgb);
        if (ch > old_h)
            surf_fill_rect(id, 0, old_h, cols, ch - old_h, clear_rgb);
    }
    else
        surf_fill_rect(id, 0, 0, cw, ch, clear_rgb);
    frame_dirty = 1;
    gui_resize_notify(id);
    if (!preserved)
    {
        /* The resize fell back to a cleared surface: the preserved pixels
         * the app may be relying on (Paint's drawing) are gone, so ask for
         * a full repaint in the WM_PAINT shape, after the size landed. */
        if (id != (uint32_t)WM_CONSOLE_ID)
            gui_send_event((unsigned long)wm_owner(id), GUI_EV_PAINT, id, 0u, 0u);
    }
    return 0;
}

/* WM_RESIZE: the client asks for a new CLIENT size. Clamp it to the frame
 * minimums and the work-area caps, fit the resulting outer rect back inside
 * the frame, then let gui_window_apply_rect own the surface. The reply is
 * the granted client size packed cw<<16|ch, or GUI_R_DENY when the pool
 * cannot grant it (the window keeps its current size). The console takes
 * part like any window now that its client is a pool surface. */
static void gui_window_resize(uint32_t id, uint32_t req_cw, uint32_t req_ch,
                              unsigned long sender, int silent)
{
    wm_info_t wi;
    uint32_t band, cw, ch, x, y, w, h;

    if (wm_get(id, &wi) != 0)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    band = (uint32_t)WM_CHROME_H +
           (wi.menubar ? (uint32_t)CHROME_MENUBAR_H : 0u);
    cw = req_cw;
    if (cw < (uint32_t)WM_MIN_W - 2u * (uint32_t)CHROME_BORDER)
        cw = (uint32_t)WM_MIN_W - 2u * (uint32_t)CHROME_BORDER;
    if (cw > (uint32_t)WM_MAX_W - 2u * (uint32_t)CHROME_BORDER)
        cw = (uint32_t)WM_MAX_W - 2u * (uint32_t)CHROME_BORDER;
    ch = req_ch;
    if (ch < (uint32_t)WM_MIN_H - band)
        ch = (uint32_t)WM_MIN_H - band;
    if (ch > (uint32_t)WM_MAX_H - band)
        ch = (uint32_t)WM_MAX_H - band;
    x = wi.x;
    y = wi.y;
    w = cw + 2u * (uint32_t)CHROME_BORDER;
    h = ch + band;
    if (!wm_fit_rect(&x, &y, w, h) ||
        gui_window_apply_rect(id, x, y, w, h) != 0)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    window_reply(sender, (long)((cw << 16) | ch), silent);
}

/* Maximize toggle: the caption button and caption double-click land here.
 * The target rect is the whole work area (or the saved restore rect);
 * apply_rect owns the surface, and only a granted rect commits the flag,
 * so a pool refusal leaves the window exactly as it was. Returns the new
 * maximized state (1/0), or -1 when nothing changed. */
static int gui_window_toggle_maximize(uint32_t id)
{
    wm_info_t wi;
    uint32_t x, y, w, h;

    if (wm_get(id, &wi) != 0)
        return -1;
    if (wm_maximize_target(id, &x, &y, &w, &h) != 0)
        return -1;
    if (gui_window_apply_rect(id, x, y, w, h) != 0)
        return -1;
    (void)wm_commit_maximize(id, &wi);
    wm_raise(id);
    return wi.maximized ? 0 : 1;
}

#endif /* GUI_HW_WM_H */
