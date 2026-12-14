/* userspace/gui/wm.h - Window placement math (S4e).
 *
 * A window rectangle is the OUTER frame, chrome included. The compositor
 * paints that rectangle opaquely, so occlusion is computed on it. The
 * client area is chrome_client_*() from chrome.h: border + title + client.
 * surf.h allocates each client its own surface on demand (S4h), so the
 * window cap is the visible work area; the allocator refuses a client the
 * arena cannot hold at create time (surf_window_ok in gui_hw.c).
 *
 * No LFB touch here: the gui ELF (tid 10) is the only compositor that may
 * paint; compositor.c owns z-order/hit-testing.
 */
#ifndef GUI_WM_H
#define GUI_WM_H

#include <stdint.h>
#include "chrome.h"
#include "rect.h"
#include "surf.h"

#define WM_N 10 /* ids 0..8: Calculator, Editor, File System, Trash, Minesweeper,
                 * Paint, Solitaire, Character Map, Browser; id 9: the console.
                 * The console is a real window but keeps its 640x400 backing
                 * store in the desktop surface (no SURF slot), because its
                 * client is larger than the window arena can hold. */
#define WM_CONSOLE_ID 9u
#define WM_TITLE_H CHROME_H
#define WM_TITLE_MAX 16 /* bytes, NUL-terminated */
#define WM_MIN_W (2u * CHROME_BORDER + 8u)               /* border + one title cell */
#define WM_MIN_H ((uint32_t)CHROME_H + (uint32_t)CHROME_BORDER + 16u) /* one client row */
#define WM_MAX_W ((uint32_t)GUI_W)            /* outer rect: whole frame width */
#define WM_MAX_H ((uint32_t)CHROME_WORK_H)    /* outer rect: down to taskbar */
/* The largest clients those caps allow (794 x 543 without a menu band)
 * still fit the allocator's per-surface bounds; surf_wh_ok enforces this
 * again on every create, the asserts just keep the two headers in step. */
/* Caption + client band for a window with no menu bar. */
#define WM_CHROME_H (CHROME_H + (uint32_t)CHROME_BORDER)
/* Caption + menu bar + client band for a window that has one. */
#define WM_CHROME_H_MENU (CHROME_H + (uint32_t)CHROME_BORDER + (uint32_t)CHROME_MENUBAR_H)

_Static_assert(WM_N == SURF_N + 1, "window ids are the surface slots plus the console");
_Static_assert(WM_MAX_H <= CHROME_WORK_H, "a capped window must fit the work area");
_Static_assert(WM_MAX_W - 2u * (uint32_t)CHROME_BORDER <= (uint32_t)SURF_MAX_W,
               "largest client width must fit a surface");
_Static_assert(WM_MAX_H - WM_CHROME_H <= (uint32_t)SURF_MAX_H,
               "largest client height must fit a surface");

static inline int wm_id_ok(uint32_t id)
{
    return id < (uint32_t)WM_N;
}

/* Outer rect: fits the frame and the work area (the taskbar is chrome a
 * window may never cover) and keeps a usable client area. */
static inline int wm_place_ok(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (w < WM_MIN_W || w > WM_MAX_W)
        return 0;
    if (h < WM_MIN_H || h > WM_MAX_H)
        return 0;
    if (!rect_fill_ok(x, y, w, h))
        return 0;
    if (y + h > (uint32_t)CHROME_WORK_H)
        return 0;
    return 1;
}

/* Placement for a specific window. Ordinary windows are capped at
 * WM_MAX_W/H (now the whole work area; the surf allocator bounds the
 * client again at create). The console's client lives in the desktop
 * surface instead of a SURF allocation, so it carries no WM_MAX bound of
 * its own — it still has to fit the visible frame and clear the taskbar,
 * so dragging and restoring it cannot leave the desktop. */
static inline int wm_place_ok_for(uint32_t id, uint32_t x, uint32_t y,
                                  uint32_t w, uint32_t h)
{
    if (id == (uint32_t)WM_CONSOLE_ID)
    {
        if (w < WM_MIN_W || h < WM_MIN_H)
            return 0;
        if (!rect_fill_ok(x, y, w, h))
            return 0;
        return y + h <= (uint32_t)CHROME_WORK_H;
    }
    return wm_place_ok(x, y, w, h);
}

/* Window origin during a title-bar drag: the pointer keeps the offset it
 * grabbed (`grab_dx`/`grab_dy`), and the whole outer rect stays inside the
 * frame and above the taskbar. A drag that runs past an edge pins the
 * window there instead of rejecting the move. */
static inline uint32_t wm_drag_x(int32_t px, uint32_t grab_dx, uint32_t w)
{
    int32_t x = px - (int32_t)grab_dx;
    int32_t max = (int32_t)GUI_W - (int32_t)w;
    if (x < 0)
        x = 0;
    if (x > max)
        x = max;
    return (uint32_t)x;
}

static inline uint32_t wm_drag_y(int32_t py, uint32_t grab_dy, uint32_t h)
{
    int32_t y = py - (int32_t)grab_dy;
    int32_t max = (int32_t)CHROME_WORK_H - (int32_t)h;
    if (y < 0)
        y = 0;
    if (y > max)
        y = max;
    return (uint32_t)y;
}

/* ---- resize borders ---------------------------------------------------- *
 * A window can be resized from its left, right and bottom edges. The top
 * edge is the caption band, where a press must keep meaning "drag the
 * window", so there is no WM_EDGE_TOP: height only changes at the bottom.
 * The corner bits combine, so a bottom-right press is BOTTOM|RIGHT. */
#define WM_EDGE_LEFT 1
#define WM_EDGE_RIGHT 2
#define WM_EDGE_BOTTOM 4

/* Resize edge under a screen point, or 0. The frame is the whole outer
 * rect: a press in the 3px side band is a resize even beside the caption,
 * exactly as 98 lets the top corners resize. */
static inline int wm_resize_edge(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                 uint32_t px, uint32_t py)
{
    int edge = 0;
    if (px < x || px >= x + w || py < y || py >= y + h)
        return 0;
    if (px < x + (uint32_t)CHROME_BORDER)
        edge |= WM_EDGE_LEFT;
    if (px >= x + w - (uint32_t)CHROME_BORDER)
        edge |= WM_EDGE_RIGHT;
    if (py >= y + h - (uint32_t)CHROME_BORDER)
        edge |= WM_EDGE_BOTTOM;
    return edge;
}

/* New outer rect while a border is dragged. The opposite edge stays put;
 * the dragged edge follows the pointer but never crosses it, and the rect
 * stays inside the frame and above the taskbar. Width/height are capped at
 * WM_MAX_W/H, so a drag can never ask for a client the work area cannot
 * show. `edge` comes from wm_resize_edge(). */
static inline void wm_resize_drag(int edge, int32_t px, int32_t py, uint32_t *x,
                                  uint32_t *y, uint32_t *w, uint32_t *h)
{
    int32_t right = (int32_t)(*x + *w);

    if ((edge & WM_EDGE_LEFT) != 0)
    {
        int32_t nx = px;
        if (nx < 0)
            nx = 0;
        if (nx > right - (int32_t)WM_MIN_W)
            nx = right - (int32_t)WM_MIN_W;
        if (right - nx > (int32_t)WM_MAX_W)
            nx = right - (int32_t)WM_MAX_W;
        *x = (uint32_t)nx;
        *w = (uint32_t)(right - nx);
    }
    else if ((edge & WM_EDGE_RIGHT) != 0)
    {
        int32_t nr = px + 1;
        if (nr < (int32_t)*x + (int32_t)WM_MIN_W)
            nr = (int32_t)*x + (int32_t)WM_MIN_W;
        if (nr > (int32_t)*x + (int32_t)WM_MAX_W)
            nr = (int32_t)*x + (int32_t)WM_MAX_W;
        if (nr > (int32_t)GUI_W)
            nr = (int32_t)GUI_W;
        *w = (uint32_t)(nr - (int32_t)*x);
    }
    if ((edge & WM_EDGE_BOTTOM) != 0)
    {
        int32_t nb = py + 1;
        if (nb < (int32_t)*y + (int32_t)WM_MIN_H)
            nb = (int32_t)*y + (int32_t)WM_MIN_H;
        if (nb > (int32_t)*y + (int32_t)WM_MAX_H)
            nb = (int32_t)*y + (int32_t)WM_MAX_H;
        if (nb > (int32_t)CHROME_WORK_H)
            nb = (int32_t)CHROME_WORK_H;
        *h = (uint32_t)(nb - (int32_t)*y);
    }
}

/* Move a rect back inside the frame/work area without changing its size.
 * 0 when the size itself is illegal (larger than the work area), which a
 * caller treats as a refused resize rather than a moved window. */
static inline int wm_fit_rect(uint32_t *x, uint32_t *y, uint32_t w, uint32_t h)
{
    if (w == 0u || h == 0u || w > (uint32_t)GUI_W || h > (uint32_t)CHROME_WORK_H)
        return 0;
    if (*x > (uint32_t)GUI_W - w)
        *x = (uint32_t)GUI_W - w;
    if (*y > (uint32_t)CHROME_WORK_H - h)
        *y = (uint32_t)CHROME_WORK_H - h;
    return 1;
}

/* What a press on a taskbar button does, 98 style: a minimized window
 * restores, the active window minimizes, any other window raises. Kept
 * here as a pure function so the policy is host-testable. */
#define WM_TASK_RAISE 0
#define WM_TASK_MIN 1
#define WM_TASK_RESTORE 2

static inline int wm_taskbtn_action(int is_active, int is_minimized)
{
    if (is_minimized)
        return WM_TASK_RESTORE;
    if (is_active)
        return WM_TASK_MIN;
    return WM_TASK_RAISE;
}

static inline uint32_t wm_z_clamp(uint32_t z)
{
    if (z >= (uint32_t)WM_N)
        return (uint32_t)WM_N - 1u;
    return z;
}

static inline uint32_t wm_client_x(uint32_t x)
{
    return chrome_client_x(x);
}

static inline uint32_t wm_client_y(uint32_t y)
{
    return chrome_client_y(y);
}

/* Client origin/height for a window whose menu band (if any) sits between
 * the caption and the client. `menubar` is 0 or 1. The height guard keeps a
 * too-short outer rect from wrapping into a huge client that a surface
 * bound check would then read as valid. */
static inline uint32_t wm_client_y_menu(uint32_t y, int menubar)
{
    return y + (uint32_t)CHROME_H + (menubar ? (uint32_t)CHROME_MENUBAR_H : 0u);
}

static inline uint32_t wm_client_h_menu(uint32_t h, int menubar)
{
    uint32_t band = (uint32_t)WM_CHROME_H + (menubar ? (uint32_t)CHROME_MENUBAR_H : 0u);
    return h > band ? h - band : 0u;
}

static inline uint32_t wm_client_w(uint32_t w)
{
    return chrome_client_w(w);
}

static inline uint32_t wm_client_h(uint32_t h)
{
    return chrome_client_h(h);
}

#endif /* GUI_WM_H */
