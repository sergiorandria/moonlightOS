/*
 * gui_hw_compositor.h - VirtIO state and LFB window/menu/taskbar painting.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_COMPOSITOR_H
#define GUI_HW_COMPOSITOR_H

/* ---- VirtIO input ------------------------------------------------------ */
static virtio_input_ring_t kbd_ring __attribute__((aligned(4096)));
static virtio_input_ring_t mouse_ring __attribute__((aligned(4096)));
static kbd_modifiers_t kbd_mods;
static mouse_state_t mouse;

/* ---- compositor: terminal surface + windows -> LFB (S4d) --------------- *
 * The terminal surface (fb) is the bottom layer and the pointer is the top
 * one. BOTH are painted only into the back frame, by present(), never onto
 * the frame the display is scanning. A save-under sprite was the last
 * exception and it was wrong twice over: writing 256 pixels straight into
 * the scanout buffer shows as a torn pointer, and after a flip the saved
 * pixels came from the OTHER buffer, so moving the mouse left a trail of
 * stale desktop behind it - the flicker this path used to produce. Pointer
 * motion now costs one present, which is a 480k-word copy. */
#define CURSOR_PX 16

static void lfb_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t cx, cy, cw, ch, r, c;
    uint32_t v = 0xFF000000u | (rgb & 0x00FFFFFFu);
    if (!rect_clip_fill(x, y, w, h, &cx, &cy, &cw, &ch))
        return;
    for (r = 0; r < ch; r++) /* bound: 600 */
        for (c = 0; c < cw; c++) /* bound: 800 */
            lfb[(cy + r) * FB_WIDTH + (cx + c)] = v;
}

/* Focused caption band: 98's navy -> #1084D0 ramp, one column at a time.
 * Only the active band ramps; an unfocused window paints the flat grey
 * directly. chrome_title_rgb() owns the arithmetic, so tests/test_gui.c can
 * pin the endpoints and the midpoint. */
static void lfb_title_band(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t c;
    for (c = 0; c < w; c++) /* bound: FB_WIDTH */
        lfb_fill(x + c, y, 1u, h, chrome_title_rgb(c, w));
}

/* Windows 98 relief: a 2px bevel. Raised is white then #DFDFDF on the top
 * and left, #808080 then black on the bottom and right; sunken swaps the
 * pairs. That is the whole of 98's 3D vocabulary; the only ramp in the
 * skin is the focused caption above. */
static void lfb_bevel(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int raised)
{
    if (w < 2u || h < 2u)
        return;
    lfb_fill(x, y, w, 1u, raised ? WIN98_HI : WIN98_SHADOW);
    lfb_fill(x, y, 1u, h, raised ? WIN98_HI : WIN98_SHADOW);
    lfb_fill(x, y + h - 1u, w, 1u, raised ? WIN98_DARK : WIN98_HI);
    lfb_fill(x + w - 1u, y, 1u, h, raised ? WIN98_DARK : WIN98_HI);
    if (w > 3u && h > 3u)
    {
        lfb_fill(x + 1u, y + 1u, w - 3u, 1u, raised ? WIN98_LT : WIN98_DARK);
        lfb_fill(x + 1u, y + 1u, 1u, h - 3u, raised ? WIN98_LT : WIN98_DARK);
        lfb_fill(x + 1u, y + h - 2u, w - 2u, 1u, raised ? WIN98_SHADOW : WIN98_FACE);
        lfb_fill(x + w - 2u, y + 1u, 1u, h - 2u, raised ? WIN98_SHADOW : WIN98_FACE);
    }
}

/* One caption button: grey face, raised bevel, black glyph. `which` is the
 * index chrome_btn_hit() returns, so what is painted is what is clickable.
 * `maximized` swaps the square glyph for the two-square restore glyph. A
 * background window's buttons look identical - in 98 only the caption band
 * changes colour - so focus needs no say here. */
static void lfb_button(uint32_t bx, uint32_t by, int which, int maximized)
{
    uint32_t r;
    uint32_t ink = WIN98_TEXT;
    lfb_fill(bx, by, (uint32_t)CHROME_BTN, (uint32_t)CHROME_BTN, WIN98_FACE);
    lfb_bevel(bx, by, (uint32_t)CHROME_BTN, (uint32_t)CHROME_BTN, 1);
    if (which == CHROME_BTN_CLOSE)
    {
        /* Close: two 1px diagonals, eight pixels long, inset 5px. */
        for (r = 0; r < 7u; r++) /* bound: 7 */
        {
            lfb_fill(bx + 5u + r, by + 5u + r, 1u, 1u, ink);
            lfb_fill(bx + 11u - r, by + 5u + r, 1u, 1u, ink);
        }
    }
    else if (which == CHROME_BTN_MAX)
    {
        if (!maximized)
        {
            /* Maximize: a square with the thick top edge 98 draws. */
            lfb_fill(bx + 5u, by + 5u, 8u, 2u, ink);
            lfb_fill(bx + 5u, by + 12u, 8u, 1u, ink);
            lfb_fill(bx + 5u, by + 6u, 1u, 6u, ink);
            lfb_fill(bx + 12u, by + 6u, 1u, 6u, ink);
        }
        else
        {
            /* Restore: two overlapping squares, back one up-right. */
            lfb_fill(bx + 6u, by + 4u, 8u, 2u, ink);
            lfb_fill(bx + 13u, by + 5u, 1u, 5u, ink);
            lfb_fill(bx + 4u, by + 8u, 8u, 2u, ink);
            lfb_fill(bx + 4u, by + 13u, 8u, 1u, ink);
            lfb_fill(bx + 4u, by + 9u, 1u, 4u, ink);
            lfb_fill(bx + 11u, by + 9u, 1u, 4u, ink);
        }
    }
    else
    {
        /* Minimize: a short bar sitting on the bottom of the face. */
        lfb_fill(bx + 5u, by + 11u, 7u, 2u, ink);
    }
}

/* A menu label in the UI font: '&' is a mnemonic marker, never ink, and the
 * marked letter gets the 1px underline 98 draws. The caller guarantees the
 * run fits, exactly like ink_text. */
static void lfb_menu_label(uint32_t x, uint32_t y, const char *s, uint32_t fg)
{
    uint32_t i, cx = x;
    int mnemonic = 0;

    for (i = 0; i + 1u < (uint32_t)MENU_LABEL && s[i] != '\0'; i++) /* bound: MENU_LABEL */
    {
        uint32_t adv;
        if (s[i] == '&')
        {
            mnemonic = (s[i + 1u] != '\0' && s[i + 1u] != '&');
            continue;
        }
        adv = ui_adv(s[i]);
        glyph_span((uint32_t *)lfb, FB_WIDTH, cx, y, s[i], adv, fg, 0);
        if (mnemonic)
            lfb_fill(cx, y + 13u, adv, 1u, fg);
        mnemonic = 0;
        cx += adv;
    }
}

/* One window, in 98's paint order: face-grey body, 2px raised relief, a
 * caption between the side borders (navy ramp when focused, flat grey when
 * not), the caption buttons, then the client surface inside a 1px sunken
 * line. */
static void lfb_window(const wm_info_t *wi, int active)
{
    uint32_t cw = wm_client_w(wi->w);
    uint32_t ch = win_client_h(wi);
    uint32_t cx = wm_client_x(wi->x);
    uint32_t cy = win_client_y(wi);
    /* Every window's client is its pool surface, the console included:
     * same stride/bounds arithmetic for all. A missing surface (only the
     * boot-time console alloc can fail) leaves the face-grey body. */
    const uint32_t *src = surf_base(wi->id);
    uint32_t st = surf_stride(wi->id);
    uint32_t r, c;
    uint32_t tx = wi->x + (uint32_t)CHROME_BORDER;
    uint32_t tw = wi->w - 2u * (uint32_t)CHROME_BORDER;

    lfb_fill(wi->x, wi->y, wi->w, wi->h, WIN98_FACE);
    lfb_bevel(wi->x, wi->y, wi->w, wi->h, 1);
    /* 98 sets the caption 2px below the top edge rather than centring it,
     * which is what keeps the look once the bar is taller than 18px. */
    if (active)
        lfb_title_band(tx, wi->y + 1u, tw, (uint32_t)CHROME_H - 1u);
    else
        lfb_fill(tx, wi->y + 1u, tw, (uint32_t)CHROME_H - 1u, WIN98_TITLE_IN);
    ink_text((uint32_t *)lfb, FB_WIDTH, tx + (uint32_t)CHROME_TITLE_INSET, wi->y + 3u, wi->title,
             chrome_title_chars(wi->w), active ? WIN98_TITLE_FG : WIN98_TITLE_FG_IN, 1);
    for (r = 0; r < (uint32_t)CHROME_BTN_COUNT; r++) /* bound: 3 */
        lfb_button(chrome_btn_x(wi->x, wi->w, r), chrome_btn_y(wi->y), (int)r,
                   wi->maximized);
    if (wi->menubar)
    {
        /* Non-client band: face grey like the frame, titles inset from the
         * border. The open title is inked selected, and a title stays
         * highlighted while its popup is up (the popup itself is a separate
         * layer painted after every window). */
        const menu_t *mm = &menus[wi->id];
        uint32_t by = wi->y + (uint32_t)CHROME_H;
        uint32_t ty = chrome_text_y((uint32_t)CHROME_MENUBAR_H, (uint32_t)FONT_H);

        lfb_fill(tx, by, tw, (uint32_t)CHROME_MENUBAR_H, WIN98_FACE);
        for (r = 0; r < (uint32_t)mm->nbars && r < (uint32_t)MENU_BARS; r++) /* bound: 4 */
        {
            uint32_t bx = tx + menu_title_x(mm, r);
            uint32_t bw = menu_title_w(mm, r);
            int sel = (open_menu_win == (int)wi->id && open_menu_bar == (int)r);
            /* A title that would cross the inner frame is not drawn: the
             * band is non-client, so it must never ink into the desktop. */
            if (bx + bw > wi->x + wi->w - (uint32_t)CHROME_BORDER)
                break;
            if (sel)
                lfb_fill(bx, by + 1u, bw, (uint32_t)CHROME_MENUBAR_H - 1u, WIN98_SELECT);
            lfb_menu_label(bx + (uint32_t)CHROME_MENUBAR_TITLE_PAD, by + ty,
                           mm->bar[r].label, sel ? WIN98_SELECT_FG : WIN98_TEXT);
        }
    }
    if (src && st >= cw)
        for (r = 0; r < ch; r++) /* bound: CHROME_WORK_H */
            for (c = 0; c < cw; c++) /* bound: FB_WIDTH */
                lfb[(cy + r) * FB_WIDTH + (cx + c)] = src[r * st + c];
    /* Client edge: the inverse of the frame's relief, so a page reads as
     * inset into the window. */
    lfb_fill(cx - 1u, cy - 1u, cw + 2u, 1u, WIN98_SHADOW);
    lfb_fill(cx - 1u, cy - 1u, 1u, ch + 2u, WIN98_SHADOW);
    lfb_fill(cx - 1u, cy + ch, cw + 2u, 1u, WIN98_HI);
    lfb_fill(cx + cw, cy - 1u, 1u, ch + 2u, WIN98_HI);
}

/* The popup attached to the open bar. It is not clipped to its window: a
 * menu near the bottom opens upward (menu_popup_box), and 98 lets the popup
 * cross the frame. It is painted after every window, so it is always on top
 * of the desktop chrome it overlaps. */
static void lfb_menu_popup(void)
{
    wm_info_t wi;
    const menu_t *mm;
    menu_box_t b;
    uint32_t row, i;

    if (open_menu_win < 0 || open_menu_bar < 0)
        return;
    if (wm_get((uint32_t)open_menu_win, &wi) != 0 || !wi.menubar)
        return;
    mm = &menus[open_menu_win];
    if ((uint32_t)open_menu_bar >= (uint32_t)mm->nbars)
        return;
    b = menu_popup_box(mm, (uint32_t)open_menu_bar, wi.x, wi.y);
    lfb_fill(b.x, b.y, b.w, b.h, WIN98_FACE);
    lfb_bevel(b.x, b.y, b.w, b.h, 1);

    row = b.y + (uint32_t)MENU_POPUP_BORDER;
    for (i = 0; i < (uint32_t)mm->bar[open_menu_bar].nitems; i++) /* bound: MENU_ITEMS */
    {
        const menu_item_t *it = &mm->bar[open_menu_bar].item[i];
        uint32_t h = menu_item_h(mm, (uint32_t)open_menu_bar, i);
        if (it->kind == (uint8_t)MENU_KIND_SEP)
        {
            /* A separator is two grooves: shadow over highlight, inset from
             * both frame edges so it reads as a divider, not a row. */
            lfb_fill(b.x + (uint32_t)MENU_POPUP_BORDER + 4u, row + h / 2u,
                     b.w - 2u * (uint32_t)MENU_POPUP_BORDER - 8u, 1u, WIN98_SHADOW);
            lfb_fill(b.x + (uint32_t)MENU_POPUP_BORDER + 4u, row + h / 2u + 1u,
                     b.w - 2u * (uint32_t)MENU_POPUP_BORDER - 8u, 1u, WIN98_HI);
        }
        else
        {
            int sel = (open_menu_item == (int)i);
            int dis = (it->flags & MENU_F_DISABLE) != 0u;
            uint32_t fg = sel ? WIN98_SELECT_FG : (dis ? WIN98_TEXT_DIS : WIN98_TEXT);
            if (sel)
                lfb_fill(b.x + (uint32_t)MENU_POPUP_BORDER, row,
                         b.w - 2u * (uint32_t)MENU_POPUP_BORDER, h, WIN98_SELECT);
            if ((it->flags & MENU_F_CHECK) != 0u)
            {
                /* A six-pixel tick in the gutter, the width the check column
                 * leaves between the frame and the text. */
                uint32_t gx = b.x + (uint32_t)MENU_POPUP_BORDER + 5u;
                uint32_t gy = row + 5u;
                lfb_fill(gx, gy + 5u, 1u, 1u, fg);
                lfb_fill(gx + 1u, gy + 6u, 1u, 1u, fg);
                lfb_fill(gx + 2u, gy + 5u, 1u, 1u, fg);
                lfb_fill(gx + 3u, gy + 4u, 1u, 1u, fg);
                lfb_fill(gx + 4u, gy + 3u, 1u, 1u, fg);
                lfb_fill(gx + 5u, gy + 2u, 1u, 1u, fg);
            }
            lfb_menu_label(b.x + (uint32_t)MENU_POPUP_BORDER + (uint32_t)MENU_POPUP_GUTTER,
                           row + chrome_text_y((uint32_t)MENU_ITEM_H, (uint32_t)FONT_H),
                           it->label, fg);
        }
        row += h;
    }
}

/* The common message box: caption, a text block split on the '\n' the app
 * sent, and the right-aligned button row. Server-owned and modal, exactly
 * like the Run dialog. */
static void lfb_mbox(void)
{
    wm_info_t wi;
    const char *title = "Message";
    uint32_t x, y, tx, ty, i, line;
    uint32_t count = mbox_buttons;

    if (!mbox_open)
        return;
    if (wm_get(mbox_win, &wi) == 0)
        title = wi.title;
    x = chrome_mbox_x();
    y = chrome_mbox_y();
    tx = chrome_mbox_text_x();
    ty = chrome_mbox_text_y();

    lfb_fill(x, y, (uint32_t)CHROME_MBOX_W, (uint32_t)CHROME_MBOX_H, WIN98_FACE);
    lfb_title_band(x + 1u, y + 1u, (uint32_t)CHROME_MBOX_W - 2u,
                   (uint32_t)CHROME_H - 2u);
    ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, title, (uint32_t)WM_TITLE_MAX - 1u,
             WIN98_TITLE_FG, 1);

    /* Lines break only where the message says so; the text is already the
     * three lines the caller wants to show. A line wider than the box is
     * clipped at the margin instead of inking over the desktop behind it. */
    line = 0u;
    i = 0u;
    while (i <= mbox_len && line < (uint32_t)CHROME_MBOX_LINES) /* bound: 96 */
    {
        uint32_t start = i, n = 0u;
        uint32_t wpx = 0u;
        uint32_t avail = (uint32_t)CHROME_MBOX_W - 2u * (uint32_t)CHROME_MBOX_MARGIN;
        while (i < mbox_len && mbox_text[i] != '\n')
        {
            uint32_t adv = ui_adv(mbox_text[i]);
            if (wpx + adv <= avail)
            {
                wpx += adv;
                n++;
            }
            i++;
        }
        ink_text((uint32_t *)lfb, FB_WIDTH, tx, ty + line * (uint32_t)CHROME_MBOX_LINE_H,
                 &mbox_text[start], n, WIN98_TEXT, 0);
        line++;
        if (i < mbox_len && mbox_text[i] == '\n')
            i++;
        else
            break;
    }

    for (i = 0; i < count; i++) /* bound: 2 */
    {
        uint32_t bx = chrome_mbox_btn_x(count, i);
        uint32_t by = chrome_mbox_btn_y();
        const char *label = (i == (uint32_t)CHROME_MBOX_BTN_OK) ? "OK" : "Cancel";
        uint32_t lw = ui_text_w(label);
        lfb_fill(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
        lfb_bevel(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, 1);
        ink_text((uint32_t *)lfb, FB_WIDTH, bx + ((uint32_t)CHROME_RUN_BTN_W - lw) / 2u,
                 by + chrome_text_y((uint32_t)CHROME_RUN_BTN_H, (uint32_t)FONT_H), label, 6u,
                 WIN98_TEXT, 0);
    }
    lfb_bevel(x, y, (uint32_t)CHROME_MBOX_W, (uint32_t)CHROME_MBOX_H, 1);
}

static int start_open;
/* Start-menu row under the pointer (or -1). The paint path and the click
 * path both read chrome_menu_hit(), so the highlight always matches what
 * a press would activate. */
static int menu_hover = -1;
/* Title-bar drag: -1 when idle, else the slot being moved plus the offset
 * from the outer rect's origin to the grab point. Release ends the drag. */
static int drag_slot = -1;
static uint32_t drag_dx, drag_dy;
/* Frame-border resize: -1 when idle, else the slot being resized and the
 * edge bits (WM_EDGE_*) the press grabbed. A resize takes priority over a
 * caption drag, so the side bands work even beside the title. */
static int resize_slot = -1;
static int resize_edge;
/* Caption double-click: the last bare-caption press (slot, point, RTC time).
 * A second press on the same caption within GUI_DBLCLICK_NS toggles
 * maximize; a real drag clears it, so two separate grabs of the title bar
 * never read as a double-click. */
#define GUI_DBLCLICK_NS 500000000ULL
static int cap_last_slot = -1;
static uint32_t cap_last_x, cap_last_y;
static uint64_t cap_last_ns;
/* Client window (id) that took the last left press in its client area, or
 * -1. Motion and release go to it as ASEND events, so an app sees a drag
 * even when the pointer leaves its rectangle (offsets stay client-local;
 * an app clamps them itself). */
static int client_grab = -1;

#endif /* GUI_HW_COMPOSITOR_H */
