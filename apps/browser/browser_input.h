/*
 * browser_input.h - mouse and keyboard handling.
 *
 * Verbatim split from apps/browser/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares browser state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_BROWSER_INPUT_H
#define APPS_BROWSER_INPUT_H

static void click(uint32_t lx, uint32_t ly)
{
    if (ly >= 3u && ly < 24u)
    {
        if (lx >= 4u && lx < 38u)
        {
            browser_back();
            return;
        }
        if (lx >= 40u && lx < 78u)
        {
            browser_home();
            return;
        }
        if (lx >= 80u && lx < 120u)
        {
            browser_reload();
            return;
        }
        if (lx >= 122u && lx < 148u)
        {
            browser_go();
            return;
        }
    }
    /* A press in the address field selects it, so the next key replaces the
     * URL instead of appending to it. The field ends 4px before the frame. */
    if (ly >= 3u && ly < 24u && lx >= 150u && lx + 4u < app.cw)
    {
        br_addr_sel = 1;
        paint_all();
    }
}

static void key_press(uint16_t code, uint32_t mods)
{
    char ch;
    kbd_modifiers_t km = {0};
    km.shift = (mods & KEY_MOD_SHIFT) != 0u;
    km.ctrl = (mods & KEY_MOD_CTRL) != 0u;
    km.alt = (mods & KEY_MOD_ALT) != 0u;

    if (km.ctrl && code == KEY_C)
    {
        (void)app_clip_set(&app, br.url);
        return;
    }
    if (code == KEY_ENTER || code == 96u)
    {
        browser_go();
        return;
    }
    if (code == KEY_BACKSPACE)
    {
        /* Backspace on the selected field clears the whole address, the way
         * a selected text box does; otherwise it deletes one character. */
        if (br_addr_sel)
        {
            br_url_clear(&br);
            br_addr_sel = 0;
            paint_all();
            return;
        }
        if (br_url_backspace(&br))
            paint_all();
        return;
    }
    if (code == KEY_UP)
    {
        br_scroll_by(&br, -1);
        paint_all();
        return;
    }
    if (code == KEY_DOWN)
    {
        br_scroll_by(&br, 1);
        paint_all();
        return;
    }
    if (code == KEY_PAGEUP)
    {
        int page = (int)br_page_rows();
        br_scroll_by(&br, -(page > 0 ? page : 1) + 1);
        paint_all();
        return;
    }
    if (code == KEY_PAGEDOWN)
    {
        int page = (int)br_page_rows();
        br_scroll_by(&br, (page > 0 ? page : 1) - 1);
        paint_all();
        return;
    }
    if (code == KEY_HOME)
    {
        br_scroll_by(&br, -(int)br.nlines);
        paint_all();
        return;
    }
    if (code == KEY_END)
    {
        br_scroll_by(&br, (int)br.nlines);
        paint_all();
        return;
    }
    ch = keycode_to_ascii(code, &km);
    if (ch >= ' ' && ch < 0x7F)
    {
        /* First keystroke on a selected address replaces it. */
        if (br_addr_sel)
        {
            br_url_clear(&br);
            br_addr_sel = 0;
        }
        if (br_url_insert(&br, ch))
            paint_all();
    }
}

#endif /* APPS_BROWSER_INPUT_H */
