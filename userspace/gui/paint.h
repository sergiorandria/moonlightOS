/* userspace/gui/paint.h - MS Paint, the 98 drawing window (window id 5).
 *
 * One canvas, a tool column and the 16-colour palette, laid out the way 98
 * lays them out: tools down the left, colours along the bottom, canvas
 * filling the rest. The tools are the six a mouse-only user needs - pencil,
 * brush, eraser, line, rectangle, ellipse - plus a Clear button.
 *
 * WHERE THE PIXELS LIVE. The canvas is the window's own client surface:
 * Paint owns the pixels it paints and nothing repaints them behind its back,
 * so there is no second framebuffer and no undo buffer (this is a
 * freestanding ELF, and a 368x272 backup would be 400 KB). The consequence
 * is deliberate and visible: line/rectangle/ellipse commit on RELEASE, so
 * there is no rubber-band preview to erase - the anchor is drawn as a small
 * crosshair while the button is held instead.
 *
 * This header is the model and the geometry only: the tool/palette hit
 * tests, which tool is active, the colour table and the stroke state
 * machine. Painting a pixel is the display server's job (gui_hw.c owns the
 * surface writes), so tests/test_apps.c can drive every transition on the
 * host without an LFB.
 *
 * Portable C99, stdint.h only. No allocation, no float, no host calls.
 */
#ifndef GUI_PAINT_H
#define GUI_PAINT_H

#include <stdint.h>

/* ---- geometry (client pixels, the 400x300 cap of a full surface) ------- */
#define PA_CLIENT_W 400u
#define PA_CLIENT_H 300u

#define PA_TOOL_W 32u /* the left tool column */
#define PA_CANVAS_X PA_TOOL_W
#define PA_CANVAS_Y 0u
#define PA_CANVAS_W (PA_CLIENT_W - PA_CANVAS_X) /* 368 */
#define PA_CANVAS_H 272u

#define PA_PAL_Y PA_CANVAS_H                 /* colour band under the canvas */
#define PA_PAL_H (PA_CLIENT_H - PA_PAL_Y)    /* 28 */

#define PA_TOOL_N 6
#define PA_TOOL_BTN 26u
#define PA_TOOL_X 3u
#define PA_TOOL_GAP 2u

/* Top of tool button i in the column. */
#define PA_TOOL_Y(i) (3u + (uint32_t)(i) * (PA_TOOL_BTN + PA_TOOL_GAP))

#define PA_CLEAR_X PA_TOOL_X
#define PA_CLEAR_Y (PA_TOOL_Y(PA_TOOL_N - 1) + PA_TOOL_BTN + 6u)
#define PA_CLEAR_W PA_TOOL_BTN
#define PA_CLEAR_H PA_TOOL_BTN

/* Current colour: a 26x26 frame with the swatch inset, the way 98 shows the
 * drawing colour over the band. */
#define PA_FG_X PA_TOOL_X
#define PA_FG_Y (PA_CLEAR_Y + PA_CLEAR_H + 6u)
#define PA_FG_W PA_TOOL_BTN
#define PA_FG_H PA_TOOL_BTN

#define PA_SW_N 16
#define PA_SW_W 20u
#define PA_SW_H 22u
#define PA_SW_X0 (PA_TOOL_W + 4u) /* 36 */
#define PA_SW_DX 22u              /* 20px swatch + 2px gap */
#define PA_SW_Y (PA_PAL_Y + 3u)

/* ---- tools ------------------------------------------------------------ */
#define PA_TOOL_PENCIL 0
#define PA_TOOL_BRUSH 1
#define PA_TOOL_ERASER 2
#define PA_TOOL_LINE 3
#define PA_TOOL_RECT 4
#define PA_TOOL_ELLIPSE 5

/* What a press resolved to. */
#define PA_ACT_NONE 0
#define PA_ACT_TOOL 1  /* tool column: the active tool changed */
#define PA_ACT_COLOR 2 /* palette: the drawing colour changed */
#define PA_ACT_CLEAR 3 /* Clear button: wipe the canvas */
#define PA_ACT_DOWN 4  /* canvas: a stroke started (the caller plots it) */

/* ---- palette ---------------------------------------------------------- *
 * The 16 colours of the 98 palette, in the order the palette band shows
 * them. Index 0 is the black a fresh window draws with. */
static const uint32_t pa_palette[PA_SW_N] = {
    0x000000u, 0x800000u, 0x008000u, 0x808000u,
    0x000080u, 0x800080u, 0x008080u, 0xC0C0C0u,
    0x808080u, 0xFF0000u, 0x00FF00u, 0xFFFF00u,
    0x0000FFu, 0xFF00FFu, 0x00FFFFu, 0xFFFFFFu,
};

static inline uint32_t pa_color(uint32_t i)
{
    return pa_palette[i & 0xFu];
}

typedef struct
{
    uint8_t tool;    /* PA_TOOL_* */
    uint8_t fg;      /* palette index 0..15 */
    uint8_t drawing; /* 1 while the left button holds a stroke */
    int16_t ax, ay;  /* stroke anchor, canvas-local */
    int16_t lx, ly;  /* last freehand point, canvas-local */
} pa_t;

static inline void pa_init(pa_t *p)
{
    p->tool = (uint8_t)PA_TOOL_PENCIL;
    p->fg = 0u;
    p->drawing = 0u;
    p->ax = p->ay = p->lx = p->ly = 0;
}

static inline int pa_canvas_ok(uint32_t x, uint32_t y)
{
    return x >= PA_CANVAS_X && x < PA_CLIENT_W && y < PA_CANVAS_H;
}

/* Tool button i's rectangle (client pixels). */
static inline void pa_tool_rect(int i, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h)
{
    *x = PA_TOOL_X;
    *y = PA_TOOL_Y(i);
    *w = PA_TOOL_BTN;
    *h = PA_TOOL_BTN;
}

/* Which tool button is under (x,y), or -1. */
static inline int pa_tool_at(uint32_t x, uint32_t y)
{
    int i;
    for (i = 0; i < PA_TOOL_N; i++) /* bound: PA_TOOL_N */
    {
        uint32_t bx, by, bw, bh;
        pa_tool_rect(i, &bx, &by, &bw, &bh);
        if (x >= bx && x < bx + bw && y >= by && y < by + bh)
            return i;
    }
    return -1;
}

static inline int pa_clear_at(uint32_t x, uint32_t y)
{
    return x >= PA_CLEAR_X && x < PA_CLEAR_X + PA_CLEAR_W &&
           y >= PA_CLEAR_Y && y < PA_CLEAR_Y + PA_CLEAR_H;
}

static inline void pa_swatch_rect(int i, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h)
{
    *x = PA_SW_X0 + (uint32_t)i * PA_SW_DX;
    *y = PA_SW_Y;
    *w = PA_SW_W;
    *h = PA_SW_H;
}

/* Palette index under (x,y), or -1. */
static inline int pa_swatch_at(uint32_t x, uint32_t y)
{
    int i;
    for (i = 0; i < PA_SW_N; i++) /* bound: PA_SW_N */
    {
        uint32_t bx, by, bw, bh;
        pa_swatch_rect(i, &bx, &by, &bw, &bh);
        if (x >= bx && x < bx + bw && y >= by && y < by + bh)
            return i;
    }
    return -1;
}

/* The colour a stroke plots with. */
static inline uint32_t pa_pen_rgb(const pa_t *p)
{
    return pa_color(p->fg);
}

/* Brush radius in pixels for the freehand tools: pencil 1, brush 2, eraser
 * 5. Blobs are square, of side 2r+1, centred on the point. */
static inline int pa_radius(uint8_t tool)
{
    if (tool == (uint8_t)PA_TOOL_BRUSH)
        return 2;
    if (tool == (uint8_t)PA_TOOL_ERASER)
        return 5;
    return 1;
}

/* Eraser paints the background: the canvas is blank white to start with. */
#define PA_BG_RGB 0xFFFFFFu

static inline int pa_is_shape(uint8_t tool)
{
    return tool == (uint8_t)PA_TOOL_LINE || tool == (uint8_t)PA_TOOL_RECT ||
           tool == (uint8_t)PA_TOOL_ELLIPSE;
}

/* Resolve one press. Tool/colour/Clear act immediately; a press on the
 * canvas begins a stroke (anchor = last = the press point) and is reported
 * as PA_ACT_DOWN so the caller can plot the first dot. */
static inline int pa_press(pa_t *p, uint32_t x, uint32_t y)
{
    int t = pa_tool_at(x, y);
    int c;
    if (t >= 0)
    {
        p->tool = (uint8_t)t;
        p->drawing = 0u;
        return PA_ACT_TOOL;
    }
    if (pa_clear_at(x, y))
    {
        p->drawing = 0u;
        return PA_ACT_CLEAR;
    }
    c = pa_swatch_at(x, y);
    if (c >= 0)
    {
        p->fg = (uint8_t)c;
        return PA_ACT_COLOR;
    }
    if (pa_canvas_ok(x, y))
    {
        p->drawing = 1u;
        p->ax = (int16_t)x;
        p->ay = (int16_t)y;
        p->lx = (int16_t)x;
        p->ly = (int16_t)y;
        return PA_ACT_DOWN;
    }
    return PA_ACT_NONE;
}

/* Motion with the button held. Freehand tools return 1 and advance the last
 * point (the caller strokes a segment from the previous point); a shape
 * tool returns 0, because its outline is committed on release. */
static inline int pa_move(pa_t *p, uint32_t x, uint32_t y)
{
    if (!p->drawing || !pa_canvas_ok(x, y))
        return 0;
    if (pa_is_shape(p->tool))
        return 0;
    if ((int16_t)x == p->lx && (int16_t)y == p->ly)
        return 0;
    p->lx = (int16_t)x;
    p->ly = (int16_t)y;
    return 1;
}

/* Release: 1 when the release completed a shape (the caller draws it from
 * the anchor to (x,y)), 0 for a freehand stroke, which already painted. */
static inline int pa_release(pa_t *p, uint32_t x, uint32_t y)
{
    int shape;
    if (!p->drawing)
        return 0;
    p->drawing = 0u;
    if (!pa_canvas_ok(x, y))
        return 0;
    shape = pa_is_shape(p->tool);
    p->lx = (int16_t)x;
    p->ly = (int16_t)y;
    return shape;
}

/* The nine pixels of the anchor crosshair, so a shape tool marks where the
 * shape will start without a rubber band to erase. */
static inline void pa_crosshair(const pa_t *p, int16_t *xs, int16_t *ys, int *n)
{
    static const int8_t off[9][2] = {
        {0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    int i;
    for (i = 0; i < 9; i++) /* bound: 9 */
    {
        xs[i] = (int16_t)(p->ax + off[i][0]);
        ys[i] = (int16_t)(p->ay + off[i][1]);
    }
    *n = 9;
}

#endif /* GUI_PAINT_H */
