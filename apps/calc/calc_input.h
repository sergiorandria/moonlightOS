/*
 * calc_input.h - keyboard and mouse input handling.
 *
 * Verbatim split from calc/main.c; included only by main.c in
 * the calc single-TU build. Not standalone: shares app, calculator,
 * focus and letterbox state defined in earlier unity headers.
 */
#ifndef APPS_CALC_INPUT_H
#define APPS_CALC_INPUT_H

static void key_event(uint32_t code, uint32_t value, uint32_t mods_raw)
{
    kbd_modifiers_t mods = {0};
    char ch;

    if (value != 1u) /* act on presses; releases would double every key */
        return;
    mods.shift = (mods_raw & KEY_MOD_SHIFT) != 0u;
    mods.ctrl = (mods_raw & KEY_MOD_CTRL) != 0u;
    mods.alt = (mods_raw & KEY_MOD_ALT) != 0u;

    if (code == KEY_TAB)
    {
        set_focus(focus < 0 ? 0 : focus + (mods.shift ? -1 : 1));
        return;
    }
    if (code == KEY_SPACE)
    {
        int key;
        uint32_t x, y, w, h;
        if (focus >= 0 && cell_at(focus, &key, &x, &y, &w, &h))
            apply_key(key);
        return;
    }

    ch = keycode_to_ascii((uint16_t)code, &mods);
    if (ch == 0)
        return;
    apply_key(calc_key_from_char(ch));
}

static void mouse_down(uint32_t lx, uint32_t ly)
{
    int key;
    if (lx < calc_ox || ly < calc_oy)
        return;
    key = calc_key_at(lx - calc_ox, ly - calc_oy);
    if (key == CALC_K_NONE)
        return;
    {
        int idx = cell_index_of(key);
        if (idx >= 0 && idx != focus)
            set_focus(idx);
    }
    apply_key(key);
}

#endif /* APPS_CALC_INPUT_H */
