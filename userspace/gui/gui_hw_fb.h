/*
 * gui_hw_fb.h - font, framebuffer helpers and client-surface geometry.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_FB_H
#define GUI_HW_FB_H

/* ---- 8×16 VGA bitmap font --------------------------------------------- *
 * Each entry: 16 bytes, one per scanline, bit7 = leftmost pixel.          */
#include "font_ui.h"

/* ---- framebuffer helpers ---------------------------------------------- */
#define FONT_W CONSOLE_CELL_W
#define FONT_H CONSOLE_CELL_H

_Static_assert(FB_WIDTH == DISPLAY_W && FB_HEIGHT == DISPLAY_H, "framebuffer and shared display layout must agree");
_Static_assert(CONSOLE_PX_Y + CONSOLE_PX_H <= CHROME_WORK_H, "console box must clear the taskbar");
_Static_assert(CONSOLE_PX_X + CONSOLE_PX_W < GUI_W, "console box must fit the frame");

static volatile uint32_t *lfb = (volatile uint32_t *)GUI_LFB_UVA;
/* Terminal/desktop surface in the compositor arena. All console painting
 * goes here; present() copies it to the LFB and overlays the windows. */
static uint32_t *fb = (uint32_t *)GUI_TERM_VA;
/* Frame damage. Console paint only changes terminal rows, so present() can
 * copy those rows instead of the whole 1.9 MB surface; a window operation
 * (create/destroy/raise/fill/text) needs a full recompose because it changes
 * the chrome and the z-order. */
static int frame_dirty = 1;
static uint32_t dirty_y0;
static uint32_t dirty_y1;

/* The in-kernel compositor self-test (thread 0) creates two windows, fills
 * and titles them, composes and destroys them, so the boot gate proves the
 * client RPC path end to end. Presenting any frame in the middle of that
 * chain puts two scaffolding windows ("Files", "Monitor") on the desktop
 * while the machine powers up, which is not something a user asked to see.
 * A window created by the self-test thread therefore keeps the frame
 * deferred; the last destroy releases it, and by then the scene contains
 * only the desktop. The serial output is unaffected - "composed ok" still
 * proves the chain. Real applications are compartments and never go
 * through this path, so the deferral is invisible to them. */
static int selftest_windows;
static int selftest_quiet;
#define SELFTEST_QUIET_MAX 256 /* watchdog: a stuck demo must not freeze the desktop */

/* Silent paint (GUI_RPC_SILENT) is a client batching its own repaint: the app
 * sends several paint calls by ASEND and ends the batch with a blocking
 * COMPOSE. Holding the composite until that COMPOSE turns a window's full
 * repaint into one frame instead of one frame per rectangle. If a batch never
 * arrives (an app died mid-paint), the watchdog shows the frame anyway. */
static int defer_present;
static unsigned defer_quiet;
#define DEFER_QUIET_MAX 64 /* watchdog: a dropped batch must not freeze the frame */

static void fb_damage(uint32_t y0, uint32_t y1)
{
    if (y0 > (uint32_t)FB_HEIGHT)
        y0 = (uint32_t)FB_HEIGHT;
    if (y1 > (uint32_t)FB_HEIGHT)
        y1 = (uint32_t)FB_HEIGHT;
    if (y0 >= y1)
        return;
    if (y0 < dirty_y0)
        dirty_y0 = y0;
    if (y1 > dirty_y1)
        dirty_y1 = y1;
}

/* Window client surfaces (S4d/S4h). The arena is owned by surf.h's first-fit
 * allocator: a window's surface exists from its WM_CREATE to its destroy, and
 * its size is whatever the client asked for (up to the work area). These
 * wrappers keep the paint code reading one home for the geometry. */
static surf_pool_t surf_pool;

static inline uint32_t *surf_base(uint32_t sid)
{
    return (uint32_t *)(unsigned long)surf_pool_va(&surf_pool, sid);
}

static inline uint32_t surf_stride(uint32_t sid)
{
    return surf_pool_stride(&surf_pool, sid);
}

/* Defined with the other surface painters below; the console painters sit
 * above them and fill through this. */
static void surf_fill_rect(uint32_t sid, uint32_t x, uint32_t y,
                           uint32_t w, uint32_t h, uint32_t rgb);

static inline int surf_fill_ok(uint32_t sid, uint32_t cw, uint32_t ch, uint32_t x, uint32_t y,
                               uint32_t w, uint32_t h)
{
    return surf_pool_fill_ok(&surf_pool, sid, cw, ch, x, y, w, h);
}

static inline int surf_window_ok(uint32_t sid, uint32_t cw, uint32_t ch)
{
    uint32_t wh;
    if (!surf_id_ok(sid) || cw > 0xFFFFu || ch > 0xFFFFu)
        return 0;
    wh = (cw << 16) | ch;
    return surf_wh_ok(wh) && surf_pool_fit(&surf_pool, cw, ch);
}

/* Free the surface of any window id the compositor no longer holds. Called
 * after a destroy and after the create-time reap: a window's surface can
 * never outlive its window, and no destroy path has to remember which ids it
 * took down (wm_destroy_owned_except destroys by side effect). */
static void gui_surfaces_gc(void)
{
    uint32_t sid;
    for (sid = 0; sid < (uint32_t)SURF_N; sid++) /* bound: SURF_N */
    {
        wm_info_t wi;
        if (surf_pool_live(&surf_pool, sid) && wm_get(sid, &wi) != 0)
            surf_pool_free(&surf_pool, sid);
    }
}

/* Take the client surface for a window id that is about to be created.
 * Every window owns one now, the console (id 9) included: its 640x400
 * surface is allocated here at boot instead of living in the desktop
 * surface, which is what lets it move/resize/maximize like any app.
 * 0 on success, -1 when the id is busy or no arena run fits cw x ch; the
 * caller must then refuse the create instead of painting into nothing. */
static int surf_acquire(uint32_t id, uint32_t cw, uint32_t ch)
{
    return surf_pool_alloc(&surf_pool, id, cw, ch);
}

/* Rectangle fill: clip once via rect_clip_fill, then unchecked inner.
 * Dispatch/FILL paths already validate, but boot/header callers pass
 * raw pixels — clipping here keeps one safe entry point. Inner writes
 * skip per-pixel bounds tests (clip guarantees x+w<=800, y+h<=600).
 * Ref: Bochs VGA 800x600x32 linear LFB. */
static inline void fb_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t cx, cy, cw, ch, r, c;
    uint32_t v = 0xFF000000u | rgb;
    if (!rect_clip_fill(x, y, w, h, &cx, &cy, &cw, &ch))
        return;
    for (r = 0; r < ch; r++) /* bound: 600 */
        for (c = 0; c < cw; c++) /* bound: 800 */
            fb[(cy + r) * FB_WIDTH + (cx + c)] = v;
    fb_damage(cy, cy + ch);
}

/* Advance for one glyph in UI text (chrome and surfaces). The console keeps
 * the fixed cell grid: a terminal grid that reflows by glyph width is not a
 * grid. */
static inline uint32_t ui_adv(char c)
{
    unsigned idx = (unsigned)(unsigned char)c;
    if (idx >= 128u)
        idx = 0u;
    return text_adv(c, gui_font8x16[idx]);
}

/* Pixels a run occupies. Callers that position a box around a caption use
 * this instead of len*FONT_W. */
static uint32_t ui_text_w(const char *s)
{
    uint32_t w = 0, i;
    for (i = 0; s[i] != '\0' && i < 96u; i++) /* bound: 96 */
        w += ui_adv(s[i]);
    return w;
}

static uint32_t ui_text_n_w(const char *s, uint32_t n)
{
    uint32_t w = 0, i;
    for (i = 0; i < n && i < 96u; i++) /* bound: 96 */
        w += ui_adv(s[i]);
    return w;
}

/* One 8x16 glyph into an arbitrary stride surface. Precondition (callers
 * clip first): x+8 <= cw, y+16 <= ch, so the inner loops stay unchecked. */
static inline void glyph_at(uint32_t *base, uint32_t stride, uint32_t x, uint32_t y,
                            char c, uint32_t fg, uint32_t bg)
{
    unsigned idx = (unsigned)(unsigned char)c;
    const uint8_t *glyph;
    uint32_t gy, gx;
    if (idx >= 128u)
        idx = 0u;
    glyph = gui_font8x16[idx];
    for (gy = 0; gy < (uint32_t)FONT_H; gy++) /* bound: 16 */
    {
        uint8_t bits = glyph[gy];
        uint32_t *dst = &base[(y + gy) * stride + x];
        for (gx = 0; gx < (uint32_t)FONT_W; gx++) /* bound: 8 */
            dst[gx] = 0xFF000000u | (((bits & (0x80u >> gx)) != 0u) ? (fg & 0x00FFFFFFu) : (bg & 0x00FFFFFFu));
    }
}

/* Ink-only glyph for UI text: set bits are painted, clear bits keep whatever
 * the caller painted underneath. That transparent background is what makes a
 * gradient title bar possible, and `bold` double-strikes one pixel to the
 * right - the only weight an 8x16 bitmap font has. `w` is the glyph's
 * advance; the caller guarantees x+w (+1 when bold) stays inside the rect.
 * glyph_at above stays the opaque, fixed-cell painter the console uses. */
static void glyph_span(uint32_t *base, uint32_t stride, uint32_t x, uint32_t y,
                       char c, uint32_t w, uint32_t fg, int bold)
{
    unsigned idx = (unsigned)(unsigned char)c;
    const uint8_t *glyph;
    uint32_t gy, gx;
    if (idx >= 128u)
        idx = 0u;
    glyph = gui_font8x16[idx];
    for (gy = 0; gy < (uint32_t)FONT_H; gy++) /* bound: 16 */
    {
        uint8_t bits = glyph[gy];
        uint32_t *dst = &base[(y + gy) * stride + x];
        for (gx = 0; gx < w; gx++) /* bound: 8 */
        {
            if ((bits & (0x80u >> gx)) == 0u)
                continue;
            dst[gx] = 0xFF000000u | fg;
            if (bold)
                dst[gx + 1u] = 0xFF000000u | fg;
        }
    }
}

#endif /* GUI_HW_FB_H */
