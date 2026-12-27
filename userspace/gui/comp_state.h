/*
 * comp_state.h - window record, zone state and rectangle types.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_STATE_H
#define GUI_COMP_STATE_H

typedef struct
{
    uint32_t x, y, w, h;
    uint64_t z; /* creation order: larger paints later (on top) */
    char title[WM_TITLE_MAX];
    uint8_t used;
    uint8_t minimized;
    uint8_t owner; /* creating tid, or WM_OWNER_SERVER */
    uint8_t menubar;
    uint8_t maximized;
    uint32_t save_x, save_y, save_w, save_h; /* garden-variety rect before maximizing */
} wm_window_t;

static wm_window_t wm_win[WM_N];
static uint64_t wm_z_next;
/* Keyboard focus. Deliberately separate from z-order: the topmost window is
 * not necessarily the one the keyboard is talking to (a terminal on top of an
 * unfocused browser is exactly that case), and the caption band shows FOCUS,
 * which is why this is the only state present() reads for "active". -1 means
 * the desktop/console owns the keyboard. */
static int wm_focus_id = -1;

typedef struct
{
    uint32_t x, y, w, h;
} wm_rect_t;

#endif /* GUI_COMP_STATE_H */
