/* userspace/gui/compositor.h - Window-manager API (userspace only).
 * Pure bookkeeping: compositor.c never touches a pixel. The display server
 * (gui_hw.c) asks for the z-ordered window list and does the painting. */
#ifndef GUI_COMPOSITOR_H
#define GUI_COMPOSITOR_H

#include "wm.h"

typedef struct
{
    uint32_t id;
    uint32_t x, y, w, h; /* outer rect (chrome included) */
    char title[WM_TITLE_MAX];
    uint8_t menubar; /* 1 when the menu band sits between caption and client */
    uint8_t maximized; /* outer rect is the whole work area (see wm_commit_maximize) */
} wm_info_t;

/* Owner of a window created by the display server itself (the legacy
 * server-hosted apps and the console). Client windows record the tid that
 * created them. */
#define WM_OWNER_SERVER 0xFEu
#define WM_OWNER_NONE 0xFFu

int wm_create(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
/* Same, but records `owner` (the creating tid). Client RPCs may only paint,
 * retitle, raise or destroy the windows they own, which is what keeps two
 * app compartments from scribbling on each other's surfaces. */
int wm_create_owned(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint8_t owner);
/* First free CLIENT window id (a slot with a surface, never the console),
 * or -1 when the desktop is full. */
int wm_alloc_id(void);
/* Owning tid, WM_OWNER_SERVER for a server window, or WM_OWNER_NONE when
 * the id is unused/out of range. */
int wm_owner(uint32_t id);
/* Destroy every window owned by `owner`; returns how many were destroyed. */
int wm_destroy_owned(uint8_t owner);
/* Same, but keep `keep` (a window id, or WM_N for none). A spawned tid may
 * recycle a slot whose previous app died without closing its window, and the
 * child can create its own window before the launch call returns: reaping by
 * tid after SPAWN would race that create. The WM_CREATE path instead keeps
 * the window being created and drops the tid's older ones. */
int wm_destroy_owned_except(uint8_t owner, uint32_t keep);
int wm_destroy(uint32_t id);
int wm_raise(uint32_t id);
/* Copy the window record. 0 on success, -1 when unused/out of range. */
int wm_get(uint32_t id, wm_info_t *out);
/* Replace up to four title bytes at `off`; NUL-terminated. A new window is
 * titled "Window N" until its owner names it. */
int wm_set_title(uint32_t id, uint32_t off, uint32_t chars);
/* Move the outer rect (title-bar drag). The size is unchanged, so a drag
 * can never resize the client surface; the caller clamps via wm_drag_*(). */
int wm_move(uint32_t id, uint32_t x, uint32_t y);
/* Give the window a new outer rect (border drag or maximize). The caller
 * has already clamped it and reallocated the surface; this only records
 * the geometry, so painting, hit-testing and occlusion all see the new
 * size. The id and placement rules are validated again here. */
int wm_resize(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
/* Declare (or clear) the non-client menu band. The outer rect already
 * includes it when the window was created; the flag exists so painting and
 * input agree on where the client starts. */
int wm_set_menubar(uint32_t id, int on);
/* Hide a window without destroying it; the taskbar button brings it back. */
int wm_minimize(uint32_t id);
int wm_restore(uint32_t id);
int wm_minimized(uint32_t id);
/* The outer rect a maximize toggle would move `id` to: the whole work area
 * (0, 0, GUI_W, CHROME_WORK_H) when restoring is not pending, the saved
 * pre-maximize rect when it is. Pure read: gui_window_toggle_maximize owns
 * the surface reallocation between this and wm_commit_maximize. */
int wm_maximize_target(uint32_t id, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
/* Record the outcome of a toggle whose rect change already succeeded.
 * `before` is the wm_info_t captured before the change: maximizing saves
 * its rect as the restore rect, restoring just clears the flag. */
int wm_commit_maximize(uint32_t id, const wm_info_t *before);
/* Clear the maximized flag (an app-requested or border-drag resize of a
 * maximized window ends the maximized state; its saved rect goes stale). */
int wm_set_maximized(uint32_t id, int on);
/* Topmost window contributing pixels, or -1 for the desktop. This is the
 * Z-ORDER answer (taskbar, Alt+F4); the active CAPTION is wm_focused(). */
int wm_active(void);
/* Keyboard focus: the window that owns key input and draws the active
 * (navy) caption band. Negative clears it - the desktop/console then owns
 * the keyboard. Setting focus validates the id, returns 0/-1, and un-
 * minimizes the window so a click can never focus something invisible. */
int wm_set_focus(int id);
/* Focused window id, or -1 when the desktop has it. A window that was
 * destroyed or minimized since it took focus is not reported. */
int wm_focused(void);
/* Topmost window containing (px,py), or -1 for the desktop. */
int wm_hit(uint32_t px, uint32_t py);
/* Window ids in paint order (bottom first); returns the count written.
 * Ids only: no record is copied here, so paint order costs no libc call
 * in the freestanding build. */
int wm_order(uint32_t *out, int cap);
/* Windows that still contribute visible pixels (not fully occluded). */
int wm_compose(void);

#endif
