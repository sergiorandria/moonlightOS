/*
 * ex_keyboard.h - selection navigation arithmetic.
 *
 * Verbatim split from explorer.h; included only by that header. Not
 * standalone: shares the node model and geometry defined in earlier
 * unity headers.
 */
#ifndef EX_KEYBOARD_H
#define EX_KEYBOARD_H

/* ---- keyboard navigation ------------------------------------------------ *
 * A focused window turns arrow/Enter/Backspace/Delete into these actions; the
 * selection arithmetic is pure so the host test pins the clamp/wrap rules
 * without a keyboard device. Deliberately NO wrap-around: walking off the
 * last row keeps the last row selected, which is what 98's list view does
 * and what stops a single Down press in a short list from jumping to the top. */
#define EX_NAV_UP 1
#define EX_NAV_DOWN 2
#define EX_NAV_HOME 3
#define EX_NAV_END 4

/* New selection for `action` over `count` rows, given the current one (-1 =
 * nothing selected). An empty list always yields -1. */
static inline int ex_nav_step(int sel, uint32_t count, uint32_t action)
{
    if (count == 0u)
        return -1;
    /* A selection outside the list (the folder changed under it) behaves like
     * no selection at all: nothing is pointing at a row any more. */
    if (sel < 0 || (uint32_t)sel >= count)
        sel = -1;
    switch (action)
    {
    case EX_NAV_HOME:
        return 0;
    case EX_NAV_END:
        return (int)(count - 1u);
    case EX_NAV_UP:
        return sel > 0 ? sel - 1 : 0; /* with nothing selected, start on row 0 */
    case EX_NAV_DOWN:
        if (sel < 0)
            return 0;
        return (uint32_t)(sel + 1) < count ? sel + 1 : (int)(count - 1u);
    default:
        return sel; /* unknown action: the selection is unchanged */
    }
}

#endif /* EX_KEYBOARD_H */
