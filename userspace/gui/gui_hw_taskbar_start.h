/*
 * gui_hw_taskbar_start.h - Start menu glyphs and panel painter.
 *
 * Verbatim split from gui_hw_taskbar.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_TASKBAR_START_H
#define GUI_HW_TASKBAR_START_H

/* Menu entry glyphs: a monitor for File System, a blue help tile for
 * Help and Support. Both are painted inside a CHROME_MENU_GLYPH box, so
 * the label column never shifts between rows. */
static void menu_glyph(uint32_t gx, uint32_t gy, int which)
{
    /* The 16x16 copy of the app's own icon, centred in the 20px row box, so
     * a menu entry can never show a different picture than the desktop
     * shortcut it opens. */
    /* Row index -> the icon of the window that row opens. Calculator and
     * Minesweeper have no desktop shortcut in this build, so they draw a
     * 16px mark of their own instead of borrowing another app's art. */
    switch (which)
    {
    case 0:
        icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, icon_mycomputer, 1);
        break;
    case 1: /* Browser: a blue globe (a page with a meridian ring) */
        lfb_fill(gx + 2u, gy + 2u, 16u, 16u, WIN98_DARK);
        lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_CLIENT_BG);
        lfb_fill(gx + 5u, gy + 3u, 10u, 1u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 5u, gy + 16u, 10u, 1u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 4u, gy + 5u, 1u, 9u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 15u, gy + 5u, 1u, 9u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 9u, gy + 4u, 1u, 11u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 5u, gy + 9u, 10u, 1u, WIN98_FLAG_BLUE);
        break;
    case 2:
        icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, icon_file, 1);
        break;
    case 3: /* Calculator: a grey body with a 3x3 key grid and a blank display */
        lfb_fill(gx + 3u, gy + 2u, 14u, 16u, WIN98_DARK);
        lfb_fill(gx + 4u, gy + 3u, 12u, 14u, WIN98_FACE);
        lfb_fill(gx + 5u, gy + 4u, 10u, 4u, WIN98_CLIENT_BG);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++)
                lfb_fill(gx + 5u + (uint32_t)c * 4u, gy + 10u + (uint32_t)r * 2u, 3u, 1u,
                         WIN98_SHADOW);
        break;
    case 4: /* Minesweeper: the mine blob on the face grey */
        lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_FACE);
        lfb_fill(gx + 6u, gy + 6u, 8u, 8u, WIN98_DARK);
        lfb_fill(gx + 7u, gy + 5u, 6u, 10u, WIN98_DARK);
        lfb_fill(gx + 8u, gy + 8u, 2u, 2u, WIN98_HI);
        break;
    case 5: /* Paint: a white sheet with four colour dots and a brush */
        lfb_fill(gx + 2u, gy + 3u, 15u, 13u, WIN98_DARK);
        lfb_fill(gx + 3u, gy + 4u, 13u, 11u, WIN98_CLIENT_BG);
        lfb_fill(gx + 5u, gy + 6u, 3u, 3u, WIN98_FLAG_RED);
        lfb_fill(gx + 10u, gy + 6u, 3u, 3u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 5u, gy + 10u, 3u, 3u, WIN98_FLAG_GREEN);
        lfb_fill(gx + 10u, gy + 10u, 3u, 3u, WIN98_FLAG_YELLOW);
        for (int k = 0; k < 5; k++)
            lfb_fill(gx + 12u + (uint32_t)k, gy + 14u - (uint32_t)k, 2u, 1u, WIN98_DARK);
        break;
    case 6: /* Solitaire: a navy card back with a red pip */
        lfb_fill(gx + 3u, gy + 2u, 12u, 16u, WIN98_DARK);
        lfb_fill(gx + 4u, gy + 3u, 10u, 14u, WIN98_CLIENT_BG);
        lfb_fill(gx + 5u, gy + 4u, 8u, 12u, WIN98_TITLE);
        lfb_fill(gx + 7u, gy + 7u, 4u, 4u, WIN98_FLAG_RED);
        lfb_fill(gx + 8u, gy + 6u, 2u, 1u, WIN98_FLAG_RED);
        break;
    case 7: /* Character Map: a 4x3 glyph grid on a white sheet */
        lfb_fill(gx + 2u, gy + 2u, 16u, 16u, WIN98_DARK);
        lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_CLIENT_BG);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++)
                lfb_fill(gx + 5u + (uint32_t)c * 3u, gy + 5u + (uint32_t)r * 4u, 1u, 2u,
                         WIN98_TEXT);
        lfb_fill(gx + 5u, gy + 10u, 1u, 2u, WIN98_SELECT);
        break;
    default:
        icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, icon_bin, 1);
        break;
    }
}

/* Start menu: a grey panel under a ramped title band, one band per row, and
 * a grey footer with the dismissal hint. The hover fill comes from
 * chrome_menu_hit() - the same geometry a click uses. */
/* A 16x16 "window with a prompt" mark for the Run row. It deliberately does
 * not reuse an app's icon: this row opens a text box, not an application. */
static void run_glyph(uint32_t gx, uint32_t gy)
{
    lfb_fill(gx + 2u, gy + 2u, 16u, 16u, WIN98_DARK);
    lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_CLIENT_BG);
    glyph_span((uint32_t *)lfb, FB_WIDTH, gx + 6u, gy + 4u, '>', 1u, WIN98_TEXT, 0);
}

static void lfb_start_panel(int hover)
{
    uint32_t px = 2u, py = chrome_panel_y();
    uint32_t r;
    static const char *const labels[CHROME_MENU_N] = {
        "File System", "Browser", "Text Editor", "Calculator", "Minesweeper",
        "Paint", "Solitaire", "Character Map", "Trash", "Run...",
        "Restart", "Turn Off Computer"};

    lfb_fill(px, py, (uint32_t)CHROME_PANEL_W, (uint32_t)CHROME_PANEL_H, WIN98_FACE);
    lfb_title_band(px + 1u, py + 1u, (uint32_t)CHROME_PANEL_W - 2u,
                   (uint32_t)CHROME_PANEL_HEAD - 2u);
    ink_text((uint32_t *)lfb, FB_WIDTH, px + 6u, py + 3u, "MoonlightOS v2", 14u, WIN98_TITLE_FG, 1);
    /* 98 puts a hairline above the shutdown block; it has no icon column. */
    lfb_fill(px + 3u, chrome_menu_row_y((uint32_t)CHROME_MENU_LIFE) - 3u,
             (uint32_t)CHROME_PANEL_W - 6u, 1u, WIN98_SHADOW);

    for (r = 0; r < (uint32_t)CHROME_MENU_N; r++) /* bound: CHROME_MENU_N */
    {
        uint32_t ry = chrome_menu_row_y(r);
        uint32_t ty = ry + chrome_text_y((uint32_t)CHROME_MENU_ROW_H, (uint32_t)FONT_H);
        int hot = ((int)r == hover);
        if (hot)
            lfb_fill(px + 3u, ry, (uint32_t)CHROME_PANEL_W - 6u, (uint32_t)CHROME_MENU_ROW_H,
                     WIN98_SELECT);
        if (chrome_menu_is_app(r))
            menu_glyph(px + (uint32_t)CHROME_MENU_GLYPH_X,
                       ry + ((uint32_t)CHROME_MENU_ROW_H - (uint32_t)CHROME_MENU_GLYPH) / 2u, (int)r);
        else if (chrome_menu_action(r) == CHROME_MENU_ACT_RUN)
            run_glyph(px + (uint32_t)CHROME_MENU_GLYPH_X,
                      ry + ((uint32_t)CHROME_MENU_ROW_H - (uint32_t)CHROME_MENU_GLYPH) / 2u);
        ink_text((uint32_t *)lfb, FB_WIDTH, px + (uint32_t)CHROME_MENU_TEXT_X, ty, labels[r], 19u,
                 hot ? WIN98_SELECT_FG : WIN98_TEXT, 0);
    }

    lfb_fill(px + 3u, chrome_menu_foot_y() - 8u, (uint32_t)CHROME_PANEL_W - 6u, 1u, WIN98_SHADOW);
    ink_text((uint32_t *)lfb, FB_WIDTH, px + 6u,
             chrome_menu_foot_y() + chrome_text_y((uint32_t)CHROME_MENU_FOOT_H, (uint32_t)FONT_H),
             "Click outside to close", 22u, WIN98_TEXT, 0);
    /* 2px raised edge closes the panel, so it reads as a floating window. */
    lfb_bevel(px, py, (uint32_t)CHROME_PANEL_W, (uint32_t)CHROME_PANEL_H, 1);
}

#endif /* GUI_HW_TASKBAR_START_H */
