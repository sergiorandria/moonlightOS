/*
 * browser_paint.h - toolbar, address field, page and status painting.
 *
 * Verbatim split from apps/browser/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares browser state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_BROWSER_PAINT_H
#define APPS_BROWSER_PAINT_H

static void paint_all(void)
{
    uint32_t r, cw, rows, status_y, ind_x, addr_w;
    char status[64];
    char ind[16];

    cw = app.cw;
    rows = br_page_rows();
    status_y = br_status_y();

    app_fill(&app, 0, 0, cw, app.ch, WIN98_FACE);
    app_fill(&app, 0, 0, cw, BR_TOOLBAR_H, WIN98_FACE);
    app_fill(&app, 0, BR_TOOLBAR_H - 1u, cw, 1u, WIN98_SHADOW);

    app_button(&app, 4u, 3u, 34u, 21u, "Back", br.hist_n > 0u);
    app_button(&app, 40u, 3u, 38u, 21u, "Home", 1);
    app_button(&app, 80u, 3u, 40u, 21u, "Reload", br.url_len > 0u);
    app_button(&app, 122u, 3u, 26u, 21u, "Go", br.url_len > 0u);

    /* Address field: sunken white box, tail of the URL when it is longer
     * than the field so the caret end (the edit point) is always visible.
     * A URL the user has not typed yet is shown selected, because the next
     * keystroke replaces it. A narrow client drops the field entirely; the
     * buttons keep their own geometry. */
    addr_w = cw > 154u ? cw - 154u : 0u;
    if (addr_w > 0u)
    {
        const char *show = br.url;
        if (br.url_len > 28u)
            show = br.url + br.url_len - 28u;
        app_fill(&app, 150u, 3u, addr_w, 21u, WIN98_CLIENT_BG);
        app_bevel(&app, 150u, 3u, addr_w, 21u, 0);
        if (br_addr_sel && br.url_len > 0u)
        {
            if (addr_w > 4u)
                app_fill(&app, 152u, 5u, addr_w - 4u, 16u, WIN98_SELECT);
            app_text(&app, 154u, 5u, show, addr_w > 4u ? addr_w - 4u : 0u,
                     WIN98_SELECT_FG);
        }
        else
            app_text(&app, 154u, 5u, show, addr_w > 4u ? addr_w - 4u : 0u,
                     WIN98_TEXT);
    }

    /* The page: white paper, one fixed 8x16 cell per character. */
    app_fill(&app, 0, BR_TOOLBAR_H, cw, status_y - BR_TOOLBAR_H, WIN98_CLIENT_BG);
    for (r = 0; r < rows; r++) /* bound: br_page_rows() */
    {
        const char *ln = br_line(&br, (uint16_t)r);
        if (!ln)
            break;
        app_text_grid(&app, BR_TEXT_X, BR_TEXT_Y + r * 16u, ln, br_line_len(&br, (uint16_t)r), WIN98_TEXT);
    }

    /* Status strip: the tunnel state on the left, scroll position right. */
    app_fill(&app, 0, status_y, cw, BR_STATUS_H, WIN98_FACE);
    app_fill(&app, 0, status_y, cw, 1u, WIN98_SHADOW);
    br_status_text(status, sizeof(status));
    ind_x = cw > 62u ? cw - 62u : 0u;
    app_text(&app, 6u, status_y + 3u, status,
             ind_x > 12u ? ind_x - 12u : 0u, WIN98_TEXT);
    {
        uint32_t n = ui_num_str((uint32_t)br.scroll + 1u, ind);
        if (n + 1u < sizeof(ind))
        {
            ind[n++] = '/';
            n += ui_num_str((uint32_t)br.nlines, ind + n);
            ind[n] = '\0';
        }
        /* nlines can reach BR_MAX_LINES (3 digits), so leave room for
         * "999/999": 34 px showed only four glyphs ("1/150" read "1/15"). */
        if (ind_x > 0u)
            app_text(&app, ind_x, status_y + 3u, ind, 56u, WIN98_TEXT_DIS);
    }
    app_sync(&app);
}

#endif /* APPS_BROWSER_PAINT_H */
