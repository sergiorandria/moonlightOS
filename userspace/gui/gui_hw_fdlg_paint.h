/*
 * gui_hw_fdlg_paint.h - common file dialog painter.
 *
 * Verbatim split from gui_hw_modals.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_FDLG_PAINT_H
#define GUI_HW_FDLG_PAINT_H

static void lfb_fdlg(void)
{
    uint32_t x = chrome_fdlg_x(), y = chrome_fdlg_y();
    uint32_t lx = chrome_fdlg_list_x(), ly = chrome_fdlg_list_y();
    uint32_t lw = chrome_fdlg_list_w(), lh = chrome_fdlg_list_h();
    uint32_t fy = chrome_fdlg_field_y(), by = chrome_fdlg_btn_y();
    uint32_t count = ex_child_count(&fdlg_ex, fdlg_ex.folder);
    uint32_t r;

    lfb_fill(x, y, (uint32_t)CHROME_FDLG_W, (uint32_t)CHROME_FDLG_H, WIN98_FACE);
    lfb_title_band(x + 1u, y + 1u, (uint32_t)CHROME_FDLG_W - 2u, (uint32_t)CHROME_H - 2u);
    if (fdlg_mode == GUI_FDLG_SAVE)
        ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, "Save As", 7u, WIN98_TITLE_FG, 1);
    else
        ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, "Open", 4u, WIN98_TITLE_FG, 1);

    /* Folder list: sunken white box, one 20px row per live child. */
    lfb_fill(lx, ly, lw, lh, WIN98_CLIENT_BG);
    lfb_bevel(lx, ly, lw, lh, 0);
    for (r = 0; r < count && r < (uint32_t)CHROME_FDLG_ROWS; r++) /* bound: FDLG_ROWS */
    {
        uint32_t id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, r);
        uint32_t ry = ly + r * CHROME_FDLG_ROW_H;
        const char *nm = ex_name(id);
        const char *tp = ex_type_name(id);
        uint32_t tl = 0, ty2 = 0;
        int sel = (int)r == fdlg_sel;
        if (sel)
            lfb_fill(lx + 1u, ry + 1u, lw - 2u, CHROME_FDLG_ROW_H - 2u, WIN98_SELECT);
        while (nm[tl] != '\0' && tl < 24u) /* bound: 24 */
            tl++;
        while (tp[ty2] != '\0' && ty2 < 12u) /* bound: 12 */
            ty2++;
        ink_text((uint32_t *)lfb, FB_WIDTH, lx + 6u, ry + 2u, nm, tl,
                 sel ? WIN98_SELECT_FG : WIN98_TEXT, 0);
        ink_text((uint32_t *)lfb, FB_WIDTH, lx + 240u, ry + 2u, tp, ty2,
                 sel ? WIN98_SELECT_FG : WIN98_TEXT, 0);
    }

    /* Up button + "Name:" label + sunken field with caret. */
    lfb_fill(chrome_fdlg_up_x(), fy, CHROME_FDLG_UP_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
    lfb_bevel(chrome_fdlg_up_x(), fy, CHROME_FDLG_UP_W, (uint32_t)CHROME_RUN_BTN_H, 1);
    ink_text((uint32_t *)lfb, FB_WIDTH, chrome_fdlg_up_x() + 12u, fy + 3u, "Up", 2u, WIN98_TEXT, 0);
    ink_text((uint32_t *)lfb, FB_WIDTH, chrome_fdlg_up_x() + CHROME_FDLG_UP_W + 6u, fy + 3u,
             "Name:", 5u, WIN98_TEXT, 0);
    lfb_fill(chrome_fdlg_field_x(), fy, chrome_fdlg_field_w(), (uint32_t)CHROME_RUN_BTN_H,
             WIN98_CLIENT_BG);
    lfb_bevel(chrome_fdlg_field_x(), fy, chrome_fdlg_field_w(), (uint32_t)CHROME_RUN_BTN_H, 0);
    ink_text((uint32_t *)lfb, FB_WIDTH, chrome_fdlg_field_x() + 4u, fy + 3u, fdlg_name, fdlg_len,
             WIN98_TEXT, 0);
    lfb_fill(chrome_fdlg_field_x() + 4u + ui_text_w(fdlg_name), fy + 3u, 1u,
             (uint32_t)CHROME_RUN_BTN_H - 6u, WIN98_TEXT);

    for (r = 0; r < (uint32_t)CHROME_FDLG_BTN_COUNT; r++) /* bound: 2 */
    {
        uint32_t bx = chrome_fdlg_btn_x(r);
        const char *label = (r == (uint32_t)CHROME_FDLG_BTN_ACCEPT)
                                ? (fdlg_mode == GUI_FDLG_SAVE ? "Save" : "Open")
                                : "Cancel";
        uint32_t lw2 = ui_text_w(label);
        lfb_fill(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
        lfb_bevel(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, 1);
        ink_text((uint32_t *)lfb, FB_WIDTH, bx + ((uint32_t)CHROME_RUN_BTN_W - lw2) / 2u,
                 by + chrome_text_y((uint32_t)CHROME_RUN_BTN_H, (uint32_t)FONT_H), label, 6u,
                 WIN98_TEXT, 0);
    }
    lfb_bevel(x, y, (uint32_t)CHROME_FDLG_W, (uint32_t)CHROME_FDLG_H, 1);
}

#endif /* GUI_HW_FDLG_PAINT_H */
