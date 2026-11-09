/* userspace/gui/cursor.h - Pointer clamp. No LFB stores. */
#ifndef GUI_CURSOR_H
#define GUI_CURSOR_H

#include <stdint.h>
#include "rect.h"

#define CURSOR_HOT_X 0
#define CURSOR_HOT_Y 0

/* Absolute pointing devices (virtio-tablet) report a normalised axis in
 * 0..32767 instead of a pixel delta. QEMU uses 0x7fff for the tablet, so
 * the mapping is a fixed shift and needs no config-space read - which the
 * display server could not do anyway, because its transport leaf is
 * read-only. value * span stays below 2^32 (32767 * 800 < 2^25). */
#define CURSOR_ABS_MAX 32767u
#define CURSOR_ABS_SHIFT 15u

static inline uint32_t cursor_abs_to_px(uint32_t value, uint32_t span)
{
    uint32_t px;
    if (span == 0u)
        return 0u;
    if (value > CURSOR_ABS_MAX)
        value = CURSOR_ABS_MAX;
    px = (value * span) >> CURSOR_ABS_SHIFT;
    if (px >= span)
        px = span - 1u; /* never let a full-scale report land off the edge */
    return px;
}

static inline uint32_t cursor_clamp_x(int32_t x)
{
    if (x < 0)
        return 0;
    if (x >= (int32_t)GUI_W)
        return (uint32_t)GUI_W - 1u;
    return (uint32_t)x;
}

static inline uint32_t cursor_clamp_y(int32_t y)
{
    if (y < 0)
        return 0;
    if (y >= (int32_t)GUI_H)
        return (uint32_t)GUI_H - 1u;
    return (uint32_t)y;
}

#endif /* GUI_CURSOR_H */
