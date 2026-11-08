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
} wm_info_t;

int wm_create(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
int wm_destroy(uint32_t id);
int wm_raise(uint32_t id);
/* Copy the window record. 0 on success, -1 when unused/out of range. */
int wm_get(uint32_t id, wm_info_t *out);
/* Topmost window containing (px,py), or -1 for the desktop. */
int wm_hit(uint32_t px, uint32_t py);
/* Used windows in paint order (bottom first); returns the count written. */
int wm_order(wm_info_t *out, int cap);
/* Windows that still contribute visible pixels (not fully occluded). */
int wm_compose(void);
/* Legacy alias for wm_compose(). */
int wm_compose_stub(void);

#endif
