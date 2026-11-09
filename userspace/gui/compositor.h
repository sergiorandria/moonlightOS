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
} wm_info_t;

int wm_create(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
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
/* Hide a window without destroying it; the taskbar button brings it back. */
int wm_minimize(uint32_t id);
int wm_restore(uint32_t id);
int wm_minimized(uint32_t id);
/* Topmost window contributing pixels (the one whose title bar is active),
 * or -1 for the desktop. */
int wm_active(void);
/* Topmost window containing (px,py), or -1 for the desktop. */
int wm_hit(uint32_t px, uint32_t py);
/* Window ids in paint order (bottom first); returns the count written.
 * Ids only: no record is copied here, so paint order costs no libc call
 * in the freestanding build. */
int wm_order(uint32_t *out, int cap);
/* Windows that still contribute visible pixels (not fully occluded). */
int wm_compose(void);

#endif
