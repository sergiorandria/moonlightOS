/*
 * menu_popup.h - popup metrics, rect placement and row hit test.
 *
 * Verbatim split from menu.h; included only by that header. Not
 * standalone: shares menu types and constants defined in earlier
 * unity headers.
 */
#ifndef GUI_MENU_POPUP_H
#define GUI_MENU_POPUP_H

/* ---- popup geometry ---------------------------------------------------- *
 * A popup is the classic raised grey panel: 3 px frame, a check/icon gutter,
 * 20 px rows (the 16 px cell plus two pixels either side) and 8 px
 * separators. Width follows the longest label, like a real template. */
#define MENU_POPUP_BORDER 3
#define MENU_POPUP_GUTTER 20
#define MENU_POPUP_PAD_R 12
#define MENU_ITEM_H 20
#define MENU_SEP_H 8
#define MENU_POPUP_MIN_W 120

typedef struct
{
    uint32_t x, y, w, h;
} menu_box_t;

static inline uint32_t menu_item_h(const menu_t *m, uint32_t bar, uint32_t item)
{
    if (bar >= (uint32_t)MENU_BARS || item >= (uint32_t)m->bar[bar].nitems)
        return 0u;
    return m->bar[bar].item[item].kind == (uint8_t)MENU_KIND_SEP ? (uint32_t)MENU_SEP_H
                                                                 : (uint32_t)MENU_ITEM_H;
}

/* Row offset from the top of the popup frame (inside the border). */
static inline uint32_t menu_item_offset(const menu_t *m, uint32_t bar, uint32_t item)
{
    uint32_t y = 0, i;
    for (i = 0; i < item; i++) /* bound: MENU_ITEMS */
        y += menu_item_h(m, bar, i);
    return y;
}

static inline uint32_t menu_popup_h(const menu_t *m, uint32_t bar)
{
    uint32_t h = 2u * (uint32_t)MENU_POPUP_BORDER;
    if (bar >= (uint32_t)MENU_BARS)
        return 0u;
    h += menu_item_offset(m, bar, (uint32_t)m->bar[bar].nitems);
    return h;
}

static inline uint32_t menu_popup_w(const menu_t *m, uint32_t bar)
{
    uint32_t w = 0, i;
    if (bar >= (uint32_t)MENU_BARS)
        return 0u;
    for (i = 0; i < (uint32_t)m->bar[bar].nitems; i++) /* bound: MENU_ITEMS */
    {
        uint32_t tw;
        if (m->bar[bar].item[i].kind == (uint8_t)MENU_KIND_SEP)
            continue;
        tw = menu_text_w(m->bar[bar].item[i].label);
        if (tw > w)
            w = tw;
    }
    w += (uint32_t)MENU_POPUP_GUTTER + (uint32_t)MENU_POPUP_PAD_R +
         2u * (uint32_t)MENU_POPUP_BORDER;
    return w < (uint32_t)MENU_POPUP_MIN_W ? (uint32_t)MENU_POPUP_MIN_W : w;
}

/* Absolute popup rect for a window at (win_x, win_y). It opens under the
 * title and is clamped to the work area; when it does not fit below, it
 * flips above the window, and only then is it pinned inside the frame. */
static inline menu_box_t menu_popup_box(const menu_t *m, uint32_t bar, uint32_t win_x,
                                        uint32_t win_y)
{
    menu_box_t b;
    b.x = win_x + (uint32_t)CHROME_BORDER + menu_title_x(m, bar);
    b.y = win_y + (uint32_t)CHROME_H + (uint32_t)CHROME_MENUBAR_H;
    b.w = menu_popup_w(m, bar);
    b.h = menu_popup_h(m, bar);
    if (b.x + b.w > (uint32_t)GUI_W)
        b.x = b.w < (uint32_t)GUI_W ? (uint32_t)GUI_W - b.w : 0u;
    if (b.y + b.h > (uint32_t)CHROME_WORK_H)
    {
        b.y = win_y >= b.h ? win_y - b.h : 0u;
        if (b.y + b.h > (uint32_t)CHROME_WORK_H)
            b.y = b.h < (uint32_t)CHROME_WORK_H ? (uint32_t)CHROME_WORK_H - b.h : 0u;
    }
    return b;
}

/* Row (item index, separators included) under the pointer, or -1. */
static inline int menu_popup_hit(const menu_t *m, uint32_t bar, const menu_box_t *b,
                                 uint32_t px, uint32_t py)
{
    uint32_t y, i;
    if (bar >= (uint32_t)MENU_BARS)
        return -1;
    if (b == 0 || px < b->x || px >= b->x + b->w || py < b->y || py >= b->y + b->h)
        return -1;
    y = b->y + (uint32_t)MENU_POPUP_BORDER;
    for (i = 0; i < (uint32_t)m->bar[bar].nitems; i++) /* bound: MENU_ITEMS */
    {
        uint32_t h = menu_item_h(m, bar, i);
        if (py < y + h)
            return (int)i;
        y += h;
    }
    return -1;
}

#endif /* GUI_MENU_POPUP_H */
