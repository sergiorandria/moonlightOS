/*
 * gui_hw.c - Display server (production microkernel version)
 *
 * Thread 10: owns the framebuffer (Bochs VGA), VirtIO keyboard and mouse.
 * Does NOT perform shell logic or line discipline — those belong to the shell
 * (thread 1) and TTY service (thread 4) respectively.
 *
 * Display pipeline (microkernel IPC):
 *   console -> MSG_CONSOLE_* (PUTS/FILL/CURSOR/SCROLL) -> terminal surface
 *   client  -> GUI_RPC_WM_*  (create/fill/text/raise/compose) -> window surface
 *   present(): full recompose of the back frame (terminal surface, windows,
 *              taskbar, pointer), then ONE VBE Y_OFFSET flip
 *
 * The console and windows never touch the LFB: they paint into the RAM
 * compositor arena the kernel maps only into this thread (S4d), and
 * present() is the one place that writes the 800x600x32 frame. A window is
 * an opaque chrome frame plus a client surface; it can be raised by
 * clicking it, and the terminal pixels under it stay intact, so a raise or
 * destroy always recomposes correctly.
 *
 * Double buffering (S4g): the display is programmed as an 800x1200 virtual
 * screen whose two 600-row halves are the compositor's frames, and a flip is
 * one write to VBE_DISPI_INDEX_Y_OFFSET. Nothing is ever painted into the
 * buffer being scanned out, so the flicker/tearing of the old single-buffer
 * path (a whole 1.9 MB frame going out over MMIO piece by piece) cannot
 * happen. The pointer is painted into the back frame like every other layer
 * (no save-under): a move marks the frame dirty and the next present carries
 * the arrow, so the sprite can never be left behind in a frame that is no
 * longer scanned out.
 *
 * Key bug fixes applied here:
 *   1. PCIe ECAM addressing: bus<<20 | devfn<<12 (one 4KB config page per
 *      function). The old dense (dev*2048 + fn*256) formula only happened
 *      to alias the bochs config word and found no device by its real slot.
 *   2. Vendor/device byte order: PCI id word is vendor=low16, device=high16.
 *      0x1234 | (0x1111<<16) = 0x11111234 — the comparison was correct but
 *      the scan missed the device due to bug 1.
 *   3. Real 8×16 VGA bitmap font instead of solid-colour blocks.
 *   4. Input init is fail-soft: if kbd or mouse is absent the GUI continues
 *      rather than parking forever.
 *   5. Display bind is fail-closed (D5): this server assigns BAR0/BAR2 and
 *      programs the VBE mode; a failed check parks it before any LFB write
 *      and before "GUI: desktop ready".
 */

#include "calc.h"
#include "chrome.h"
#include "clock.h"
#include "compositor.h"
#include "ctrl.h"
#include "display.h"
#include "editor.h"
#include "explorer.h"
#include "charmap.h"
#include "mines.h"
#include "menu.h"
#include "moon_wall.h"
#include "browser.h"
#include "browser_tunnel.h"
#include "../lib/moonlight.h"
#include "paint.h"
#include "solitaire.h"
#include "icons.h"
#include "input.h"
#include "pci.h"
#include "rect.h"
#include "services/ipc_helpers.h"
#include "services/ipc_protocol.h"
#include "services/v2_uabi.h" /* syscall numbers + ecall stubs, shared */
#include "services/u_log.h"      /* level policy: terminal = dmesg, not a trace */
#include "surf.h"
#include "text.h"
#include "virtio_input.h"
#include "wm.h"
#include <stdint.h>

#ifndef NULL
#define NULL ((void *)0)
#endif

/* ---- display geometry -------------------------------------------------- */
#define GUI_TID 10
#define GUI_LFB_UVA 0x80C00000UL  /* framebuffer window (Bochs BAR0), MMIO */
/* S4g double buffer: the second frame starts one frame into VRAM (1,920,000
 * bytes, mirror of kernel/platform.h). The window is page mapped, so the frame
 * begins GUI_LFB2_OFF bytes into it - painting at the window base would smear
 * the image by that remainder. */
#define GUI_LFB2_UVA 0x80A00000UL
#define GUI_LFB2_OFF (FB_WIDTH * FB_HEIGHT * 4u % 4096u)
#define GUI_LFB2_FRAME_UVA (GUI_LFB2_UVA + GUI_LFB2_OFF)
#define GUI_ECAM_UVA 0x80E00000UL /* display function's config page only */
#define GUI_VBE_UVA 0x80E01000UL  /* Bochs VBE register file (BAR2 page) */
/* KBD_MMIO_UVA / MOUSE_MMIO_UVA from virtio_input.h */

/* S4d/S4h compositor arena (mirror of kernel/kinternal.h + surf.h). The
 * display server owns this RAM; the kernel maps it with megapage leaves and
 * two page tables. The window allocator (surf.h) owns segments 0..2. */
#define GUI_TERM_VA 0x81800000UL /* terminal/desktop surface, 800x600x4 */
#define GUI_WIN_VA SURF_SEG0_VA  /* first window-surface segment */

#define FB_WIDTH 800
#define FB_HEIGHT 600
#define FB_PIXELS (FB_WIDTH * FB_HEIGHT)

/* ---- IRQ notify bits --------------------------------------------------- */
#define KBD_IRQ_BIT 0x4UL
#define MOUSE_IRQ_BIT 0x8UL
#define SERIAL_IRQ_BIT 0x100UL /* UART0 RX (kernel/platform.h) */
/* Not an IRQ: the kernel's tick hands out this bit every 6 s so the tray
 * clock advances while the desktop is idle (kernel/sched.c clock_wake_display,
 * bit value in kernel/kinternal.h V2_CLOCK_WAKE_BIT). It is a notify, so it
 * arrives on the same WAIT return as the device bits. */
#define CLOCK_IRQ_BIT 0x20UL

/* ---- UART0 (16550) serial input ---------------------------------------- */
#define UART_RBR 0u  /* receive buffer (read) */
#define UART_IER 1u  /* interrupt enable (write) */
#define UART_LSR 5u  /* line status (read) */
#define UART_LSR_DR 0x01u
#define UART_IER_RX 0x01u

static volatile uint8_t *const serial_regs = (volatile uint8_t *)SERIAL_MMIO_UVA;
static int serial_kbd_ready;

/* Input presence, read by the taskbar's status widgets: the tray must show
 * the device set the server actually bound, so these are file-scope rather
 * than locals of gui_main. */
static int kbd_ready;
static int mouse_ready;

/* ---- wall clock (taskbar tray) -----------------------------------------
 * One read-only MMIO page (clock.h) and the string last painted. The kernel
 * maps the Goldfish RTC here; nothing in this file writes it. */
static volatile uint32_t *const rtc_regs = (volatile uint32_t *)RTC_MMIO_UVA;
static char tray_clock[9] = CLOCK_NO_TIME;

static int clock_text_equal(const char *a, const char *b)
{
    int i;
    for (i = 0; i < 8; i++) /* bound: tray_clock capacity */
    {
        if (a[i] != b[i])
            return 0;
        if (a[i] == '\0')
            return 1;
    }
    return 1;
}

/* Re-read the wall clock; returns 1 when the painted text changed.
 *
 * A minute is the smallest unit the tray shows, so a poll that lands inside
 * the same minute returns 0 and the frame stays clean: the 6 s tick wake
 * costs one RTC read and no recomposite. An unusable sample paints
 * CLOCK_NO_TIME (clock.h) rather than a made-up time. */
static int tray_clock_sync(void)
{
    char buf[9];
    int i;

    if (!clock_format(buf, (int)sizeof(buf), clock_rtc_ns(rtc_regs)))
    {
        for (i = 0; i < 5; i++) /* bound: CLOCK_NO_TIME is 5 chars */
            buf[i] = CLOCK_NO_TIME[i];
        buf[5] = '\0';
    }
    if (clock_text_equal(buf, tray_clock))
        return 0;
    for (i = 0; i < 9; i++) /* bound: tray_clock capacity */
    {
        tray_clock[i] = buf[i];
        if (buf[i] == '\0')
            break;
    }
    return 1;
}

/* Open the UART's data-available interrupt. The kernel maps the page RW and
 * routes IRQ 10 to this thread; a stale byte left in the FIFO is dropped so
 * it cannot fabricate a phantom key at boot. */
static int serial_input_init(void)
{
    (void)serial_regs[UART_LSR];
    (void)serial_regs[UART_RBR];
    serial_regs[UART_IER] = UART_IER_RX;
    return 1;
}

/* Turn one serial byte into the same key event a virtio key produces.
 * Terminals send CR for Enter and DEL for Backspace; the line discipline
 * (TTY) expects the canonical control codes keycode_to_ascii() emits. */
static void gui_send_serial_key(uint8_t ch)
{
    if (ch == '\r')
        ch = '\n';
    else if (ch == 0x7Fu)
        ch = 0x08u;
    /* No marker here: this byte came from the UART, so a marker would echo
     * "GUI: KEY" into the very terminal the user is typing in and corrupt
     * the line. The console's own mirror/echo is the observable proof. */
    gui_send_key_event(0, (uint32_t)ch, 0u, 1u);
}

/* Drain every pending RX byte (bounded: a stuck LSR cannot spin forever). */
static void serial_input_drain(void)
{
    unsigned guard = 0;
    while ((serial_regs[UART_LSR] & UART_LSR_DR) && guard++ < 256u)
        gui_send_serial_key(serial_regs[UART_RBR]);
}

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
 * proves the chain. Real applications are server-hosted and never go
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

static inline uint32_t surf_max_w(uint32_t sid)
{
    return surf_pool_w(&surf_pool, sid);
}

static inline uint32_t surf_max_h(uint32_t sid)
{
    return surf_pool_h(&surf_pool, sid);
}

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
 * The console (id 9) is the one window with no surface: its client is the
 * store in the desktop surface, so acquiring one is a no-op success.
 * 0 on success, -1 when the id is busy or no arena run fits cw x ch; the
 * caller must then refuse the create instead of painting into nothing. */
static int surf_acquire(uint32_t id, uint32_t cw, uint32_t ch)
{
    if (id == (uint32_t)WM_CONSOLE_ID)
        return 0;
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

/* ---- console window (S4e) ---------------------------------------------- *
 * The console service paints an 80x25 grid into a box the display server
 * owns (services/ipc_protocol.h); this server frames that box with the
 * same 98 chrome as every window. Every console RPC below is translated
 * from box coordinates into
 * screen pixels here and clipped to the client box, so no console message
 * can paint over the desktop, the frame or the taskbar.
 *
 * con_bg follows the last console FILL: it is the colour the console clears
 * to, so cursor erases and scrolled-in rows match instead of guessing. */
static uint32_t con_bg = 0x000000u;

static inline int con_cell_ok(uint32_t col, uint32_t row)
{
    return col < (uint32_t)CONSOLE_GRID_COLS && row < (uint32_t)CONSOLE_GRID_ROWS;
}

static inline uint32_t con_px_x(uint32_t col)
{
    return (uint32_t)CONSOLE_PX_X + col * (uint32_t)FONT_W;
}

static inline uint32_t con_px_y(uint32_t row)
{
    return (uint32_t)CONSOLE_PX_Y + row * (uint32_t)FONT_H;
}

/* Fill inside the client box: clamp to the box, then one unchecked fill. */
static void con_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t x1, y1;
    if (x >= (uint32_t)CONSOLE_PX_W || y >= (uint32_t)CONSOLE_PX_H)
        return;
    x1 = x + w;
    y1 = y + h;
    if (x1 > (uint32_t)CONSOLE_PX_W || x1 < x)
        x1 = (uint32_t)CONSOLE_PX_W;
    if (y1 > (uint32_t)CONSOLE_PX_H || y1 < y)
        y1 = (uint32_t)CONSOLE_PX_H;
    if (x1 <= x || y1 <= y)
        return;
    fb_fill((uint32_t)CONSOLE_PX_X + x, (uint32_t)CONSOLE_PX_Y + y, x1 - x, y1 - y, rgb);
}

/* Scroll the box up by n text rows in one pass (destination rows are above
 * source rows, so the forward copy is memmove-safe), then clear the rows
 * that scrolled in. Rows outside the box — desktop, frame, taskbar — are
 * never touched, where the old version scrolled the whole framebuffer. */
static void con_scroll_n(uint32_t n)
{
    uint32_t shift, rows, r, c;
    if (n == 0u)
        return;
    if (n > (uint32_t)CONSOLE_GRID_ROWS)
        n = (uint32_t)CONSOLE_GRID_ROWS;
    shift = n * (uint32_t)FONT_H;
    rows = (uint32_t)CONSOLE_PX_H - shift;
    for (r = 0; r < rows; r++) /* bound: 400 */
    {
        uint32_t *dst = &fb[(CONSOLE_PX_Y + r) * FB_WIDTH + CONSOLE_PX_X];
        const uint32_t *src = &fb[(CONSOLE_PX_Y + r + shift) * FB_WIDTH + CONSOLE_PX_X];
        for (c = 0; c < (uint32_t)CONSOLE_PX_W; c++) /* bound: 640 */
            dst[c] = src[c];
    }
    con_fill(0, rows, (uint32_t)CONSOLE_PX_W, shift, con_bg);
    fb_damage((uint32_t)CONSOLE_PX_Y, (uint32_t)CONSOLE_PX_Y + (uint32_t)CONSOLE_PX_H);
}

/* One console cell. The cell is bounds-checked once here, so glyph_at's
 * inner loops stay unchecked. */
static void con_glyph(char c, uint32_t col, uint32_t row, uint32_t fg, uint32_t bg)
{
    if (!con_cell_ok(col, row))
        return;
    glyph_at(fb, FB_WIDTH, con_px_x(col), con_px_y(row), c, fg, bg);
    fb_damage(con_px_y(row), con_px_y(row) + (uint32_t)FONT_H);
}

/* Positioned cursor for console CURSOR RPCs (cell coords). Tracks the last
 * position so the old 2px underline is erased first: without that every
 * newline leaves a white ghost. Erase paints the console's own bg. */
static uint32_t last_cur_x = 0xFFFFFFFFu;
static uint32_t last_cur_y = 0xFFFFFFFFu;

static void con_cursor_erase(void)
{
    uint32_t x0, y0, x;
    if (last_cur_x == 0xFFFFFFFFu)
        return;
    if (!con_cell_ok(last_cur_x, last_cur_y))
    {
        last_cur_x = 0xFFFFFFFFu;
        return;
    }
    x0 = con_px_x(last_cur_x);
    y0 = con_px_y(last_cur_y) + (uint32_t)FONT_H - 2u;
    for (x = 0; x < (uint32_t)FONT_W; x++) /* bound: 8 */
    {
        fb[y0 * FB_WIDTH + x0 + x] = 0xFF000000u | con_bg;
        fb[(y0 + 1u) * FB_WIDTH + x0 + x] = 0xFF000000u | con_bg;
    }
    fb_damage(y0, y0 + 2u);
    last_cur_x = 0xFFFFFFFFu;
}

static void con_cursor_at(uint32_t col, uint32_t row)
{
    uint32_t x0, y0, x;
    if (!con_cell_ok(col, row))
        return;
    con_cursor_erase();
    x0 = con_px_x(col);
    y0 = con_px_y(row) + (uint32_t)FONT_H - 2u;
    for (x = 0; x < (uint32_t)FONT_W; x++) /* bound: 8 */
    {
        fb[y0 * FB_WIDTH + x0 + x] = 0xFFFFFFFFu;
        fb[(y0 + 1u) * FB_WIDTH + x0 + x] = 0xFFFFFFFFu;
    }
    fb_damage(y0, y0 + 2u);
    last_cur_x = col;
    last_cur_y = row;
}

/* Blocking 4-word RECV on our own endpoint (GUI_TID). Call only when
 * the level-triggered queued bit (0x10) is set: this thread is the
 * sole consumer, so exactly one blocking RECV is race-free. */
static long gui_render_recv(uint64_t *w, unsigned long *sender)
{
    return u_recv((unsigned long)GUI_TID, w, 4u, sender, NULL, NULL);
}

static uint32_t gui_rw(const uint64_t *m, unsigned o)
{
    const uint8_t *b = (const uint8_t *)m;
    return (uint32_t)b[o] | ((uint32_t)b[o + 1] << 8) | ((uint32_t)b[o + 2] << 16) | ((uint32_t)b[o + 3] << 24);
}

/* A whole 64-bit message word. Payloads that carry eight bytes of text (the
 * menu label halves and the message-box chunks) must not be narrowed to 32
 * bits: the second half of every four-byte run would vanish. */
static uint64_t gui_rq(const uint64_t *m, unsigned o)
{
    const uint8_t *b = (const uint8_t *)m;
    uint64_t v = 0;
    unsigned i;
    for (i = 0; i < 8u; i++) /* bound: 8 */
        v |= (uint64_t)b[o + i] << (8u * i);
    return v;
}

/* VGA 16-color palette for PUTS indices. Authority: console.h
 * vga_palette — keep in sync (mismatch paints wrong colors, not garble).
 * PUTC carries raw RGB and never touches this table. */
static const uint32_t gui_palette[16] = {
    0xFF000000, /* 0: Black */
    0xFFAA0000, /* 1: Red */
    0xFF00AA00, /* 2: Green */
    0xFFAAAA00, /* 3: Yellow */
    0xFF0000AA, /* 4: Blue */
    0xFFAA00AA, /* 5: Magenta */
    0xFF00AAAA, /* 6: Cyan */
    0xFFAAAAAA, /* 7: White */
    0xFF555555, /* 8: Bright Black (Gray) */
    0xFFFF5555, /* 9: Bright Red */
    0xFF55FF55, /* 10: Bright Green */
    0xFFFFFF55, /* 11: Bright Yellow */
    0xFF5555FF, /* 12: Bright Blue */
    0xFFFF55FF, /* 13: Bright Magenta */
    0xFF55FFFF, /* 14: Bright Cyan */
    0xFFFFFFFF, /* 15: Bright White */
};

/* ---- window client surfaces (S4d) ------------------------------------- *
 * Every client surface lives in the compositor arena (surf.h) and is
 * stride = its own width; callers validate the rectangle against the
 * window's real client size first, so these loops stay unchecked. */
static void surf_fill_rect(uint32_t sid, uint32_t x, uint32_t y,
                           uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t *base = surf_base(sid);
    uint32_t v = 0xFF000000u | (rgb & 0x00FFFFFFu);
    uint32_t st = surf_stride(sid);
    uint32_t r, c;
    if (!base || st == 0u)
        return;
    for (r = 0; r < h; r++) /* bound: SURF_MAX_H */
        for (c = 0; c < w; c++) /* bound: SURF_MAX_W */
            base[(y + r) * st + (x + c)] = v;
}

/* Proportional run into a surface: clear the run's box to bg, then ink each
 * glyph within its own span. Precondition (callers clip first): the run's
 * width fits the client area. */
static void surf_text_run(uint32_t sid, uint32_t x, uint32_t y, const char *chars,
                          uint32_t len, uint32_t fg, uint32_t bg)
{
    uint32_t *base = surf_base(sid);
    uint32_t i, cx = x;
    surf_fill_rect(sid, x, y, ui_text_n_w(chars, len), (uint32_t)FONT_H, bg);
    for (i = 0; i < len; i++) /* bound: 4 */
    {
        uint32_t adv = ui_adv(chars[i]);
        glyph_span(base, surf_stride(sid), cx, y, chars[i], adv, fg, 0);
        cx += adv;
    }
}

/* Same run, but every glyph is inked over whatever is already there. A
 * client paints the cell (button face, display field) with an exact colour
 * first, which is the only way to get black-on-0xC0C0C0: the 16-colour
 * palette has no index for the 98 face. */
static void surf_text_run_rgb(uint32_t sid, uint32_t x, uint32_t y, const char *chars,
                              uint32_t len, uint32_t fg)
{
    uint32_t *base = surf_base(sid);
    uint32_t i, cx = x;
    for (i = 0; i < len; i++) /* bound: 4 */
    {
        uint32_t adv = ui_adv(chars[i]);
        glyph_span(base, surf_stride(sid), cx, y, chars[i], adv, fg, 0);
        cx += adv;
    }
}

/* Client calls get exactly one status word back on the sender's endpoint;
 * console render tags never wait for a reply. */
static void gui_reply(unsigned long sender, long status)
{
    u_reply(sender, status);
}

/* Current WM_RECT colour, per window: a client sets it once instead of
 * packing 4-bit channels into every call. The default matches the neutral
 * client fill WM_CREATE paints. */
static uint32_t wm_paint_color[WM_N];

/* Server -> client push. ASEND never blocks: a busy app loses an event
 * instead of stalling the desktop, and the kernel drops it cleanly when the
 * slot is dead. */
static void gui_send_event(unsigned long tid, uint32_t tag, uint32_t a,
                           uint32_t b, uint32_t c)
{
    uint64_t ev[4];
    ev[0] = (uint64_t)tag;
    ev[1] = (uint64_t)a;
    ev[2] = (uint64_t)b;
    ev[3] = (uint64_t)c;
    (void)u_asend(tid, ev, 4u);
}

/* A window owned by another compartment is painted through the RPC path;
 * the display server paints its own windows directly. */
static int gui_is_client(uint32_t id)
{
    int owner = wm_owner(id);
    return owner != (int)WM_OWNER_SERVER && owner != (int)WM_OWNER_NONE;
}

/* ---- App registry ------------------------------------------------------ *
 * An application is a standalone ELF spawned on demand into an app
 * compartment (tid 11..19). The server keeps the launch entry point and the
 * compartment/window it ended up with; the app owns its client area through
 * the client ABI, so the desktop never contains app logic.
 *
 * `tid` is 0 until a launch succeeds. `win` fills in from the WM_CREATE the
 * app sends (sender is the tid) and clears when that window goes away, so a
 * second launch raises the existing window instead of starting another copy.
 * `fresh` marks the first WM_CREATE after a spawn: that is the only create
 * that may reap the tid's older windows, because an app may own more than
 * one (the Files app opens File System and Trash) and its second create must
 * not take down the first. A compartment cannot outlive its windows in
 * normal use: the only way out is the close event the server sends before
 * destroying them. */
#define APP_WIN_NONE 0xFFFFFFFFu

typedef struct
{
    uint8_t idx;   /* initrd index (tools/mkinitrd.sh + shell_programs.h) */
    uint8_t tid;   /* compartment, 0 = not running */
    uint8_t fresh; /* 1 until the first WM_CREATE after a spawn */
    uint32_t win;  /* APP_WIN_NONE until the app creates a window */
} app_slot_t;

/* One row per app: the launch entry point is the initrd index, and the
 * taskbar/caption name is the title the app sends in WM_TITLE. */
#define APP_CALC 0
#define APP_MINES 1
#define APP_EDITOR 2
#define APP_CHARMAP 3
#define APP_SOL 4
#define APP_PAINT 5
#define APP_FILES 6
#define APP_BROWSER 7
static app_slot_t app_slots[] = {
    {12, 0, 0, APP_WIN_NONE}, /* Calculator (initrd 12) */
    {13, 0, 0, APP_WIN_NONE}, /* Minesweeper (initrd 13) */
    {14, 0, 0, APP_WIN_NONE}, /* Text Editor (initrd 14) */
    {15, 0, 0, APP_WIN_NONE}, /* Character Map (initrd 15) */
    {16, 0, 0, APP_WIN_NONE}, /* Solitaire (initrd 16) */
    {17, 0, 0, APP_WIN_NONE}, /* Paint (initrd 17) */
    {18, 0, 0, APP_WIN_NONE}, /* Files: File System + Trash (initrd 18) */
    {19, 0, 0, APP_WIN_NONE}, /* Browser (initrd 19) */
};
#define APP_N ((int)(sizeof(app_slots) / sizeof(app_slots[0])))

static app_slot_t *app_by_tid(unsigned long tid)
{
    int i;
    for (i = 0; i < APP_N; i++) /* bound: APP_N */
        if (app_slots[i].tid != 0 && (unsigned long)app_slots[i].tid == tid)
            return &app_slots[i];
    return 0;
}

/* Forget a window that went away. `owner` is the tid captured before the
 * destroy, because after it the window record is gone. The row keeps a
 * window id only while the tid still owns one: an app with two windows
 * (the Files app) is still running after the first one closes. */
static void app_window_gone(unsigned long owner)
{
    app_slot_t *s = app_by_tid(owner);
    int i;
    if (s == 0)
        return;
    if (s->win != APP_WIN_NONE && wm_owner(s->win) == (int)owner)
        return; /* the representative window survived */
    s->win = APP_WIN_NONE;
    for (i = 0; i < WM_N; i++) /* bound: WM_N */
    {
        if (wm_owner((uint32_t)i) != (int)owner)
            continue;
        s->win = (uint32_t)i;
        return;
    }
    s->win = APP_WIN_NONE;
}

/* Launch (or re-focus) one app. SPAWN hands back a tid that may be a
 * recycled slot whose previous occupant died without closing its window;
 * the new app's WM_CREATE reaps whatever else that tid still owns, so here
 * it is enough to drop a stale registry row. Returns 0 when the app is
 * (already) running. */
static int app_launch(app_slot_t *s)
{
    wm_info_t wi;
    long tid;

    if (s->win != APP_WIN_NONE && wm_get(s->win, &wi) == 0)
    {
        if (wm_minimized(s->win))
            wm_restore(s->win);
        else
            wm_raise(s->win);
        (void)wm_set_focus((int)s->win);
        frame_dirty = 1;
        return 0;
    }
    s->win = APP_WIN_NONE;
    tid = u_invoke(V2_INV_SPAWN, (long)s->idx, 0, 0);
    if (tid <= 0)
        return -1;
    /* One compartment belongs to one app: clear a stale row that still
     * claims the tid SPAWN just handed out, or its WM_CREATE would be
     * attributed to the old app. Its window is reaped by that WM_CREATE
     * (wm_destroy_owned_except), not here - see compositor.h. */
    {
        int i;
        for (i = 0; i < APP_N; i++) /* bound: APP_N */
            if (&app_slots[i] != s && (unsigned long)app_slots[i].tid == (unsigned long)tid)
                app_slots[i].tid = 0;
    }
    s->tid = (uint8_t)tid;
    /* The next create is this app's first: it may reap the slot's older
     * windows. A later create must not, or a two-window app would destroy
     * its own first window. */
    s->fresh = 1;
    frame_dirty = 1;
    return 0;
}

/* Desktop-initiated close (Alt+F4, caption Close): tell the owner while the
 * window still exists, then take it down. The app owns its lifetime and
 * exits after the event; a dead owner simply never sees it. */
static void gui_close_window(uint32_t id)
{
    int owner = wm_owner(id);
    if (gui_is_client(id))
        gui_send_event((unsigned long)owner, GUI_EV_CLOSE, id, 0u, 0u);
    wm_destroy(id);
    gui_surfaces_gc();
    app_window_gone((unsigned long)owner);
    frame_dirty = 1;
}

/* A silent call (GUI_RPC_SILENT) came by ASEND, so there is no reply slot:
 * the client learns ordering from the COMPOSE that ends its batch. */
static void window_reply(unsigned long sender, long status, int silent)
{
    if (!silent)
        gui_reply(sender, status);
}

/* ---- window menus (non-client) ----------------------------------------- *
 * The app names its menu and the server owns the rest: the band under the
 * caption, the popup, the highlight and the command event. One model per
 * window id, so a menu dies with its window and no allocation is needed. */
static menu_t menus[WM_N];
/* The open popup: window, bar and highlighted row, or -1 for closed. */
static int open_menu_win = -1;
static int open_menu_bar = -1;
static int open_menu_item = -1;

/* Input helpers defined with the mouse routing; declared here because the
 * pointer-motion path (earlier in the file) tracks the popup highlight. */
static void menu_popup_close(void);
static void menu_popup_open(int win, int bar);
static int gui_menu_click(uint32_t px, uint32_t py);
static void gui_menu_hover(uint32_t px, uint32_t py);

/* Client size/origin of a window that may carry a menu band. */
static inline uint32_t win_client_y(const wm_info_t *wi)
{
    return wm_client_y_menu(wi->y, wi->menubar);
}

static inline uint32_t win_client_h(const wm_info_t *wi)
{
    return wm_client_h_menu(wi->h, wi->menubar);
}

/* ---- message box (server-owned modal) ---------------------------------- *
 * Chunks arrive one WM_MSG at a time; the last one opens the box and the app
 * keeps running until GUI_EV_MBOX answers it. Only one box exists, so a
 * second request while it is up is refused instead of queued. */
static int mbox_open;
static int mbox_pending;
static unsigned long mbox_pending_from;
static unsigned long mbox_owner;
static uint32_t mbox_win;
static uint32_t mbox_buttons = 1u; /* 1 = OK, 2 = OK/Cancel */
static uint32_t mbox_len;
static char mbox_text[CHROME_MBOX_TEXT_MAX + 1];

static void mbox_close(uint32_t result)
{
    unsigned long owner = mbox_owner;
    uint32_t win = mbox_win;

    if (!mbox_open)
        return;
    mbox_open = 0;
    mbox_len = 0u;
    mbox_text[0] = '\0';
    mbox_owner = 0;
    frame_dirty = 1;
    if (owner != 0u)
        gui_send_event(owner, GUI_EV_MBOX, win, result, 0u);
}

/* Append up to 16 wire bytes, then open on the final chunk. The text is
 * capped at CHROME_MBOX_TEXT_MAX and stays terminated; a box that overflows
 * shows the start of the message, never a jagged tail. */
static void mbox_chunk(uint32_t id, uint32_t flags, uint64_t lo, uint64_t hi,
                       unsigned long sender, int silent)
{
    uint32_t i;

    if (mbox_open)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    if (!mbox_pending || mbox_pending_from != sender)
    {
        mbox_pending = 1;
        mbox_pending_from = sender;
        mbox_len = 0u;
        mbox_text[0] = '\0';
        mbox_buttons = (flags & GUI_MSG_QUESTION) ? 2u : 1u;
    }
    else if ((flags & GUI_MSG_QUESTION) != 0u)
    {
        mbox_buttons = 2u;
    }
    for (i = 0; i < 16u; i++) /* bound: 16 wire bytes */
    {
        uint64_t w = (i < 8u) ? lo : hi;
        char c = (char)((w >> (8u * (i & 7u))) & 0xFFu);
        if (c == '\0')
            break;
        if (mbox_len < (uint32_t)CHROME_MBOX_TEXT_MAX)
            mbox_text[mbox_len++] = c;
    }
    mbox_text[mbox_len] = '\0';

    if ((flags & GUI_MSG_MORE) != 0u)
    {
        window_reply(sender, GUI_R_OK, silent);
        return;
    }
    mbox_pending = 0;
    mbox_win = id;
    mbox_owner = sender;
    mbox_open = 1;
    frame_dirty = 1;
    window_reply(sender, GUI_R_OK, silent);
}

/* Drop a menu that belonged to a window that is going away (destroy, or a
 * create reaping an older window). */
static void menu_forget(uint32_t id)
{
    if (id >= (uint32_t)WM_N)
        return;
    menu_init(&menus[id]);
    if (open_menu_win == (int)id)
    {
        open_menu_win = -1;
        open_menu_bar = -1;
        open_menu_item = -1;
    }
}

/* One window call: authorize by ownership, then paint. The reply is the
 * window id for WM_CREATE and a status for every other call. */
static void gui_window_rpc(uint32_t tag, uint32_t id, const uint64_t *m,
                           unsigned long sender, int silent)
{
    wm_info_t wi;
    uint32_t w1 = gui_rw(m, 8), w2 = gui_rw(m, 16), w3 = gui_rw(m, 24);

    if (tag == GUI_RPC_WM_CREATE)
    {
        uint32_t xy = w1, wh = w2;
        int menubar = (w3 & GUI_WM_MENUBAR) != 0u;
        uint32_t cw = wm_client_w(wh >> 16), ch = wm_client_h_menu(wh & 0xFFFFu, menubar);
        if (id == GUI_WM_ANY_ID)
            id = (uint32_t)wm_alloc_id();
        /* The client size must be legal and fit the arena pool (S4h: the
         * surface is allocated for exactly this client, so a create the
         * arena cannot hold is denied before any window exists). A menu
         * band is non-client height, already subtracted into ch above; an
         * app's client size never grows with its menu. The console is
         * server-only (no surface) and never reaches this RPC path. */
        if (id == GUI_WM_ANY_ID || id == WM_CONSOLE_ID ||
            !surf_window_ok(id, cw, ch) ||
            surf_acquire(id, cw, ch) != 0)
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        if (wm_create_owned(id, xy >> 16, xy & 0xFFFFu, wh >> 16, wh & 0xFFFFu,
                            (uint8_t)sender) != 0 ||
            wm_get(id, &wi) != 0)
        {
            surf_pool_free(&surf_pool, id); /* create refused: hand RAM back */
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        (void)wm_set_menubar(id, menubar);
        wi.menubar = menubar ? 1u : 0u;
        menu_forget(id);
        {
            app_slot_t *s = app_by_tid(sender);
            if (s != 0)
            {
                /* A recycled compartment may still own the window of a
                 * previous life that died without a close event. Only this
                 * tid's FIRST create after a spawn may say so, and reaping
                 * here cannot race the child's first create. The app's own
                 * later creates keep their earlier windows. */
                if (s->fresh)
                {
                    s->fresh = 0;
                    (void)wm_destroy_owned_except((uint8_t)sender, id);
                    gui_surfaces_gc(); /* reaped windows give their RAM back */
                }
                if (s->win == APP_WIN_NONE)
                    s->win = id;
            }
        }
        /* Neutral default: the arena is not guaranteed zero on reuse. */
        wm_paint_color[id] = 0x00303030u;
        surf_fill_rect(id, 0, 0, wm_client_w(wi.w), win_client_h(&wi),
                       wm_paint_color[id]);
        /* Thread 0 is the compositor self-test, not an app: its windows must
         * not reach the screen (see selftest_windows). */
        if (sender == 0u && selftest_windows < WM_N)
        {
            selftest_windows++;
            selftest_quiet = 0;
        }
        /* A reaped window must not leave its menu (or an open popup) behind:
         * drop the model of every id the desktop no longer holds. */
        {
            uint32_t k;
            wm_info_t t;
            for (k = 0; k < (uint32_t)WM_N; k++) /* bound: WM_N */
                if (wm_get(k, &t) != 0)
                    menu_forget(k);
        }
        frame_dirty = 1;
        window_reply(sender, (long)id, silent);
        return;
    }

    if (tag == GUI_RPC_COMPOSE)
    {
        int visible = wm_compose();
        static int announced;
        frame_dirty = 1;
        if (visible > 0 && !announced)
        {
            /* One line, once: proves a client created a window, the server
             * stored it and the compositor counted it. */
            u_puts("GUI: composed ok\n");
            announced = 1;
        }
        window_reply(sender, GUI_R_OK, silent);
        return;
    }

    if (wm_get(id, &wi) != 0)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    /* Every other call names a window and must come from its owner. This is
     * the whole isolation story: an app can only paint its own surface. */
    if (wm_owner(id) != (int)sender)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }

    if (tag == GUI_RPC_WM_DESTROY)
    {
        if (wm_destroy(id) != 0)
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        wm_paint_color[id] = 0x00303030u;
        menu_forget(id);
        gui_surfaces_gc(); /* the destroyed window's surface is free again */
        if (mbox_open && mbox_win == id)
        {
            mbox_open = 0;
            mbox_len = 0u;
            mbox_text[0] = '\0';
            mbox_owner = 0;
        }
        app_window_gone(sender); /* the ownership check above made it the owner */
        if (sender == 0u && selftest_windows > 0)
        {
            selftest_windows--;
            if (selftest_windows == 0)
                selftest_quiet = 0;
        }
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_MENU)
    {
        if (!wi.menubar || menu_store(&menus[id], (uint32_t)w1, gui_rq(m, 16),
                                      gui_rq(m, 24)) != 0)
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        /* Model state, not pixels: the band is composed from menus[] on the
         * next present. A menu is declared in WM_CREATE's wake, before the
         * app's first paint, so the whole bar and client appear in one frame
         * instead of one composite per record. */
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_MSG)
    {
        mbox_chunk(id, (uint32_t)w1, gui_rq(m, 16), gui_rq(m, 24), sender, silent);
    }
    else if (tag == GUI_RPC_WM_FILL)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t w = (w2 >> 10) & 0x3FFu, h = w2 & 0x3FFu;
        if (!surf_fill_ok(id, wm_client_w(wi.w), win_client_h(&wi), x, y, w, h))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_fill_rect(id, x, y, w, h, GUI_RGB12_EXPAND(w2 >> 20));
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_COLOR)
    {
        wm_paint_color[id] = w1 & 0x00FFFFFFu;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_RECT)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t w = w2 >> 16, h = w2 & 0xFFFFu;
        if (!surf_fill_ok(id, wm_client_w(wi.w), win_client_h(&wi), x, y, w, h))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_fill_rect(id, x, y, w, h, wm_paint_color[id]);
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_PAINT)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t w = w2 >> 16, h = w2 & 0xFFFFu;
        if (!surf_fill_ok(id, wm_client_w(wi.w), win_client_h(&wi), x, y, w, h))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_fill_rect(id, x, y, w, h, w3 & 0x00FFFFFFu);
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_TEXT)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t len = (w2 >> 16) & 0xFFu, bg = (w2 >> 8) & 0xFu, fg = w2 & 0xFu;
        char buf[4];
        uint32_t i;
        if (len > 4u)
            len = 4u;
        for (i = 0; i < len; i++) /* bound: 4 */
            buf[i] = (char)(w3 >> (8u * i));
        if (x + ui_text_n_w(buf, len) > wm_client_w(wi.w) ||
            y + (uint32_t)FONT_H > win_client_h(&wi))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_text_run(id, x, y, buf, len, gui_palette[fg], gui_palette[bg]);
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_TEXT_RGB)
    {
        uint32_t x = w1 >> 16, y = w1 & 0xFFFFu;
        uint32_t len = (w2 >> 24) & 0xFFu, fg = w2 & 0x00FFFFFFu;
        char buf[4];
        uint32_t i;
        if (len > 4u)
            len = 4u;
        for (i = 0; i < len; i++) /* bound: 4 */
            buf[i] = (char)(w3 >> (8u * i));
        if (x + ui_text_n_w(buf, len) > wm_client_w(wi.w) ||
            y + (uint32_t)FONT_H > win_client_h(&wi))
        {
            window_reply(sender, GUI_R_DENY, silent);
            return;
        }
        surf_text_run_rgb(id, x, y, buf, len, fg);
        frame_dirty = 1;
        window_reply(sender, GUI_R_OK, silent);
    }
    else if (tag == GUI_RPC_WM_RAISE)
    {
        int okay = wm_raise(id) == 0;
        if (okay)
        {
            /* Raising is the app asking for the user's attention - the Files
             * app raises the window a role maps to - so it also takes the
             * keyboard, exactly like a click on its title bar. */
            (void)wm_set_focus((int)id);
            frame_dirty = 1;
        }
        window_reply(sender, okay ? GUI_R_OK : GUI_R_DENY, silent);
    }
    else if (tag == GUI_RPC_WM_TITLE)
    {
        int okay = wm_set_title(id, w1, w2) == 0;
        if (okay)
            frame_dirty = 1;
        window_reply(sender, okay ? GUI_R_OK : GUI_R_DENY, silent);
    }
    else
    {
        window_reply(sender, GUI_R_DENY, silent);
    }
}

/* Paint one console render RPC or one window-manager call. Tag shapes:
 * display.h (client calls) and ipc_protocol.h (console, 0x200x). Unknown
 * tags drop without a reply, which only a misbehaving sender can trigger. */
static void gui_rpc_dispatch(const uint64_t *m, unsigned long sender)
{
    uint64_t w0 = m[0];
    uint32_t tag = GUI_RPC_TAG(w0);
    uint32_t id = GUI_RPC_ID(w0);
    int silent = (tag & GUI_RPC_SILENT) != 0u;
    tag &= ~GUI_RPC_SILENT;
    /* A replying call ends any silent batch: it is the client's barrier.
     * DRAIN is the exception - it orders the paints already sent but keeps
     * the frame deferred, so only the COMPOSE that ends a repaint shows. */
    if (!silent && tag != GUI_RPC_DRAIN)
    {
        defer_present = 0;
        defer_quiet = 0;
    }
    /* Only paints may be silent: a silent CREATE would leave the client
     * waiting for the id it cannot get, so the flag is ignored there. */
    if (tag != GUI_RPC_WM_FILL && tag != GUI_RPC_WM_TEXT &&
        tag != GUI_RPC_WM_COLOR && tag != GUI_RPC_WM_RECT &&
        tag != GUI_RPC_WM_PAINT && tag != GUI_RPC_WM_TEXT_RGB)
        silent = 0;
    if (silent)
        defer_present = 1;
    if (tag == 0x2001u) /* MSG_CONSOLE_FILL: the console's own client box */
    {
        uint32_t fx = gui_rw(m, 8), fy = gui_rw(m, 12);
        uint32_t fw = gui_rw(m, 16), fh = gui_rw(m, 20);
        con_bg = gui_rw(m, 24) & 0x00FFFFFFu;
        con_fill(fx, fy, fw, fh, con_bg);
        /* Any console clear wipes the cursor underline: drop the tracking
         * so the next CURSOR does not erase a stale position over it. */
        last_cur_x = 0xFFFFFFFFu;
    }
    else if (tag == 0x2002u) /* MSG_CONSOLE_SCROLL: box lines */
    {
        uint32_t n = gui_rw(m, 8);
        if (n > (uint32_t)CONSOLE_GRID_ROWS)
            n = (uint32_t)CONSOLE_GRID_ROWS;
        con_scroll_n(n);
        /* Pixels (including the old cursor underline) moved up: follow the
         * tracking so the next erase hits the scrolled position. A cursor
         * that scrolled off the top invalidates. */
        if (last_cur_x != 0xFFFFFFFFu)
        {
            if (last_cur_y < n)
                last_cur_x = 0xFFFFFFFFu;
            else
                last_cur_y -= n;
        }
    }
    else if (tag == 0x2003u) /* MSG_CONSOLE_CURSOR */
    {
        if (gui_rw(m, 16))
            con_cursor_at(gui_rw(m, 8), gui_rw(m, 12));
        else
            con_cursor_erase(); /* hidden: erase the old underline */
    }
    else if (tag == 0x2005u) /* MSG_CONSOLE_PUTS: row run, xy=(x<<16)|y */
    {
        uint32_t xy = gui_rw(m, 8), lenpal = gui_rw(m, 12);
        uint32_t x = (xy >> 16) & 0xFFFFu, y = xy & 0xFFFFu;
        uint32_t len = lenpal & 0xFFu, pal = (lenpal >> 8) & 0xFFFFu;
        uint32_t fg = gui_palette[pal & 0xFu];
        uint32_t bg = gui_palette[(pal >> 4) & 0xFu];
        const uint8_t *b = (const uint8_t *)m + 16;
        uint32_t i;
        if (len > 16)
            len = 16;
        if (y >= (uint32_t)CONSOLE_GRID_ROWS)
            return;
        for (i = 0; i < len; i++)
        {
            if (x + i >= (uint32_t)CONSOLE_GRID_COLS)
                break;
            con_glyph((char)b[i], x + i, y, fg, bg);
        }
        /* The run end is the cursor: drawing it here saves one CURSOR
         * RPC per chunk on the hot path (explicit CURSOR still covers
         * jumps, switches, and repaints). */
        con_cursor_at(x + len, y);
    }
    else if (tag == GUI_RPC_DRAIN)
    {
        /* The client hit its ASEND-queue watermark mid-repaint. Replying
         * proves the earlier paints are applied, so it may keep going, and
         * resetting the watchdog keeps a long repaint deferred. The frame is
         * still not presented until COMPOSE. */
        defer_quiet = 0;
        window_reply(sender, GUI_R_OK, 0);
    }
    else if (tag >= GUI_RPC_FILL && tag <= GUI_RPC_WM_MSG)
    {
        gui_window_rpc(tag, id, m, sender, silent);
    }
    /* Unknown tags drop silently. Tags 0x2000 (PUTC) and 0x2004 (CLEAR)
     * were retired with their only senders: console output now goes out as
     * PUTS runs and FILL rectangles. */
}

/* ---- Browser: server-hosted fallback ----------------------------------- *
 * The Browser is a standalone app (apps/browser) and this is the panel the
 * server opens when the image has no browser.elf, the same fallback rule as
 * every other app. Its model (browser.h) is transport-free and the
 * transport (browser_tunnel.h) is shared with the app, so the fallback is
 * only the window: the same layout, the same key handling, the same
 * tunnel. It blocks the desktop while it fetches; the app does not, which
 * is one more reason the app is the real path.
 */
/* The transport (socket RPC, AEAD framing, abortive close) lives in
 * browser_tunnel.h so the standalone Browser app and this fallback run the
 * same code. The server's only difference is what happens to a foreign
 * message while the fetch blocks: another client's display RPC is
 * dispatched here instead of being dropped, so a long fetch cannot wedge
 * the desktop. */
static int br_server_foreign(void *ctx, const uint64_t *in, long n,
                             unsigned long sender)
{
    (void)ctx;
    (void)n;
    gui_rpc_dispatch(in, sender);
    return 1;
}

static br_net_t br_net = {BR_NET_TID, GUI_TID, br_server_foreign, 0};

static br_state br;

/* ---- chrome text + desktop (S4e) --------------------------------------- */

/* Run of chrome text on an arbitrary surface. max_chars is the caller's
 * guarantee that the run (plus the bold column) fits the rect; it stays an
 * upper bound because proportional advances are never wider than cells. */
static void ink_text(uint32_t *base, uint32_t stride, uint32_t x, uint32_t y, const char *s,
                     uint32_t max_chars, uint32_t fg, int bold)
{
    uint32_t i, cx = x;
    for (i = 0; i < max_chars && s[i] != '\0'; i++) /* bound: max_chars */
    {
        uint32_t adv = ui_adv(s[i]);
        glyph_span(base, stride, cx, y, s[i], adv, fg, bold);
        cx += adv;
    }
}

/* ---- desktop background ------------------------------------------------ *
 * A night sky with the full Moon, stored as a 400x300 4bpp image (moon_wall.h)
 * and doubled by a nearest-neighbour blit. The wall is 60,000 bytes of
 * rodata and no 800x600x4 buffer ever exists: a wallpaper on this machine
 * must not cost a second framebuffer. Every desktop repaint goes through
 * wall_px(), so an icon erase and the boot paint can never disagree about
 * what the background is. */
/* Wallpaper pixel at desktop (x,y). Also what a vacated console backing
 * store is replaced with, instead of leaving terminal text on the desktop. */
static uint32_t wall_px(uint32_t x, uint32_t y)
{
    const uint8_t *src = &moon_wall_px[(y >> 1) * MOON_WALL_ROW_BYTES];
    uint32_t sx = x >> 1;
    uint8_t packed = src[sx >> 1];
    uint32_t idx = (sx & 1u) ? (uint32_t)(packed & 0x0Fu) : (uint32_t)(packed >> 4);
    return 0xFF000000u | moon_wall_pal[idx];
}

static void wall_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t cx, cy, cw, ch, r, c;
    if (!rect_clip_fill(x, y, w, h, &cx, &cy, &cw, &ch))
        return;
    for (r = 0; r < ch; r++) /* bound: 600 */
    {
        uint32_t py = cy + r;
        uint32_t *dst = fb + py * FB_WIDTH;
        for (c = 0; c < cw; c++) /* bound: 800 */
            dst[cx + c] = wall_px(cx + c, py);
    }
    fb_damage(cy, cy + ch);
}

static void desktop_clear_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    wall_blit(x, y, w, h);
}

/* Brand, top-right. White on a 1px navy shadow reads on the desktop colour
 * and is the same treatment the icon captions use. */
static void desktop_brand(void)
{
    uint32_t bx = (uint32_t)GUI_W - 12u - ui_text_w("MoonlightOS");
    ink_text(fb, FB_WIDTH, bx + 1u, 9u, "MoonlightOS", 12u, WIN98_ICON_SHADOW, 1);
    ink_text(fb, FB_WIDTH, bx, 8u, "MoonlightOS", 12u, WIN98_ICON_TEXT, 1);
}

/* Paint the desktop once: flat colour, then the brand. Windows, the taskbar
 * and the icons composite on top of it, so this runs at boot and after any
 * full repaint - never per frame. */
static void desktop_paint(void)
{
    desktop_clear_rect(0, 0, (uint32_t)FB_WIDTH, (uint32_t)FB_HEIGHT);
    desktop_brand();
    fb_damage(0, (uint32_t)FB_HEIGHT);
}

/* ---- the console as a window ------------------------------------------ *
 * The terminal used to be a painted strip of the desktop surface: it could
 * not be moved, minimized or closed, and it had no taskbar button. It is a
 * real WM window now (id 9) with the same chrome, focus and drag policy as
 * every application. Two things are special, both because of memory:
 *
 *  - its client is not pool-backed (surf_acquire skips id 9), so the pixels stay in
 *    the desktop surface at CONSOLE_PX_*, where the console service has
 *    always painted them. lfb_window() blits that store into the window's
 *    current client rect, so moving the window never copies the terminal.
 *  - when the window is somewhere else (or minimized), the home rect in the
 *    surface holds stale terminal text, not desktop. lfb_blit_desktop()
 *    substitutes the wallpaper there, so moving the terminal leaves no
 *    ghost. */
#define CONSOLE_WIN_X ((uint32_t)CONSOLE_PX_X - (uint32_t)CHROME_BORDER) /* 13 */
#define CONSOLE_WIN_Y ((uint32_t)CONSOLE_PX_Y - (uint32_t)CHROME_H)      /* 16 */
#define CONSOLE_WIN_W ((uint32_t)CONSOLE_PX_W + 2u * (uint32_t)CHROME_BORDER) /* 646 */
#define CONSOLE_WIN_H ((uint32_t)CONSOLE_PX_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER) /* 427 */

_Static_assert(CONSOLE_WIN_W <= GUI_W, "console frame must fit the screen");
_Static_assert(CONSOLE_WIN_H <= CHROME_WORK_H, "console frame must clear the taskbar");

/* Set a title from a string, four bytes per call because that is the
 * compositor's wire-sized title call. Only the bytes that exist are packed;
 * wm_set_title() terminates the title at the final chunk. */
static void window_title(uint32_t id, const char *s)
{
    uint32_t len = 0, off;
    while (s[len] != '\0' && len < (uint32_t)WM_TITLE_MAX - 1u) /* bound: WM_TITLE_MAX */
        len++;
    for (off = 0; off < len; off += 4u) /* bound: WM_TITLE_MAX */
    {
        uint32_t word = 0, i;
        for (i = 0; i < 4u && off + i < len; i++) /* bound: 4 */
            word |= (uint32_t)(uint8_t)s[off + i] << (8u * i);
        (void)wm_set_title(id, off, word);
    }
}

/* Create the console window at its historical home. Its client starts at
 * the console's clear colour so the very first frame shows a terminal, not
 * wallpaper inside a frame; the console service's first FILL and the shell
 * output paint over it. */
static void desktop_console_create(void)
{
    if (wm_create(WM_CONSOLE_ID, CONSOLE_WIN_X, CONSOLE_WIN_Y, CONSOLE_WIN_W, CONSOLE_WIN_H) != 0)
        return;
    window_title(WM_CONSOLE_ID, "moonsh console");
    fb_fill(CONSOLE_PX_X, CONSOLE_PX_Y, CONSOLE_PX_W, CONSOLE_PX_H, con_bg);
    /* Boot: the terminal owns the keyboard, so its caption is the navy one. */
    (void)wm_set_focus((int)WM_CONSOLE_ID);
    frame_dirty = 1;
}

/* ---- desktop icons ---------------------------------------------------- *
 * Two shortcuts, one column to the right of the console frame. The glyph is
 * the 32x32 art from icons.h; a click selects (XP paints a box behind the
 * caption, not a tinted glyph) and a second click activates, which is the
 * whole of "double-click" without needing a clock. */
static int icon_selected = -1;
static const char *const icon_labels[ICON_N] = {"File System", "Trash"};

static void desktop_icon_paint(uint32_t i)
{
    uint32_t lw = ui_text_w(icon_labels[i]);
    uint32_t lx, ly = icon_label_y(i);

    /* XP centres a caption under its icon and paints the select box around
     * the caption's pixels, not around a fixed cell. */
    lx = icon_x(i) + ((uint32_t)ICON_CELL_W - lw) / 2u;
    if (icon_selected == (int)i)
        fb_fill(lx - 4u, ly - 3u, lw + 8u, 21u, WIN98_ICON_SELECT);
    icon_blit(fb, FB_WIDTH, icon_glyph_x(i), icon_glyph_y(i), icon_art(i), 0);
    ink_text(fb, FB_WIDTH, lx + 1u, ly + 1u, icon_labels[i], 11u, WIN98_ICON_SHADOW, 0);
    ink_text(fb, FB_WIDTH, lx, ly, icon_labels[i], 11u, WIN98_ICON_TEXT, 0);
}

/* Restore the cell's background first, so deselecting clears the caption box
 * without touching the console's pixels or any window. */
static void desktop_icon_redraw(uint32_t i)
{
    desktop_clear_rect(icon_x(i), icon_y(i), (uint32_t)ICON_CELL_W, (uint32_t)ICON_CELL_H);
    desktop_icon_paint(i);
    fb_damage(icon_y(i), icon_y(i) + (uint32_t)ICON_CELL_H);
}

/* ---- server window surfaces: shared painting -------------------------- *
 * A server-hosted window paints its own client area (this process IS the
 * compositor), so these take a surface id and client-local pixels - the same
 * coordinate space a client's WM_FILL uses. */
static void surf_text(uint32_t sid, uint32_t x, uint32_t y, const char *s, uint32_t fg, uint32_t bg)
{
    uint32_t n = 0;
    while (s[n] != '\0' && n < 64u) /* bound: 64 */
        n++;
    surf_text_run(sid, x, y, s, n, fg, bg);
}

/* Fixed-cell run into a surface: every glyph gets a full FONT_W x FONT_H cell
 * at x + i*FONT_W, ink-only over an already-cleared background. This is the
 * gridded counterpart of surf_text (whose advances are proportional to the
 * ink, text.h). A text page is a grid - the caret column math is
 * col*ED_CELL_W and the click hit test divides by the same number - so its
 * glyphs MUST land on that grid or the caret drifts away from the text.
 * Precondition (callers clip first): x + len*FONT_W and y + FONT_H fit. */
static void surf_text_grid(uint32_t sid, uint32_t x, uint32_t y, const char *s,
                           uint32_t max, uint32_t fg)
{
    uint32_t *base = surf_base(sid);
    uint32_t i = 0;
    while (s[i] != '\0' && i < max) /* bound: max (ED_COLS) */
    {
        glyph_span(base, surf_stride(sid), x + i * (uint32_t)FONT_W, y, s[i],
                   (uint32_t)FONT_W, fg, 0);
        i++;
    }
}

/* Build "<n> <noun>" for a status bar. Returns nothing: the caller already
 * owns the buffer, and a status line is never longer than 24 bytes. */
static void status_line(uint32_t n, const char *noun, char *buf, uint32_t cap)
{
    uint32_t len = ui_num_str(n, buf);
    uint32_t i = 0;
    if (len + 2u < cap)
    {
        buf[len++] = ' ';
        while (noun[i] != '\0' && len + 1u < cap) /* bound: cap */
            buf[len++] = noun[i++];
    }
    buf[len] = '\0';
}

/* 1px bevel around a raised (button) or sunken (field) rectangle: raised is
 * white top-left over #808080 bottom-right, sunken the inverse - the same
 * two-tone relief the window frame uses. */
static void surf_bevel(uint32_t sid, uint32_t x, uint32_t y, uint32_t w, uint32_t h, int raised)
{
    uint32_t hi = raised ? WIN98_HI : WIN98_SHADOW;
    uint32_t lo = raised ? WIN98_SHADOW : WIN98_HI;
    if (w < 2u || h < 2u)
        return;
    surf_fill_rect(sid, x, y, w, 1u, hi);
    surf_fill_rect(sid, x, y, 1u, h, hi);
    surf_fill_rect(sid, x, y + h - 1u, w, 1u, lo);
    surf_fill_rect(sid, x + w - 1u, y, 1u, h, lo);
}

/* One push button: the 98 grey face under a 2px raised bevel. `enabled` 0
 * keeps the same box (so the row never reflows), drops the relief to a 1px
 * grey outline and greys the label, exactly as 98 draws a disabled control. */
static void surf_button(uint32_t sid, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                        const char *label, int enabled)
{
    char fit[9];
    uint32_t n, avail, tx, ty;
    if (w < 2u || h < 2u)
        return;
    /* Centre the label, but never trust it to fit: a caption wider than the
     * button used to make (w - n*FONT_W) wrap to ~2^32, and the centring
     * math then stored the glyph through a wild pointer and took the whole
     * display server down. Clip to the pixels the button can hold instead -
     * after the 2px inset each side - so the fit follows the new advances. */
    fit[0] = '\0';
    avail = (w > 4u) ? w - 4u : 0u;
    for (n = 0; label[n] != '\0' && n < (uint32_t)sizeof(fit) - 1u; n++) /* bound: 8 */
    {
        fit[n] = label[n];
        fit[n + 1u] = '\0';
        if (ui_text_w(fit) > avail)
        {
            fit[n] = '\0';
            break;
        }
    }

    surf_fill_rect(sid, x, y, w, h, WIN98_FACE);
    surf_bevel(sid, x, y, w, h, 1);
    if (!enabled)
    {
        surf_fill_rect(sid, x + 1u, y + 1u, w - 2u, h - 2u, WIN98_FACE);
        surf_fill_rect(sid, x, y, w, 1u, WIN98_LT);
        surf_fill_rect(sid, x, y, 1u, h, WIN98_LT);
        surf_fill_rect(sid, x, y + h - 1u, w, 1u, WIN98_SHADOW);
        surf_fill_rect(sid, x + w - 1u, y, 1u, h, WIN98_SHADOW);
    }
    tx = x + (w - ui_text_w(fit)) / 2u;
    ty = y + (h - (uint32_t)FONT_H) / 2u + 2u;
    surf_text(sid, tx, ty, fit, enabled ? WIN98_TEXT : WIN98_TEXT_DIS, WIN98_FACE);
}

/* The live modifier state the key handlers read. Declared up here (rather
 * than beside the editor, which is where it started) because the Calculator
 * takes plain characters and its handler lives above the editor section. */
static kbd_modifiers_t kbd_mods;

/* ---- Calculator (window id 0) ----------------------------------------- *
 * The 98 standard view: one sunken display and 25 buttons, "0" two columns
 * wide and "=" two rows tall. The model (calc.h) owns the arithmetic and the
 * display text; this file only paints what it says and feeds it keys. */
#define CALC_WIN_ID 0u
#define CALC_WIN_X 104u
#define CALC_WIN_Y 96u
#define CALC_WIN_W (CALC_CLIENT_W + 2u * (uint32_t)CHROME_BORDER)
#define CALC_WIN_H (CALC_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER)

_Static_assert(CALC_WIN_W <= WM_MAX_W, "calculator must fit a WM surface");
_Static_assert(CALC_WIN_H <= WM_MAX_H, "calculator must fit a WM surface");
_Static_assert(CALC_WIN_H <= CHROME_WORK_H, "calculator must fit the work area");

static calc_t calc_state;

/* Child controls (Win98 USER class model, gui/ctrl.h). The calculator's
 * buttons are one control each, in paint order, so the press that paints a
 * button and the press that hit-tests it read the same rectangle - the
 * property the public USER window tree gives every dialog. The labels live
 * in this pool because calc_key_label() returns a shared static buffer for
 * the digits; a control stores a POINTER, so the text must outlive the
 * builder. */
#define CALC_LABEL_MAX 8
static ctrl_list_t calc_ui;
static char calc_label_pool[CALC_ROWS * CALC_COLS][CALC_LABEL_MAX];
static int calc_ui_ready;

_Static_assert(CTRL_MAX >= CALC_ROWS * CALC_COLS, "every calculator key needs a control");

/* Defined below with the rest of the window's paint code. */
static const char *calc_key_label(int k);

/* Copy a label into the pool (no libc in the freestanding server). */
static void calc_label_put(char *dst, const char *src)
{
    uint32_t i = 0;
    while (src[i] != '\0' && i + 1u < (uint32_t)CALC_LABEL_MAX)
    {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

/* Build the control list from the same grid calc.h defines: one button per
 * key, with the wide zero and the tall equals already widened by
 * calc_key_rect(). Cells the grid leaves empty are covered by those two
 * spans, so they get no control of their own. */
static void calc_ui_init(void)
{
    uint32_t r, c, ci = 0;
    ctrl_init(&calc_ui);
    for (r = 0; r < (uint32_t)CALC_ROWS; r++) /* bound: CALC_ROWS */
    {
        for (c = 0; c < (uint32_t)CALC_COLS; c++) /* bound: CALC_COLS */
        {
            int k = calc_cell_key((int)r, (int)c);
            uint32_t bx, by, bw, bh;
            if (k == CALC_K_NONE)
                continue;
            calc_key_rect((int)r, (int)c, &bx, &by, &bw, &bh);
            calc_label_put(calc_label_pool[ci], calc_key_label(k));
            (void)ctrl_add(&calc_ui, CTRL_BUTTON, (uint16_t)k, (int16_t)bx, (int16_t)by,
                           (uint16_t)bw, (uint16_t)bh, calc_label_pool[ci]);
            ci++;
        }
    }
    calc_ui_ready = 1;
}

/* Keyboard focus rectangle, the 1px inner frame a Win98 dialog draws on the
 * button that owns the keyboard. The skin has no dotted pen, so it is a
 * solid hairline inset from the bevel - the same footprint. */
static void surf_focus_rect(uint32_t sid, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (w < 10u || h < 10u)
        return;
    surf_fill_rect(sid, x + 3u, y + 3u, w - 6u, 1u, WIN98_TEXT);
    surf_fill_rect(sid, x + 3u, y + h - 4u, w - 6u, 1u, WIN98_TEXT);
    surf_fill_rect(sid, x + 3u, y + 3u, 1u, h - 6u, WIN98_TEXT);
    surf_fill_rect(sid, x + w - 4u, y + 3u, 1u, h - 6u, WIN98_TEXT);
}

/* Button caption for a key. Digits come from the key id, so the grid and
 * the labels cannot disagree. */
static const char *calc_key_label(int k)
{
    /* One caption table (calc.h): the standalone Calculator app paints the
     * same labels, and two copies drifted once already. */
    return calc_key_name(k);
}

static void calc_fill(void)
{
    uint32_t sid = CALC_WIN_ID;
    char disp[24];
    uint32_t n = 0, off = 0, tw, x, i;

    if (!calc_ui_ready)
        calc_ui_init();

    surf_fill_rect(sid, 0, 0, CALC_CLIENT_W, CALC_CLIENT_H, WIN98_FACE);

    /* Display: sunken white field, right-aligned like the original. A long
     * value that cannot fit drops its leading characters rather than
     * painting over the border (surf_text_run has no other clip). */
    surf_fill_rect(sid, CALC_PAD, CALC_PAD, CALC_GRID_W, CALC_DISPLAY_H, WIN98_CLIENT_BG);
    surf_bevel(sid, CALC_PAD, CALC_PAD, CALC_GRID_W, CALC_DISPLAY_H, 0);
    calc_display(&calc_state, disp, (uint32_t)sizeof(disp));
    while (disp[n] != '\0') /* bound: 24 */
        n++;
    tw = ui_text_n_w(disp, n);
    while (off < n && tw > CALC_GRID_W - 8u) /* bound: 24 */
    {
        off++;
        tw = ui_text_n_w(disp + off, n - off);
    }
    x = CALC_PAD + CALC_GRID_W - 4u - tw;
    surf_text_run(sid, x, CALC_PAD + 6u, disp + off, n - off, WIN98_TEXT, WIN98_CLIENT_BG);

    /* Buttons are child controls: the painter walks the list, so the focus
     * ring lands on the same rectangle ctrl_hit() reports. */
    for (i = 0; i < (uint32_t)calc_ui.n; i++) /* bound: CTRL_MAX */
    {
        const ctrl_t *c = &calc_ui.c[i];
        surf_button(sid, (uint32_t)c->x, (uint32_t)c->y, (uint32_t)c->w, (uint32_t)c->h, c->label,
                    1);
        if (c->flags & (uint8_t)CTRL_F_FOCUS)
            surf_focus_rect(sid, (uint32_t)c->x, (uint32_t)c->y, (uint32_t)c->w,
                            (uint32_t)c->h);
    }
}

static void calc_click(uint32_t lx, uint32_t ly)
{
    int i, k;
    if (!calc_ui_ready)
        calc_ui_init();
    i = ctrl_hit(&calc_ui, lx, ly);
    if (i < 0)
        return;
    (void)ctrl_focus(&calc_ui, i);
    k = ctrl_activate(&calc_ui, i);
    if (k < 0)
        return;
    calc_key(&calc_state, k);
    calc_fill();
    frame_dirty = 1;
}

/* Keyboard: the calculator takes the same characters a user types on the
 * keypad, so `calc` is usable without the mouse. Tab and Shift+Tab walk the
 * button controls and Space presses the focused one, which is the dialog
 * keyboard model the Win98 calculator also exposes. Enter stays "=" rather
 * than "press the focused button", because arithmetic from the keypad is
 * this window's primary use. */
static int calc_keypress(uint16_t code)
{
    char ch;
    int k;
    if (!calc_ui_ready)
        calc_ui_init();
    if (code == KEY_TAB)
    {
        if (ctrl_focus_next(&calc_ui, kbd_mods.shift ? -1 : 1) >= 0)
        {
            calc_fill();
            frame_dirty = 1;
            return 1;
        }
        return 0;
    }
    ch = keycode_to_ascii(code, &kbd_mods);
    if (ch == ' ')
    {
        int fi = ctrl_focused(&calc_ui);
        if (fi < 0)
            return 0;
        k = ctrl_activate(&calc_ui, fi);
        if (k < 0)
            return 0;
        calc_key(&calc_state, k);
        calc_fill();
        frame_dirty = 1;
        return 1;
    }
    if (ch == 0)
        return 0;
    k = calc_key_from_char(ch);
    if (k == CALC_K_NONE)
        return 0;
    calc_key(&calc_state, k);
    calc_fill();
    /* The surface changed, so the compositor must compose again: without
     * this the window keeps showing the old display until something else
     * dirties the frame. */
    frame_dirty = 1;
    return 1;
}

/* ---- Minesweeper (window id 4) --------------------------------------- */
#define MINES_WIN_ID 4u
#define MINES_WIN_X 612u
#define MINES_WIN_Y 64u
#define MINES_WIN_W (MS_CLIENT_W + 2u * (uint32_t)CHROME_BORDER)
#define MINES_WIN_H (MS_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER)

_Static_assert(MINES_WIN_W <= WM_MAX_W, "mines must fit a WM surface");
_Static_assert(MINES_WIN_H <= CHROME_WORK_H, "mines must fit the work area");
/* The board client must fit the allocator's per-surface bound; the pool
 * hands out exactly MS_CLIENT_W x MS_CLIENT_H at create (S4h). */
_Static_assert(MS_CLIENT_W <= SURF_MAX_W && MS_CLIENT_H <= SURF_MAX_H,
               "mines client must fit a pool surface");

static ms_t mines_state;

/* 98's digit colours, 1..8. */
static uint32_t mines_digit_color(uint8_t n)
{
    static const uint32_t c[9] = {0u, 0x0000FFu, 0x008000u, 0xFF0000u, 0x000080u,
                                  0x800000u, 0x008080u, 0x000000u, 0x808080u};
    return n <= 8u ? c[n] : WIN98_TEXT;
}

/* Red LED field (mine counter), black box behind it. */
static void mines_led(uint32_t sid, uint32_t x, uint32_t y, int value)
{
    char b[5];
    int neg = value < 0;
    if (neg)
        value = -value;
    if (value > 999)
        value = 999;
    /* Always three characters wide, so the field never jitters as the count
     * changes; a negative count keeps its sign in the first slot. */
    b[0] = (char)('0' + (value / 100) % 10);
    b[1] = (char)('0' + (value / 10) % 10);
    b[2] = (char)('0' + value % 10);
    b[3] = '\0';
    if (neg)
    {
        b[0] = '-';
        b[1] = (char)('0' + (value / 10) % 10);
        b[2] = (char)('0' + value % 10);
    }
    surf_fill_rect(sid, x, y, 28u, 16u, WIN98_DARK);
    surf_text(sid, x + 2u, y, b, 0xFF0000u, WIN98_DARK);
}

/* The mine itself: a black 8x8 blob with four spikes. */
static void mines_mine(uint32_t sid, uint32_t x, uint32_t y)
{
    surf_fill_rect(sid, x + 3u, y + 3u, 6u, 6u, WIN98_DARK);
    surf_fill_rect(sid, x + 4u, y + 2u, 4u, 8u, WIN98_DARK);
    surf_fill_rect(sid, x + 2u, y + 4u, 8u, 4u, WIN98_DARK);
    surf_fill_rect(sid, x + 5u, y + 4u, 2u, 2u, WIN98_HI);
}

/* A planted flag: red triangle on a black pole. */
static void mines_flag(uint32_t sid, uint32_t x, uint32_t y)
{
    surf_fill_rect(sid, x + 4u, y + 2u, 1u, 8u, WIN98_DARK);
    surf_fill_rect(sid, x + 2u, y + 9u, 6u, 1u, WIN98_DARK);
    surf_fill_rect(sid, x + 5u, y + 2u, 4u, 1u, WIN98_FLAG_RED);
    surf_fill_rect(sid, x + 5u, y + 3u, 3u, 1u, WIN98_FLAG_RED);
    surf_fill_rect(sid, x + 5u, y + 4u, 2u, 1u, WIN98_FLAG_RED);
    surf_fill_rect(sid, x + 5u, y + 5u, 1u, 1u, WIN98_FLAG_RED);
}

/* The smiley: raised button, yellow face, and X eyes when the game is lost. */
static void mines_face(uint32_t sid)
{
    uint32_t x = MS_FACE_X, y = MS_FACE_Y;
    uint32_t ink = WIN98_DARK;
    surf_fill_rect(sid, x, y, MS_FACE_W, MS_FACE_H, WIN98_FACE);
    surf_bevel(sid, x, y, MS_FACE_W, MS_FACE_H, 1);
    surf_fill_rect(sid, x + 4u, y + 4u, 12u, 12u, 0xFFFF00u);
    surf_fill_rect(sid, x + 5u, y + 3u, 10u, 14u, 0xFFFF00u);
    if (mines_state.face == MS_FACE_LOSE)
    {
        /* X eyes */
        surf_fill_rect(sid, x + 7u, y + 7u, 1u, 1u, ink);
        surf_fill_rect(sid, x + 8u, y + 8u, 1u, 1u, ink);
        surf_fill_rect(sid, x + 9u, y + 7u, 1u, 1u, ink);
        surf_fill_rect(sid, x + 12u, y + 7u, 1u, 1u, ink);
        surf_fill_rect(sid, x + 13u, y + 8u, 1u, 1u, ink);
        surf_fill_rect(sid, x + 14u, y + 7u, 1u, 1u, ink);
        surf_fill_rect(sid, x + 9u, y + 13u, 6u, 1u, ink); /* frown */
        surf_fill_rect(sid, x + 8u, y + 12u, 1u, 1u, ink);
        surf_fill_rect(sid, x + 15u, y + 12u, 1u, 1u, ink);
    }
    else
    {
        surf_fill_rect(sid, x + 8u, y + 7u, 1u, 2u, ink);
        surf_fill_rect(sid, x + 13u, y + 7u, 1u, 2u, ink);
        if (mines_state.face == MS_FACE_WIN)
        {
            surf_fill_rect(sid, x + 9u, y + 12u, 6u, 1u, ink); /* grin */
            surf_fill_rect(sid, x + 8u, y + 11u, 1u, 1u, ink);
            surf_fill_rect(sid, x + 15u, y + 11u, 1u, 1u, ink);
        }
        else
        {
            surf_fill_rect(sid, x + 9u, y + 14u, 4u, 1u, ink); /* smile */
            surf_fill_rect(sid, x + 8u, y + 13u, 1u, 1u, ink);
            surf_fill_rect(sid, x + 13u, y + 13u, 1u, 1u, ink);
        }
    }
}

static void mines_fill(void)
{
    uint32_t sid = MINES_WIN_ID;
    int x, y;
    char num[2];

    surf_fill_rect(sid, 0, 0, MS_CLIENT_W, MS_CLIENT_H, WIN98_FACE);

    /* Header: two sunken LED fields around the face, as in the original. The
     * right field counts cells left to clear - this desktop has no
     * monotonic clock for the display server, so showing a dead "000"
     * timer would be a lie painted on screen. */
    mines_led(sid, MS_COUNTER_X, MS_COUNTER_Y, ms_mines_left(&mines_state));
    mines_led(sid, MS_TIMER_X, MS_TIMER_Y,
              (int)(MS_W * MS_H - MS_MINES) - (int)mines_state.opened);
    mines_face(sid);

    for (y = 0; y < MS_H; y++)
    {
        for (x = 0; x < MS_W; x++)
        {
            uint32_t px = ms_cell_x(x), py = ms_cell_y(y);
            surf_fill_rect(sid, px, py, MS_CELL, MS_CELL, WIN98_FACE);
            if (mines_state.open[y][x])
            {
                /* A cleared cell is flat with a 1px sunken grid line. */
                surf_fill_rect(sid, px, py, MS_CELL, 1u, WIN98_SHADOW);
                surf_fill_rect(sid, px, py, 1u, MS_CELL, WIN98_SHADOW);
                if (mines_state.mine[y][x])
                    mines_mine(sid, px + 4u, py + 4u);
                else if (mines_state.num[y][x] != 0)
                {
                    num[0] = (char)('0' + mines_state.num[y][x]);
                    num[1] = '\0';
                    surf_text(sid, px + 4u, py, num, mines_digit_color(mines_state.num[y][x]),
                              WIN98_FACE);
                }
                continue;
            }
            surf_bevel(sid, px, py, MS_CELL, MS_CELL, 1);
            if (mines_state.flag[y][x])
                mines_flag(sid, px + 4u, py + 4u);
            /* This hosted fallback only draws flags; the app
             * (apps/mines/main.c) is what reveals the mines and marks a
             * wrong flag on a loss. The fallback goes when every image
             * ships build/mines.elf. */
        }
    }
}

static void mines_click(uint32_t lx, uint32_t ly)
{
    int cell;
    if (ms_face_hit(lx, ly))
    {
        ms_reset(&mines_state);
        mines_fill();
        frame_dirty = 1;
        return;
    }
    cell = ms_cell_at(lx, ly);
    if (cell < 0)
        return;
    ms_open(&mines_state, cell % MS_W, cell / MS_W);
    mines_fill();
    frame_dirty = 1;
}

static void mines_click_right(uint32_t lx, uint32_t ly)
{
    int cell = ms_cell_at(lx, ly);
    if (cell < 0)
        return;
    ms_flag(&mines_state, cell % MS_W, cell / MS_W);
    mines_fill();
    frame_dirty = 1;
}

static int mines_keypress(uint16_t code)
{
    if (code == KEY_R) /* restart, the key 98's own "New game" is on */
    {
        ms_reset(&mines_state);
        mines_fill();
        frame_dirty = 1;
        return 1;
    }
    return 0;
}

/* ---- surface pixel primitives ----------------------------------------- *
 * surf_fill_rect is the one validated write path into a client surface. The
 * two apps below need single pixels and outlines as well as fills, so these
 * three helpers sit on top of it and clip to the SLOT's own bounds (a
 * 240x200 surface must never take a 400-pixel-wide write). */
static void surf_plot(uint32_t sid, int32_t x, int32_t y, uint32_t rgb)
{
    if (x < 0 || y < 0 || x >= (int32_t)surf_max_w(sid) || y >= (int32_t)surf_max_h(sid))
        return;
    surf_fill_rect(sid, (uint32_t)x, (uint32_t)y, 1u, 1u, rgb);
}

/* Bresenham between two inclusive endpoints. */
static void surf_line(uint32_t sid, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t rgb)
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int32_t dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int32_t sx = x0 < x1 ? 1 : -1;
    int32_t sy = y0 < y1 ? 1 : -1;
    int32_t err = (dy > dx ? -dy : dx) / 2;
    for (;;)
    {
        surf_plot(sid, x0, y0, rgb);
        if (x0 == x1 && y0 == y1)
            break;
        {
            int32_t e2 = err;
            if (e2 > -dx)
            {
                err -= dy;
                x0 += sx;
            }
            if (e2 < dy)
            {
                err += dx;
                y0 += sy;
            }
        }
    }
}

static void surf_rect_outline(uint32_t sid, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb)
{
    if (w <= 0 || h <= 0)
        return;
    surf_line(sid, x, y, x + w - 1, y, rgb);
    surf_line(sid, x, y + h - 1, x + w - 1, y + h - 1, rgb);
    surf_line(sid, x, y, x, y + h - 1, rgb);
    surf_line(sid, x + w - 1, y, x + w - 1, y + h - 1, rgb);
}

/* Outline of the axis-aligned ellipse inscribed in the rx/ry box: a pixel is
 * on the outline when it is inside the ellipse and at least one right/down
 * neighbour is outside. The test is the ellipse equation in integers, so
 * there is no float here and a test can predict every pixel. */
static void surf_ellipse(uint32_t sid, int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint32_t rgb)
{
    int64_t a = (int64_t)rx * (int64_t)rx; /* x^2 scale */
    int64_t b = (int64_t)ry * (int64_t)ry; /* y^2 scale */
    int64_t edge;
    int32_t dx, dy;
    if (rx <= 0 || ry <= 0)
    {
        surf_plot(sid, cx, cy, rgb);
        return;
    }
    edge = a * b;
    for (dy = -ry; dy <= ry; dy++) /* bound: SURF_MAX_H */
    {
        for (dx = -rx; dx <= rx; dx++) /* bound: SURF_MAX_W */
        {
            int64_t in = (int64_t)dx * dx * b + (int64_t)dy * dy * a;
            int64_t in_r = (int64_t)(dx + 1) * (dx + 1) * b + (int64_t)dy * dy * a;
            int64_t in_d = (int64_t)dx * dx * b + (int64_t)(dy + 1) * (dy + 1) * a;
            if (in <= edge && (in_r > edge || in_d > edge))
                surf_plot(sid, cx + dx, cy + dy, rgb);
        }
    }
}

/* ---- Paint (window id 5) ---------------------------------------------- *
 * MS Paint: the canvas is the window's own client surface, the tool column
 * and palette are repainted in place, and the model (paint.h) says what a
 * press meant. Freehand tools paint as the pointer moves; the shape tools
 * commit from anchor to release, because a preview would need a backup of
 * the canvas to erase and a freestanding ELF has no room for one. */
#define PAINT_WIN_ID 5u
#define PAINT_WIN_X 84u
#define PAINT_WIN_Y 74u
#define PAINT_WIN_W (PA_CLIENT_W + 2u * (uint32_t)CHROME_BORDER)
#define PAINT_WIN_H (PA_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER)

_Static_assert(PA_CLIENT_W <= SURF_MAX_W && PA_CLIENT_H <= SURF_MAX_H,
               "paint client must fit a full surface");
_Static_assert(PAINT_WIN_W <= WM_MAX_W, "paint must fit a WM surface");
_Static_assert(PAINT_WIN_H <= WM_MAX_H, "paint must fit a WM surface");
_Static_assert(PAINT_WIN_H <= CHROME_WORK_H, "paint must fit the work area");

static pa_t pa_state;

/* The colour a stroke plots: the eraser paints the background. */
static uint32_t paint_rgb(void)
{
    if (pa_state.tool == (uint8_t)PA_TOOL_ERASER)
        return PA_BG_RGB;
    return pa_pen_rgb(&pa_state);
}

/* One blob (square, of pa_radius) clipped to the canvas rectangle. */
static void paint_dot(int32_t x, int32_t y)
{
    int r = pa_radius(pa_state.tool);
    uint32_t c = paint_rgb();
    int32_t dx, dy;
    for (dy = -r; dy <= r; dy++) /* bound: 11 */
    {
        for (dx = -r; dx <= r; dx++) /* bound: 11 */
        {
            int32_t px = x + dx, py = y + dy;
            if (px < (int32_t)PA_CANVAS_X || px >= (int32_t)PA_CLIENT_W)
                continue;
            if (py < (int32_t)PA_CANVAS_Y || py >= (int32_t)PA_CANVAS_H)
                continue;
            surf_fill_rect(PAINT_WIN_ID, (uint32_t)px, (uint32_t)py, 1u, 1u, c);
        }
    }
}

/* A freehand segment: every pixel of the Bresenham line gets a blob, which
 * is what makes a fast mouse move paint a continuous stroke instead of a
 * dotted one. */
static void paint_seg(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int32_t dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int32_t sx = x0 < x1 ? 1 : -1;
    int32_t sy = y0 < y1 ? 1 : -1;
    int32_t err = (dy > dx ? -dy : dx) / 2;
    for (;;)
    {
        paint_dot(x0, y0);
        if (x0 == x1 && y0 == y1)
            break;
        {
            int32_t e2 = err;
            if (e2 > -dx)
            {
                err -= dy;
                x0 += sx;
            }
            if (e2 < dy)
            {
                err += dx;
                y0 += sy;
            }
        }
    }
}

/* Tool pictograms: the six shapes a user has to tell apart at 26px. */
static void paint_tool_glyph(int t, uint32_t x, uint32_t y)
{
    switch (t)
    {
    case PA_TOOL_PENCIL:
        surf_line(PAINT_WIN_ID, (int32_t)x + 7, (int32_t)y + 19, (int32_t)x + 19, (int32_t)y + 7, WIN98_DARK);
        surf_line(PAINT_WIN_ID, (int32_t)x + 6, (int32_t)y + 19, (int32_t)x + 7, (int32_t)y + 17, 0xC0A000u);
        break;
    case PA_TOOL_BRUSH:
        for (int k = -1; k <= 1; k++)
            surf_line(PAINT_WIN_ID, (int32_t)x + 8 + k, (int32_t)y + 19,
                      (int32_t)x + 19 + k, (int32_t)y + 9, WIN98_DARK);
        break;
    case PA_TOOL_ERASER:
        surf_fill_rect(PAINT_WIN_ID, x + 7, y + 8, 12, 10, 0xFFFFFFu);
        surf_rect_outline(PAINT_WIN_ID, (int32_t)x + 7, (int32_t)y + 8, 12, 10, WIN98_SHADOW);
        break;
    case PA_TOOL_LINE:
        surf_line(PAINT_WIN_ID, (int32_t)x + 7, (int32_t)y + 19, (int32_t)x + 19, (int32_t)y + 7, WIN98_DARK);
        break;
    case PA_TOOL_RECT:
        surf_rect_outline(PAINT_WIN_ID, (int32_t)x + 6, (int32_t)y + 8, 14, 11, WIN98_DARK);
        break;
    default:
        surf_ellipse(PAINT_WIN_ID, (int32_t)x + 13, (int32_t)y + 13, 7, 5, WIN98_DARK);
        break;
    }
}

/* The non-canvas chrome: tool column, Clear button, current colour and the
 * palette band. Redrawn on every tool/colour change; the canvas is never
 * touched here, so a user's work survives a palette click. */
static void paint_chrome(void)
{
    uint32_t sid = PAINT_WIN_ID;
    uint32_t i;
    surf_fill_rect(sid, 0, 0, PA_TOOL_W, PA_CLIENT_H, WIN98_FACE);
    surf_fill_rect(sid, 0, PA_PAL_Y, PA_CLIENT_W, PA_PAL_H, WIN98_FACE);
    for (i = 0; i < (uint32_t)PA_TOOL_N; i++) /* bound: PA_TOOL_N */
    {
        uint32_t x, y, w, h;
        int on = pa_state.tool == (uint8_t)i;
        pa_tool_rect((int)i, &x, &y, &w, &h);
        surf_fill_rect(sid, x, y, w, h, on ? WIN98_CLIENT_BG : WIN98_FACE);
        surf_bevel(sid, x, y, w, h, on ? 0 : 1);
        paint_tool_glyph((int)i, x, y);
    }
    /* Clear: a white sheet with a red cross. */
    surf_fill_rect(sid, PA_CLEAR_X, PA_CLEAR_Y, PA_CLEAR_W, PA_CLEAR_H, WIN98_FACE);
    surf_bevel(sid, PA_CLEAR_X, PA_CLEAR_Y, PA_CLEAR_W, PA_CLEAR_H, 1);
    surf_fill_rect(sid, PA_CLEAR_X + 7u, PA_CLEAR_Y + 6u, 12u, 14u, WIN98_CLIENT_BG);
    surf_rect_outline(sid, (int32_t)PA_CLEAR_X + 7, (int32_t)PA_CLEAR_Y + 6, 12, 14, WIN98_SHADOW);
    surf_line(sid, (int32_t)PA_CLEAR_X + 9, (int32_t)PA_CLEAR_Y + 9,
              (int32_t)PA_CLEAR_X + 16, (int32_t)PA_CLEAR_Y + 17, 0xC00000u);
    surf_line(sid, (int32_t)PA_CLEAR_X + 16, (int32_t)PA_CLEAR_Y + 9,
              (int32_t)PA_CLEAR_X + 9, (int32_t)PA_CLEAR_Y + 17, 0xC00000u);
    /* Current colour: face box with a sunken swatch. */
    surf_fill_rect(sid, PA_FG_X, PA_FG_Y, PA_FG_W, PA_FG_H, WIN98_FACE);
    surf_bevel(sid, PA_FG_X, PA_FG_Y, PA_FG_W, PA_FG_H, 0);
    surf_fill_rect(sid, PA_FG_X + 4u, PA_FG_Y + 4u, PA_FG_W - 8u, PA_FG_H - 8u, pa_color(pa_state.fg));
    for (i = 0; i < (uint32_t)PA_SW_N; i++) /* bound: PA_SW_N */
    {
        uint32_t x, y, w, h;
        pa_swatch_rect((int)i, &x, &y, &w, &h);
        surf_fill_rect(sid, x, y, w, h, pa_color(i));
        surf_bevel(sid, x, y, w, h, 0);
        if (pa_state.fg == (uint8_t)i)
            surf_rect_outline(sid, (int32_t)x - 1, (int32_t)y - 1, (int32_t)w + 2, (int32_t)h + 2,
                              WIN98_DARK);
    }
}

/* Blank sheet: the whole canvas in the background colour. */
static void paint_clear_canvas(void)
{
    surf_fill_rect(PAINT_WIN_ID, PA_CANVAS_X, PA_CANVAS_Y, PA_CANVAS_W, PA_CANVAS_H, PA_BG_RGB);
}

static void paint_fill(void)
{
    paint_clear_canvas();
    paint_chrome();
}

static void paint_click(uint32_t lx, uint32_t ly)
{
    int a = pa_press(&pa_state, lx, ly);
    if (a == PA_ACT_TOOL || a == PA_ACT_COLOR)
        paint_chrome();
    else if (a == PA_ACT_CLEAR)
        paint_clear_canvas();
    else if (a == PA_ACT_DOWN && !pa_is_shape(pa_state.tool))
        paint_dot(pa_state.ax, pa_state.ay);
    else
        return; /* a shape anchor: nothing painted until release */
    frame_dirty = 1;
}

/* Pointer motion while the left button is held inside the Paint window. */
static void paint_drag(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    uint32_t lx, ly;
    int32_t ox, oy;
    if (!pa_state.drawing)
        return;
    if (wm_get(PAINT_WIN_ID, &wi) != 0)
        return;
    if (px < wm_client_x(wi.x) || py < win_client_y(&wi) ||
        px >= wm_client_x(wi.x) + wm_client_w(wi.w) ||
        py >= win_client_y(&wi) + win_client_h(&wi))
        return;
    lx = px - wm_client_x(wi.x);
    ly = py - win_client_y(&wi);
    ox = pa_state.lx;
    oy = pa_state.ly;
    if (!pa_move(&pa_state, lx, ly))
        return;
    paint_seg(ox, oy, pa_state.lx, pa_state.ly);
    frame_dirty = 1;
}

/* Release: the shape tools draw their outline now, from the anchor to the
 * release point. A release outside the client keeps the last in-window
 * point, so a drag that leaves the window still commits where it left. */
static void paint_release(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    uint32_t lx, ly;
    int shape;
    uint32_t c;
    if (!pa_state.drawing)
        return;
    lx = (uint32_t)pa_state.lx;
    ly = (uint32_t)pa_state.ly;
    if (wm_get(PAINT_WIN_ID, &wi) == 0 && px >= wm_client_x(wi.x) && py >= win_client_y(&wi) &&
        px < wm_client_x(wi.x) + wm_client_w(wi.w) &&
        py < win_client_y(&wi) + win_client_h(&wi))
    {
        lx = px - wm_client_x(wi.x);
        ly = py - win_client_y(&wi);
    }
    shape = pa_release(&pa_state, lx, ly);
    if (!shape)
        return;
    c = pa_pen_rgb(&pa_state);
    if (pa_state.tool == (uint8_t)PA_TOOL_LINE)
        surf_line(PAINT_WIN_ID, pa_state.ax, pa_state.ay, pa_state.lx, pa_state.ly, c);
    else if (pa_state.tool == (uint8_t)PA_TOOL_RECT)
    {
        int32_t x = pa_state.ax < pa_state.lx ? pa_state.ax : pa_state.lx;
        int32_t y = pa_state.ay < pa_state.ly ? pa_state.ay : pa_state.ly;
        int32_t w = (pa_state.ax < pa_state.lx ? pa_state.lx - pa_state.ax : pa_state.ax - pa_state.lx) + 1;
        int32_t h = (pa_state.ay < pa_state.ly ? pa_state.ly - pa_state.ay : pa_state.ay - pa_state.ly) + 1;
        surf_rect_outline(PAINT_WIN_ID, x, y, w, h, c);
    }
    else
    {
        int32_t rx = (pa_state.ax < pa_state.lx ? pa_state.lx - pa_state.ax : pa_state.ax - pa_state.lx) / 2;
        int32_t ry = (pa_state.ay < pa_state.ly ? pa_state.ly - pa_state.ay : pa_state.ay - pa_state.ly) / 2;
        int32_t cx = (pa_state.ax + pa_state.lx) / 2;
        int32_t cy = (pa_state.ay + pa_state.ly) / 2;
        surf_ellipse(PAINT_WIN_ID, cx, cy, rx, ry, c);
    }
    frame_dirty = 1;
}

/* Keyboard: C/Delete clears the sheet, 1..6 pick a tool. */
static int paint_keypress(uint16_t code)
{
    int t = -1;
    switch (code)
    {
    case KEY_DELETE:
    case KEY_BACKSPACE:
        paint_clear_canvas();
        frame_dirty = 1;
        return 1;
    case KEY_1:
        t = PA_TOOL_PENCIL;
        break;
    case KEY_2:
        t = PA_TOOL_BRUSH;
        break;
    case KEY_3:
        t = PA_TOOL_ERASER;
        break;
    case KEY_4:
        t = PA_TOOL_LINE;
        break;
    case KEY_5:
        t = PA_TOOL_RECT;
        break;
    case KEY_6:
        t = PA_TOOL_ELLIPSE;
        break;
    default:
        return 0;
    }
    pa_state.tool = (uint8_t)t;
    pa_state.drawing = 0u;
    paint_chrome();
    frame_dirty = 1;
    return 1;
}

/* ---- Solitaire (window id 6) ------------------------------------------ *
 * Klondike on the green felt: stock/waste top left, four foundations top
 * right, seven tableau columns below. Click the source, click the
 * destination - the model (solitaire.h) owns every rule, this paints the
 * board it describes and feeds it presses. */
#define SOL_WIN_ID 6u
#define SOL_WIN_X 68u
#define SOL_WIN_Y 76u
#define SOL_WIN_W (SOL_CLIENT_W + 2u * (uint32_t)CHROME_BORDER)
#define SOL_WIN_H (SOL_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER)

_Static_assert(SOL_CLIENT_W <= SURF_MAX_W && SOL_CLIENT_H <= SURF_MAX_H,
               "solitaire client must fit a full surface");
_Static_assert(SOL_WIN_W <= WM_MAX_W, "solitaire must fit a WM surface");
_Static_assert(SOL_WIN_H <= WM_MAX_H, "solitaire must fit a WM surface");
_Static_assert(SOL_WIN_H <= CHROME_WORK_H, "solitaire must fit the work area");

static sol_t sol_state;
static uint32_t sol_seed;

/* The card colours and the 8x7 suit marks live in gui/solitaire.h so the
 * app and this fallback paint the same pack. */
static void sol_suit_glyph(uint32_t sid, uint32_t x, uint32_t y, uint8_t suit)
{
    const uint8_t *b = sol_suit_bitmap[suit & 3u];
    uint32_t r, c;
    uint32_t col = sol_suit_color(suit);
    for (r = 0; r < 8u; r++) /* bound: 8 */
        for (c = 0; c < 7u; c++) /* bound: 7 */
            if (b[r] & (uint8_t)(0x40u >> c))
                surf_fill_rect(sid, x + c, y + r, 1u, 1u, col);
}

/* One card. `sel` draws the navy pick-up frame instead of the grey edge. */
static void sol_card_paint(uint32_t sid, uint32_t x, uint32_t y, const sol_card_t *c, int up, int sel)
{
    if (!up)
    {
        surf_fill_rect(sid, x, y, SOL_CARD_W, SOL_CARD_H, SOL_CARD_BACK);
        surf_rect_outline(sid, (int32_t)x, (int32_t)y, (int32_t)SOL_CARD_W, (int32_t)SOL_CARD_H, WIN98_HI);
        surf_rect_outline(sid, (int32_t)x + 3, (int32_t)y + 3, (int32_t)SOL_CARD_W - 6, (int32_t)SOL_CARD_H - 6,
                          WIN98_HI);
        return;
    }
    surf_fill_rect(sid, x, y, SOL_CARD_W, SOL_CARD_H, SOL_CARD_FACE);
    surf_rect_outline(sid, (int32_t)x, (int32_t)y, (int32_t)SOL_CARD_W, (int32_t)SOL_CARD_H,
                      sel ? WIN98_TITLE : SOL_CARD_EDGE);
    if (sel)
        surf_rect_outline(sid, (int32_t)x + 1, (int32_t)y + 1, (int32_t)SOL_CARD_W - 2,
                          (int32_t)SOL_CARD_H - 2, WIN98_TITLE);
    surf_text(sid, x + 2u, y + 3u, sol_rank_label(c->rank), sol_suit_color(c->suit), SOL_CARD_FACE);
    sol_suit_glyph(sid, x + 2u, y + 19u, c->suit);
}

/* An empty pile slot: a sunken green outline, the 98 placeholder. */
static void sol_slot(uint32_t sid, uint32_t x, uint32_t y)
{
    surf_rect_outline(sid, (int32_t)x, (int32_t)y, (int32_t)SOL_CARD_W, (int32_t)SOL_CARD_H, SOL_SLOT_EDGE);
    surf_rect_outline(sid, (int32_t)x + 1, (int32_t)y + 1, (int32_t)SOL_CARD_W - 2, (int32_t)SOL_CARD_H - 2,
                      SOL_SLOT_EDGE);
}

static void sol_fill(void)
{
    uint32_t sid = SOL_WIN_ID;
    int i, j;
    surf_fill_rect(sid, 0, 0, SOL_CLIENT_W, SOL_CLIENT_H, SOL_FELT);

    /* Stock (or the empty slot that means "click to recycle"). */
    if (sol_state.stock.n > 0u)
        sol_card_paint(sid, (uint32_t)SOL_STOCK_X, (uint32_t)SOL_TOP_Y,
                       &sol_state.stock.c[sol_state.stock.n - 1u], 0, 0);
    else
        sol_slot(sid, (uint32_t)SOL_STOCK_X, (uint32_t)SOL_TOP_Y);

    /* Waste: only the top card is shown, which is what Draw One means. */
    if (sol_state.waste.n > 0u)
        sol_card_paint(sid, (uint32_t)SOL_WASTE_X, (uint32_t)SOL_TOP_Y,
                       &sol_state.waste.c[sol_state.waste.n - 1u], 1,
                       sol_state.sel_pile == SOL_SEL_WASTE);
    else
        sol_slot(sid, (uint32_t)SOL_WASTE_X, (uint32_t)SOL_TOP_Y);

    for (i = 0; i < (int)SOL_FOUND_N; i++) /* bound: SOL_FOUND_N */
    {
        uint32_t fx = sol_found_x(i);
        if (sol_state.found[i].n > 0u)
            sol_card_paint(sid, fx, (uint32_t)SOL_FOUND_Y,
                           &sol_state.found[i].c[sol_state.found[i].n - 1u], 1, 0);
        else
            sol_slot(sid, fx, (uint32_t)SOL_FOUND_Y);
    }

    for (i = 0; i < (int)SOL_TAB_N; i++) /* bound: SOL_TAB_N */
    {
        const sol_pile_t *p = &sol_state.tab[i];
        uint32_t cx = sol_tab_x(i);
        if (p->n == 0u)
        {
            sol_slot(sid, cx, (uint32_t)SOL_TAB_Y);
            continue;
        }
        for (j = 0; j < (int)p->n; j++) /* bound: SOL_MAX */
        {
            uint32_t cy = sol_tab_y(i, j, p->n);
            int sel = sol_state.sel_pile == i && sol_state.sel_idx == j;
            /* Every card but the last is painted only down to the next
             * card's top edge, so a long column never draws a full 44px
             * card over the one below it. */
            if (j + 1 < (int)p->n)
            {
                uint32_t next = sol_tab_y(i, j + 1, p->n);
                uint32_t strip = next > cy ? next - cy : 1u;
                if (strip > SOL_CARD_H)
                    strip = SOL_CARD_H;
                if (!p->up[j])
                    surf_fill_rect(sid, cx, cy, SOL_CARD_W, strip, SOL_CARD_BACK);
                else
                {
                    sol_card_paint(sid, cx, cy, &p->c[j], 1, sel);
                    surf_fill_rect(sid, cx + 1u, cy + strip, SOL_CARD_W - 2u, SOL_CARD_H - strip, SOL_FELT);
                }
                /* A face-down strip needs its edge too. */
                if (!p->up[j])
                {
                    surf_line(sid, (int32_t)cx, (int32_t)cy, (int32_t)cx, (int32_t)cy + (int32_t)strip, WIN98_HI);
                    surf_line(sid, (int32_t)cx + (int32_t)SOL_CARD_W - 1, (int32_t)cy,
                              (int32_t)cx + (int32_t)SOL_CARD_W - 1, (int32_t)cy + (int32_t)strip, WIN98_HI);
                }
            }
            else
                sol_card_paint(sid, cx, cy, &p->c[j], p->up[j], sel);
        }
    }

    /* The 98 win: every foundation complete. A raised banner over the felt is
     * the whole celebration this desktop can offer (no cascade animation -
     * the surfaces have no second buffer to animate through). */
    if (sol_state.won)
    {
        uint32_t bx = SOL_CLIENT_W / 2u - 60u, by = SOL_CLIENT_H / 2u - 14u;
        surf_fill_rect(sid, bx, by, 120u, 28u, WIN98_FACE);
        surf_bevel(sid, bx, by, 120u, 28u, 1);
        surf_text(sid, bx + 28u, by + 6u, "YOU WIN!", WIN98_TEXT, WIN98_FACE);
    }
}

static void sol_board_click(uint32_t lx, uint32_t ly)
{
    if (sol_click(&sol_state, lx, ly))
    {
        sol_state.won = (uint8_t)sol_win(&sol_state);
        sol_fill();
        frame_dirty = 1;
    }
}

static void sol_new_deal(void)
{
    sol_seed += 0x9E3779B9u;
    sol_deal(&sol_state, sol_seed | 1u);
    sol_fill();
    frame_dirty = 1;
}

/* N: new deal. Space: send the selection to a foundation. */
static int sol_keypress(uint16_t code)
{
    if (code == KEY_N)
    {
        sol_new_deal();
        return 1;
    }
    if (code == KEY_SPACE)
    {
        if (sol_auto(&sol_state))
        {
            sol_state.won = (uint8_t)sol_win(&sol_state);
            sol_fill();
            frame_dirty = 1;
        }
        return 1;
    }
    return 0;
}

/* ---- Character Map (window id 7) -------------------------------------- *
 * One font, one page: the 8x16 face's printable ASCII in a 16x6 grid, a
 * copy string, and two buttons. Pressing a glyph selects it and appends it
 * (98's double-click shortcut); Copy types the string at the shell prompt
 * through the console key path, which is this desktop's only clipboard. */
#define CHARMAP_WIN_ID 7u
#define CHARMAP_WIN_X 132u
#define CHARMAP_WIN_Y 82u
#define CHARMAP_WIN_W (CM_CLIENT_W + 2u * (uint32_t)CHROME_BORDER)
#define CHARMAP_WIN_H (CM_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER)

_Static_assert(CM_CLIENT_W <= SURF_MAX_W && CM_CLIENT_H <= SURF_MAX_H,
               "character map client must fit a full surface");
_Static_assert(CHARMAP_WIN_W <= WM_MAX_W, "character map must fit a WM surface");
_Static_assert(CHARMAP_WIN_H <= WM_MAX_H, "character map must fit a WM surface");
_Static_assert(CHARMAP_WIN_H <= CHROME_WORK_H, "character map must fit the work area");
_Static_assert(CM_GRID_X + CM_GRID_W <= CM_CLIENT_W, "the grid must fit the client");
_Static_assert(CM_GRID_Y + CM_GRID_H < CM_LABEL_Y, "the grid must sit above the field");
_Static_assert(CM_FIELD_Y + CM_FIELD_H < CM_BTN_Y, "the field must sit above the buttons");

static cm_t cm_state;

static void cm_fill(void)
{
    uint32_t sid = CHARMAP_WIN_ID;
    uint32_t i;
    surf_fill_rect(sid, 0, 0, CM_CLIENT_W, CM_CLIENT_H, WIN98_FACE);
    surf_text(sid, 8u, CM_HEAD_Y, "Font: Moonlight UI 8x16", WIN98_TEXT, WIN98_FACE);

    for (i = 0; i < CM_N; i++) /* bound: CM_N */
    {
        uint32_t x, y, w, h;
        char ch = cm_char(i);
        int on = cm_state.sel == (uint8_t)i;
        cm_cell_rect(i, &x, &y, &w, &h);
        if (on)
        {
            surf_fill_rect(sid, x, y, w, h, WIN98_SELECT);
            surf_text_grid(sid, x + 7u, y + 4u, &ch, 1u, WIN98_SELECT_FG);
        }
        else
        {
            surf_fill_rect(sid, x, y, w, h, WIN98_CLIENT_BG);
            surf_fill_rect(sid, x, y, w, 1u, WIN98_SHADOW);
            surf_fill_rect(sid, x, y, 1u, h, WIN98_SHADOW);
            surf_text_grid(sid, x + 7u, y + 4u, &ch, 1u, WIN98_TEXT);
        }
    }

    /* "Characters to copy:" plus the sunken field holding them. */
    surf_text(sid, CM_FIELD_X, CM_LABEL_Y, "Characters to copy:", WIN98_TEXT, WIN98_FACE);
    surf_fill_rect(sid, CM_FIELD_X, CM_FIELD_Y, CM_FIELD_W, CM_FIELD_H, WIN98_CLIENT_BG);
    surf_bevel(sid, CM_FIELD_X, CM_FIELD_Y, CM_FIELD_W, CM_FIELD_H, 0);
    if (cm_state.len > 0u)
        surf_text(sid, CM_FIELD_X + 4u, CM_FIELD_Y + 3u, cm_state.text, WIN98_TEXT, WIN98_CLIENT_BG);

    surf_button(sid, CM_BTN_COPY_X, CM_BTN_Y, CM_BTN_W, CM_BTN_H, "Copy", 1);
    surf_button(sid, CM_BTN_CLEAR_X, CM_BTN_Y, CM_BTN_W, CM_BTN_H, "Clear", 1);
}

/* Copy: the clipboard is the console. Each character goes down the same key
 * path the keyboard uses, so the string appears at the shell prompt. */
static void charmap_copy(void)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)cm_state.len; i++) /* bound: CM_STR_MAX */
        gui_send_key_event(0, (uint32_t)(uint8_t)cm_state.text[i], 0u, 1u);
}

static void charmap_click(uint32_t lx, uint32_t ly)
{
    switch (cm_press(&cm_state, lx, ly))
    {
    case CM_ACT_COPY:
        charmap_copy();
        break;
    case CM_ACT_SELECT:
    case CM_ACT_CLEAR:
        cm_fill();
        frame_dirty = 1;
        break;
    default:
        break;
    }
}

/* Keys: arrows walk the grid, Enter appends the highlighted glyph, Backspace
 * takes one back, Delete empties the string. */
static int charmap_key(uint16_t code)
{
    switch (code)
    {
    case KEY_LEFT:
        cm_move(&cm_state, -1, 0);
        break;
    case KEY_RIGHT:
        cm_move(&cm_state, 1, 0);
        break;
    case KEY_UP:
        cm_move(&cm_state, 0, -1);
        break;
    case KEY_DOWN:
        cm_move(&cm_state, 0, 1);
        break;
    case KEY_ENTER:
    case KEY_SPACE:
        (void)cm_append(&cm_state, cm_char(cm_state.sel));
        break;
    case KEY_BACKSPACE:
        (void)cm_backspace(&cm_state);
        break;
    case KEY_DELETE:
        cm_clear(&cm_state);
        break;
    default:
        return 0;
    }
    cm_fill();
    frame_dirty = 1;
    return 1;
}

/* ---- File System (window id 2) --------------------------------------- *
 * Hosted fallback: apps/files owns both windows when the image ships it (see
 * desktop_open_files), and these painters only run for an image without
 * build/files.elf. */
#define EXPLORER_WIN_ID 2u
#define EXPLORER_WIN_W (EX_CLIENT_W + 2u * (uint32_t)CHROME_BORDER)
#define EXPLORER_WIN_H (EX_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER)

_Static_assert(EXPLORER_WIN_W <= WM_MAX_W, "explorer must fit a WM surface");
_Static_assert(EXPLORER_WIN_H <= WM_MAX_H, "explorer must fit a WM surface");
_Static_assert(EXPLORER_WIN_H <= CHROME_WORK_H, "explorer must fit the work area");

static ex_state_t ex;
static int ex_sel = -1;

/* The node under the selected row, or EX_NONE. */
static uint32_t ex_sel_id(void)
{
    return ex_sel >= 0 ? ex_child_nth(&ex, ex.folder, (uint32_t)ex_sel) : (uint32_t)EX_NONE;
}

static void trash_fill(void);

static void explorer_fill(void)
{
    uint32_t sid = EXPLORER_WIN_ID;
    uint32_t r;
    char path[64];
    char line[24];

    /* Toolbar: one flat face-grey band under a 1px shadow rule - the 98
     * command bar, with the buttons standing on it. */
    surf_fill_rect(sid, 0, 0, EX_CLIENT_W, EX_TOOLBAR_H, WIN98_FACE);
    surf_fill_rect(sid, 0, EX_TOOLBAR_H - 1u, EX_CLIENT_W, 1u, WIN98_SHADOW);
    surf_button(sid, ex_btn_x(EX_BTN_BACK), EX_BTN_Y, EX_BTN_W, EX_BTN_H, "Back", ex_can_back(&ex));
    surf_button(sid, ex_btn_x(EX_BTN_UP), EX_BTN_Y, EX_BTN_W, EX_BTN_H, "Up", ex_can_up(&ex));
    surf_button(sid, ex_btn_x(EX_BTN_DEL), EX_BTN_Y, EX_BTN_W, EX_BTN_H, "Delete",
                ex_sel >= 0 && ex_deletable(ex_sel_id()));

    /* Address strip: label, then the sunken white field with the path. */
    surf_fill_rect(sid, 0, EX_TOOLBAR_H, EX_CLIENT_W, EX_ADDRESS_H, WIN98_FACE);
    surf_text(sid, 6u, EX_TOOLBAR_H + 3u, "Address", WIN98_TEXT, WIN98_FACE);
    surf_fill_rect(sid, 62u, EX_TOOLBAR_H + 1u, EX_CLIENT_W - 68u, EX_ADDRESS_H - 2u, WIN98_CLIENT_BG);
    surf_bevel(sid, 62u, EX_TOOLBAR_H + 1u, EX_CLIENT_W - 68u, EX_ADDRESS_H - 2u, 0);
    ex_path(&ex, path, (uint32_t)sizeof(path));
    surf_text(sid, 68u, EX_TOOLBAR_H + 3u, path, WIN98_TEXT, WIN98_CLIENT_BG);

    /* Column header: two raised cells, the way 98 draws a details header -
     * each caption sits on its own raised button face. */
    {
        uint32_t hy = EX_TOOLBAR_H + EX_ADDRESS_H;
        surf_fill_rect(sid, 0, hy, EX_CLIENT_W, EX_HEADER_H, WIN98_FACE);
        surf_bevel(sid, 0, hy, 241u, EX_HEADER_H, 1);
        surf_bevel(sid, 241u, hy, EX_CLIENT_W - 241u, EX_HEADER_H, 1);
        surf_text(sid, 24u, hy + 2u, "Name", WIN98_TEXT, WIN98_FACE);
        surf_text(sid, 250u, hy + 2u, "Type", WIN98_TEXT, WIN98_FACE);
    }

    /* Rows: white page down to the status bar (the strip under the last
     * whole row is page, not a row), one entry per live child. */
    surf_fill_rect(sid, 0, EX_ROWS_Y, EX_CLIENT_W, EX_STATUS_Y - EX_ROWS_Y, WIN98_CLIENT_BG);
    for (r = 0; r < (uint32_t)EX_ROWS; r++) /* bound: 6 */
    {
        uint32_t id = ex_child_nth(&ex, ex.folder, r);
        uint32_t ry = EX_ROWS_Y + r * EX_ROW_H;
        int sel;
        if (id == (uint32_t)EX_NONE)
            break;
        sel = ((int)r == ex_sel);
        if (sel)
            surf_fill_rect(sid, 0, ry, EX_CLIENT_W, EX_ROW_H, WIN98_SELECT);
        icon_blit(surf_base(sid), surf_stride(sid), 6u, ry + 2u, ex_icon_art(id), 1);
        surf_text(sid, 24u, ry + 2u, ex_name(id), sel ? WIN98_SELECT_FG : WIN98_TEXT,
                  sel ? WIN98_SELECT : WIN98_CLIENT_BG);
        surf_text(sid, 250u, ry + 2u, ex_type_name(id), sel ? WIN98_SELECT_FG : WIN98_TEXT,
                  sel ? WIN98_SELECT : WIN98_CLIENT_BG);
    }

    /* Status bar: face grey under a 1px shadow line, live count. */
    surf_fill_rect(sid, 0, EX_STATUS_Y, EX_CLIENT_W, EX_STATUS_H, WIN98_FACE);
    surf_fill_rect(sid, 0, EX_STATUS_Y, EX_CLIENT_W, 1u, WIN98_SHADOW);
    status_line(ex_child_count(&ex, ex.folder), "object(s)", line, (uint32_t)sizeof(line));
    surf_text(sid, 6u, EX_STATUS_Y + 3u, line, WIN98_TEXT, WIN98_FACE);
}

/* A press inside the explorer's client area. Buttons first, then rows: the
 * same geometry the painter used. A second press on the selected row opens a
 * folder, which is this desktop's double-click. */
static void explorer_click(uint32_t lx, uint32_t ly)
{
    int btn = ex_btn_at(lx, ly);
    int row;
    if (btn >= 0)
    {
        if (btn == EX_BTN_BACK && ex_can_back(&ex))
        {
            ex_back(&ex);
            ex_sel = -1;
            explorer_fill();
            frame_dirty = 1;
        }
        else if (btn == EX_BTN_UP && ex_can_up(&ex))
        {
            ex_up(&ex);
            ex_sel = -1;
            explorer_fill();
            frame_dirty = 1;
        }
        else if (btn == EX_BTN_DEL && ex_deletable(ex_sel_id()))
        {
            if (ex_delete(&ex, ex_sel_id()))
            {
                ex_sel = -1;
                explorer_fill();
                trash_fill();
                frame_dirty = 1;
            }
        }
        return;
    }
    row = ex_row_at(ly);
    if (row < 0 || (uint32_t)row >= ex_child_count(&ex, ex.folder))
        return;
    if (ex_sel == row)
    {
        uint32_t id = ex_child_nth(&ex, ex.folder, (uint32_t)row);
        if (ex_is_folder(id))
        {
            ex_goto(&ex, id);
            ex_sel = -1;
            explorer_fill();
            frame_dirty = 1;
        }
        return;
    }
    ex_sel = row;
    explorer_fill();
    frame_dirty = 1;
}

/* ---- Trash (window id 3) --------------------------------------------- */
#define TRASH_WIN_ID 3u
#define TRASH_WIN_W (TR_CLIENT_W + 2u * (uint32_t)CHROME_BORDER)
#define TRASH_WIN_H (TR_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER)

_Static_assert(TRASH_WIN_W <= WM_MAX_W, "bin must fit a WM surface");
_Static_assert(TRASH_WIN_H <= WM_MAX_H, "bin must fit a WM surface");
_Static_assert(TRASH_WIN_H <= CHROME_WORK_H, "bin must fit the work area");

static int tr_sel = -1;

static void trash_fill(void)
{
    uint32_t sid = TRASH_WIN_ID;
    uint32_t r, n = ex_trash_count(&ex);
    char line[24];

    /* Same command band and header as File System: the two windows are one
     * application, so they must not use two different toolbars. */
    surf_fill_rect(sid, 0, 0, TR_CLIENT_W, EX_TOOLBAR_H, WIN98_FACE);
    surf_fill_rect(sid, 0, EX_TOOLBAR_H - 1u, TR_CLIENT_W, 1u, WIN98_SHADOW);
    surf_button(sid, tr_btn_x(TR_BTN_RESTORE), EX_BTN_Y, TR_BTN_W, EX_BTN_H, "Restore",
                tr_sel >= 0 && n > 0u);
    surf_button(sid, tr_btn_x(TR_BTN_EMPTY), EX_BTN_Y, TR_BTN_W, EX_BTN_H, "Empty", n > 0u);

    surf_fill_rect(sid, 0, EX_TOOLBAR_H, TR_CLIENT_W, EX_HEADER_H, WIN98_FACE);
    surf_bevel(sid, 0, EX_TOOLBAR_H, TR_CLIENT_W, EX_HEADER_H, 1);
    surf_text(sid, 24u, EX_TOOLBAR_H + 2u, "Name", WIN98_TEXT, WIN98_FACE);

    surf_fill_rect(sid, 0, TR_ROWS_Y, TR_CLIENT_W, TR_STATUS_Y - TR_ROWS_Y, WIN98_CLIENT_BG);
    for (r = 0; r < (uint32_t)TR_ROWS; r++) /* bound: 5 */
    {
        uint32_t id = ex_trash_at(&ex, r);
        uint32_t ry = TR_ROWS_Y + r * EX_ROW_H;
        int sel;
        if (id == (uint32_t)EX_NONE || r >= n)
            break;
        sel = ((int)r == tr_sel);
        if (sel)
            surf_fill_rect(sid, 0, ry, TR_CLIENT_W, EX_ROW_H, WIN98_SELECT);
        icon_blit(surf_base(sid), surf_stride(sid), 6u, ry + 2u, icon_bin_full, 1);
        surf_text(sid, 24u, ry + 2u, ex_name(id), sel ? WIN98_SELECT_FG : WIN98_TEXT,
                  sel ? WIN98_SELECT : WIN98_CLIENT_BG);
    }

    surf_fill_rect(sid, 0, TR_STATUS_Y, TR_CLIENT_W, 1u, WIN98_SHADOW);
    surf_fill_rect(sid, 0, TR_STATUS_Y + 1u, TR_CLIENT_W, EX_STATUS_H - 1u, WIN98_FACE);
    if (n == 0u)
        surf_text(sid, 6u, TR_STATUS_Y + 3u, "Trash is empty", WIN98_TEXT_DIS, WIN98_FACE);
    else
    {
        status_line(n, n == 1u ? "item" : "items", line, (uint32_t)sizeof(line));
        surf_text(sid, 6u, TR_STATUS_Y + 3u, line, WIN98_TEXT, WIN98_FACE);
    }
}

static void trash_click(uint32_t lx, uint32_t ly)
{
    int btn = tr_btn_at(lx, ly);
    int row;
    if (btn == TR_BTN_RESTORE && tr_sel >= 0)
    {
        if (ex_restore(&ex, (uint32_t)tr_sel) != (uint32_t)EX_NONE)
        {
            tr_sel = -1;
            trash_fill();
            explorer_fill();
            frame_dirty = 1;
        }
        return;
    }
    if (btn == TR_BTN_EMPTY)
    {
        ex_empty_trash(&ex);
        tr_sel = -1;
        trash_fill();
        explorer_fill();
        frame_dirty = 1;
        return;
    }
    row = tr_row_at(ly);
    if (row < 0 || (uint32_t)row >= ex_trash_count(&ex))
        return;
    tr_sel = row;
    trash_fill();
    frame_dirty = 1;
}

/* ---- keyboard navigation for the app windows --------------------------- *
 * Only a FOCUSED window (wm_focused) sees these, and only for the keys it
 * understands; everything else falls through to the console, so the prompt
 * stays usable while a window holds focus. Left/Right are aliases for Up/Down
 * because both lists are a single column - the same gesture the eye expects
 * from a vertical list. Selection arithmetic is ex_nav_step (host-tested);
 * these two functions only bind actions to effects. */
static int explorer_key(uint16_t code)
{
    uint32_t count = ex_child_count(&ex, ex.folder);
    switch (code)
    {
    case KEY_UP:
    case KEY_LEFT:
    case KEY_DOWN:
    case KEY_RIGHT:
    {
        uint32_t action = (code == KEY_UP || code == KEY_LEFT) ? EX_NAV_UP : EX_NAV_DOWN;
        int sel = ex_nav_step(ex_sel, count, action);
        if (sel != ex_sel)
        {
            ex_sel = sel;
            explorer_fill();
            frame_dirty = 1;
        }
        return 1;
    }
    case KEY_ENTER:
    {
        uint32_t id = ex_sel_id();
        if (id == (uint32_t)EX_NONE)
            return 1;
        if (ex_is_folder(id))
        {
            ex_goto(&ex, id);
            ex_sel = -1;
            explorer_fill();
            frame_dirty = 1;
        }
        return 1;
    }
    case KEY_BACKSPACE:
        if (ex_can_up(&ex))
        {
            ex_up(&ex);
            ex_sel = -1;
            explorer_fill();
            frame_dirty = 1;
        }
        return 1;
    case KEY_DELETE:
        if (ex_deletable(ex_sel_id()) && ex_delete(&ex, ex_sel_id()))
        {
            ex_sel = -1;
            explorer_fill();
            trash_fill();
            frame_dirty = 1;
        }
        return 1;
    default:
        return 0;
    }
}

static int trash_key(uint16_t code)
{
    uint32_t n = ex_trash_count(&ex);
    switch (code)
    {
    case KEY_UP:
    case KEY_LEFT:
    case KEY_DOWN:
    case KEY_RIGHT:
        tr_sel = ex_nav_step(tr_sel, n, (code == KEY_UP || code == KEY_LEFT) ? EX_NAV_UP : EX_NAV_DOWN);
        break;
    case KEY_ENTER:
        if (tr_sel >= 0 && (uint32_t)tr_sel < n)
        {
            (void)ex_restore(&ex, (uint32_t)tr_sel);
            tr_sel = -1;
        }
        break;
    default:
        return 0;
    }
    trash_fill();
    explorer_fill();
    frame_dirty = 1;
    return 1;
}

/* ---- Text Editor (window id 1) ---------------------------------------- *
 * A server-hosted Notepad. editor.h owns the page and the caret; this window
 * paints it and turns keys into model calls, so the editing rules are the
 * host-tested ones and the painter cannot disagree with them.
 *
 * SAVE is the one way out of the page, and it goes through the shell like
 * every other privileged action on this desktop: the document is serialised
 * to hex and TYPED at the prompt as `write [-a] -x /note.txt <bytes>`, one
 * command per event-loop wake. That keeps the shell the only thread that
 * touches its VFS node table (no IPC write into another compartment's
 * memory), and the file it produces is a real VFS file - `cat /note.txt`
 * shows it, `sync` commits it to the sealed disk. A ^C is sent first so a
 * half-typed prompt line cannot swallow the first command.
 */
#define EDITOR_WIN_ID 1u
#define EDITOR_WIN_X 64u
#define EDITOR_WIN_Y 88u
#define EDITOR_WIN_W (ED_CLIENT_W + 2 * (int)CHROME_BORDER)
#define EDITOR_WIN_H (ED_CLIENT_H + CHROME_H + CHROME_BORDER)
#define ED_PATH "/note.txt"
#define ED_SAVE_CHUNK 40u /* document bytes per write command */
#define ED_CMD_MAX 128u

/* The page is a grid: the caret and the click hit test both use
 * ED_CELL_W/ED_CELL_H, so the glyph cell must be exactly that size or the
 * caret lands between characters again (the proportional-run bug). */
_Static_assert(ED_CELL_W == FONT_W && ED_CELL_H == FONT_H,
               "editor cell must equal the font cell");
_Static_assert(ED_PAD_X + ED_COLS * ED_CELL_W + (int)ED_PAD_X <= ED_CLIENT_W,
               "editor page must fit its client width");
_Static_assert((uint32_t)EDITOR_WIN_W <= WM_MAX_W, "editor must fit a WM surface");
_Static_assert((uint32_t)EDITOR_WIN_H <= WM_MAX_H, "editor must fit a WM surface");
_Static_assert((uint32_t)EDITOR_WIN_H <= CHROME_WORK_H, "editor must fit the work area");

/* Declared here because this window predates its definition further down:
 * win_title is the caption writer, a file-scope function of this TU.
 * (kbd_mods is declared above the Calculator section.) */
static void win_title(uint32_t id, const char *s);

static ed_t ed;
static int ed_ready;
/* Save pump: -1 idle, 0 = cancel the prompt line, 1 = typing. The command
 * being typed lives here because it goes out a few keys per wake (see
 * editor_save_step): the console's input queue is shallow, so a whole line
 * in one burst is dropped. */
#define ED_SAVE_PACE 8u /* keystrokes per wake */
static int ed_save_state = -1;
static uint32_t ed_save_off;
static char ed_cmd[ED_CMD_MAX];
static uint32_t ed_cmd_len, ed_cmd_pos;

static const char ed_hexdig[16] = {'0', '1', '2', '3', '4', '5', '6', '7',
                                   '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};

/* Title carries the unsaved marker, the way Notepad's caption does. Kept
 * inside 12 bytes: win_title() writes whole 4-byte words and stops before
 * WM_TITLE_MAX, so a longer caption would lose its tail. */
static void editor_title(void)
{
    win_title(EDITOR_WIN_ID, ed.dirty ? "Editor *" : "Editor");
}

static void editor_fill(void)
{
    uint32_t sid = EDITOR_WIN_ID;
    uint32_t r;
    char buf[24];
    uint32_t k;

    if (!ed_ready)
    {
        ed_init(&ed);
        ed_ready = 1;
    }

    /* Toolbar: the 98 command band with one raised Save button. */
    surf_fill_rect(sid, 0, 0, (uint32_t)ED_CLIENT_W, (uint32_t)ED_TOOLBAR_H, WIN98_FACE);
    surf_fill_rect(sid, 0, (uint32_t)ED_TOOLBAR_H - 1u, (uint32_t)ED_CLIENT_W, 1u, WIN98_SHADOW);
    surf_button(sid, ED_SAVE_X, ED_SAVE_Y, ED_SAVE_W, ED_SAVE_H, "Save", 1);

    /* Page: white, one row per document line, then the caret bar. */
    surf_fill_rect(sid, 0, (uint32_t)ED_TOOLBAR_H, (uint32_t)ED_CLIENT_W,
                   (uint32_t)ED_CLIENT_H - (uint32_t)ED_TOOLBAR_H - (uint32_t)ED_STATUS_H,
                   WIN98_CLIENT_BG);
    for (r = 0; r < (uint32_t)ED_ROWS; r++) /* bound: ED_ROWS */
    {
        if (r >= (uint32_t)ed.used)
            break;
        /* Fixed cells, not surf_text: the caret below is positioned at
         * ED_PAD_X + col*ED_CELL_W, so the glyphs have to sit on that same
         * grid (a proportional run would leave the caret between columns). */
        surf_text_grid(sid, ED_PAD_X, (uint32_t)ED_TOOLBAR_H + ED_PAD_Y + r * (uint32_t)ED_CELL_H,
                       ed.line[r], (uint32_t)ED_COLS, WIN98_TEXT);
    }
    /* Caret: a full-cell bar on the column boundary, at the cell the next
     * character will occupy. */
    surf_fill_rect(sid, ED_PAD_X + (uint32_t)ed.col * (uint32_t)ED_CELL_W,
                   (uint32_t)ED_TOOLBAR_H + ED_PAD_Y + (uint32_t)ed.row * (uint32_t)ED_CELL_H, 2u,
                   (uint32_t)ED_CELL_H, WIN98_TEXT);

    /* Status bar: caret position on the left, page size on the right. */
    surf_fill_rect(sid, 0, (uint32_t)ED_CLIENT_H - (uint32_t)ED_STATUS_H, (uint32_t)ED_CLIENT_W,
                   (uint32_t)ED_STATUS_H, WIN98_FACE);
    surf_fill_rect(sid, 0, (uint32_t)ED_CLIENT_H - (uint32_t)ED_STATUS_H, (uint32_t)ED_CLIENT_W, 1u,
                   WIN98_SHADOW);
    k = 0;
    buf[k++] = 'L';
    buf[k++] = 'n';
    buf[k++] = ' ';
    k += ui_num_str((uint32_t)ed.row + 1u, buf + k);
    buf[k++] = ',';
    buf[k++] = ' ';
    buf[k++] = 'C';
    buf[k++] = 'o';
    buf[k++] = 'l';
    buf[k++] = ' ';
    k += ui_num_str((uint32_t)ed.col + 1u, buf + k);
    buf[k] = '\0';
    surf_text(sid, ED_PAD_X, (uint32_t)ED_CLIENT_H - (uint32_t)ED_STATUS_H + 1u, buf, WIN98_TEXT,
              WIN98_FACE);
    k = ui_num_str(ed_bytes(&ed), buf);
    {
        static const char noun[] = " bytes";
        uint32_t i = 0;
        while (noun[i] != '\0' && k + 1u < (uint32_t)sizeof(buf)) /* bound: 6 */
            buf[k++] = noun[i++];
        buf[k] = '\0';
    }
    surf_text(sid, (uint32_t)ED_CLIENT_W - 6u - ui_text_w(buf),
              (uint32_t)ED_CLIENT_H - (uint32_t)ED_STATUS_H + 1u, buf, WIN98_TEXT, WIN98_FACE);
}

/* Repaint the page and keep the caption's dirty marker in step. */
static void editor_repaint(void)
{
    editor_fill();
    editor_title();
    frame_dirty = 1;
}

/* Start a save: the pump in the event loop does the typing, one command per
 * wake, so a page never becomes one long burst of injected keystrokes. */
static void editor_save_begin(void)
{
    ed_save_state = 0;
    ed_save_off = 0;
    frame_dirty = 1;
    /* Per-action trace: the save path types into the shell, so this is one
     * line per save - debug level, never the boot log. */
    u_log_dbg("GUI: editor save\n");
}

/* One step of the save pump, called once per event-loop wake while a save is
 * in flight. Returns 1 when it did something (so the caller can present).
 *
 * Three phases, one small piece per call:
 *   1. emit up to ED_SAVE_PACE keystrokes of the pending command;
 *   2. once it is fully typed, press Enter - the shell then runs it and its
 *      echo is what wakes us for the next command;
 *   3. build the next chunk (first command truncates, the rest append).
 * A whole command in one burst overflows the console queue and is dropped,
 * which is why the pump is paced instead of sent in a loop. */
static int editor_save_step(void)
{
    uint32_t i, total, n = 0, c = 0;
    const char *pre;

    if (ed_save_state < 0)
        return 0;
    /* Every send is checked: ASEND reports OVERFLOW instead of blocking, and
     * a key the console never queued must be retried, not skipped - a
     * half-delivered command would be run by the shell as a broken one. */
    if (ed_save_state == 0)
    {
        /* ^C: drop any half-typed prompt line before the first command. */
        if (gui_send_key_event(0, 3u, 0u, 1u) < 0)
            return 1;
        ed_save_state = 1;
        ed_save_off = 0u;
        ed_cmd_len = 0u;
        ed_cmd_pos = 0u;
        return 1;
    }

    if (ed_cmd_pos < ed_cmd_len)
    {
        for (i = 0; i < ED_SAVE_PACE && ed_cmd_pos < ed_cmd_len; i++) /* bound: 8 */
        {
            if (gui_send_key_event(0, (uint32_t)(uint8_t)ed_cmd[ed_cmd_pos], 0u, 1u) < 0)
                return 1; /* queue full: this key goes out on the next wake */
            ed_cmd_pos++;
        }
        return 1;
    }
    if (ed_cmd_len != 0u)
    {
        if (gui_send_key_event(0, (uint32_t)'\n', 0u, 1u) < 0)
            return 1;
        ed_cmd_len = 0u;
        ed_cmd_pos = 0u;
        if (ed_save_off >= ed_bytes(&ed))
        {
            ed.dirty = 0;
            ed_save_state = -1;
            editor_repaint();
            static int saved_announced;
            u_log_once(&saved_announced, "GUI: editor saved\n");
        }
        return 1;
    }

    total = ed_bytes(&ed);
    /* An empty page still sends the truncating command, so Save on a cleared
     * page empties the file instead of leaving the old contents behind. */
    pre = ed_save_off == 0u ? "write -x " ED_PATH " " : "write -a -x " ED_PATH " ";
    while (pre[c] != '\0' && c + 1u < ED_CMD_MAX) /* bound: 24 */
    {
        ed_cmd[c] = pre[c];
        c++;
    }
    while (n < ED_SAVE_CHUNK && ed_save_off < total && c + 2u < ED_CMD_MAX) /* bound: 40 */
    {
        int b = ed_byte(&ed, ed_save_off, NULL);
        ed_save_off++;
        ed_cmd[c++] = ed_hexdig[(b >> 4) & 0xF];
        ed_cmd[c++] = ed_hexdig[b & 0xF];
        n++;
    }
    ed_cmd[c] = '\0';
    ed_cmd_len = c;
    ed_cmd_pos = 0u;
    return 1;
}

/* A press inside the editor's client area: the Save button, or a caret
 * placement on the page (the same geometry the painter used). */
static void editor_click(uint32_t lx, uint32_t ly)
{
    uint32_t row, col;
    if (ed_save_hit(lx, ly))
    {
        editor_save_begin();
        return;
    }
    if (ed_page_hit(lx, ly, &row, &col))
    {
        ed_place(&ed, row, col);
        editor_repaint();
    }
}

/* One key press while the editor holds focus. 1 when consumed, so an
 * unhandled key still reaches the console below. */
static int editor_key(uint16_t code)
{
    char ch;
    uint32_t i;

    if (kbd_mods.ctrl)
    {
        if (code == KEY_S)
        {
            editor_save_begin();
            return 1;
        }
        return 0; /* other Ctrl chords belong to the console */
    }
    switch (code)
    {
    case KEY_BACKSPACE:
        ed_backspace(&ed);
        break;
    case KEY_DELETE:
        ed_delete(&ed);
        break;
    case KEY_ENTER:
    case 96u: /* keypad Enter */
        ed_newline(&ed);
        break;
    case KEY_UP:
        ed_up(&ed);
        break;
    case KEY_DOWN:
        ed_down(&ed);
        break;
    case KEY_LEFT:
        ed_left(&ed);
        break;
    case KEY_RIGHT:
        ed_right(&ed);
        break;
    case KEY_HOME:
        ed_home(&ed);
        break;
    case KEY_END:
        ed_end(&ed);
        break;
    case KEY_TAB:
        for (i = 0; i < 4u; i++) /* bound: 4 */
            ed_insert(&ed, ' ');
        break;
    default:
        ch = keycode_to_ascii(code, &kbd_mods);
        if (ch < ' ' || ch >= 0x7F)
            return 0;
        ed_insert(&ed, ch);
        break;
    }
    editor_repaint();
    return 1;
}

/* Route one key press to the focused server-hosted window. 1 when consumed. */
#define BROWSER_WIN_ID 8u
static int browser_key(uint16_t code); /* Browser section below */
/* The Browser paints a busy frame and flips it BEFORE it enters the
 * synchronous tunnel, so it needs the compositor entry point early. */
static void gui_present(void);
static int desktop_window_key(int id, uint16_t code)
{
    if (id == (int)EXPLORER_WIN_ID)
        return explorer_key(code);
    if (id == (int)TRASH_WIN_ID)
        return trash_key(code);
    if (id == (int)EDITOR_WIN_ID)
        return editor_key(code);
    if (id == (int)CALC_WIN_ID)
        return calc_keypress(code);
    if (id == (int)MINES_WIN_ID)
        return mines_keypress(code);
    if (id == (int)PAINT_WIN_ID)
        return paint_keypress(code);
    if (id == (int)SOL_WIN_ID)
        return sol_keypress(code);
    if (id == (int)CHARMAP_WIN_ID)
        return charmap_key(code);
    if (id == (int)BROWSER_WIN_ID)
        return browser_key(code);
    return 0;
}

/* ---- Browser window (id 8) -------------------------------------------- *
 * 400x300 client: a 28px command band (Back/Home/Reload/Go and the address
 * field), a 15-row text page, and a 22px status strip that reports the
 * tunnel instead of decorating it. The page is painted from the model's
 * line table, so scrolling is an index change and a repaint, never a copy. */
#define BR_CLIENT_W 400u
#define BR_CLIENT_H 300u
#define BROWSER_WIN_X 74u
#define BROWSER_WIN_Y 36u
#define BROWSER_WIN_W (BR_CLIENT_W + 2u * (uint32_t)CHROME_BORDER)
#define BROWSER_WIN_H (BR_CLIENT_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER)
#define BR_TOOLBAR_H 28u
#define BR_STATUS_Y 278u
#define BR_STATUS_H 22u
#define BR_TEXT_X 6u
#define BR_TEXT_Y 32u

_Static_assert(BROWSER_WIN_W <= WM_MAX_W, "browser must fit a WM surface");
_Static_assert(BROWSER_WIN_H <= WM_MAX_H, "browser must fit a WM surface");
_Static_assert(BROWSER_WIN_H <= CHROME_WORK_H, "browser must fit the work area");
_Static_assert(BR_TEXT_Y + BR_ROWS * 16u <= BR_STATUS_Y, "browser rows fit the page");

static int br_ready;
/* Last URL that produced a page, distinct from the address box while the
 * user is editing. History stores this, not a half-typed address. */
static char br_current[BR_MAX_URL + 1];
/* The address box has no caret, so it needs one explicit rule instead: while
 * this is set the box shows a URL the user did not type (the page just
 * loaded, or the box was clicked) and is PAINTED as selected. The next
 * printable key or Backspace replaces the whole address, which is the
 * behaviour a selected field has everywhere else and saves the user from
 * backspacing "http://10.0.2.2:8088/" before typing a real site. */
static int br_addr_sel;

static uint32_t br_str_put(char *dst, uint32_t cap, const char *src)
{
    uint32_t n = 0;
    while (src && src[n] != '\0' && n + 1u < cap) /* bound: cap */
    {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
    return n;
}

static void br_status_text(char *buf, uint32_t cap)
{
    uint32_t n;
    if (br.status == 1u)
    {
        br_str_put(buf, cap, "Tunnel: fetching...");
        return;
    }
    if (br.status == 2u)
    {
        n = br_str_put(buf, cap, "Tunnel ok: ");
        if (n + 8u < cap)
        {
            n += ui_num_str((uint32_t)br.status_code, buf + n);
            buf[n] = '\0';
            n += br_str_put(buf + n, cap - n, " bytes");
        }
        return;
    }
    if (br.status == 3u)
    {
        n = br_str_put(buf, cap, "Tunnel error");
        if (br.status_code != 0u && n + 12u < cap)
        {
            n += br_str_put(buf + n, cap - n, " (stage ");
            n += ui_num_str((uint32_t)br.status_code, buf + n);
            buf[n] = '\0';
            if (br.err_rc != 0u)
            {
                n += br_str_put(buf + n, cap - n, ": ");
                n += br_str_put(buf + n, cap - n, br_err_reason(br.err_rc));
                buf[n] = '\0';
            }
            n += br_str_put(buf + n, cap - n, ")");
        }
        else if (br.status_code == 0u)
            (void)br_str_put(buf, cap, "Error page from the proxy");
        return;
    }
    (void)br_str_put(buf, cap, "Tunnel: 10.0.2.2:8088");
}

static void browser_fill(void)
{
    uint32_t sid = BROWSER_WIN_ID;
    uint32_t r;
    char status[64];
    char ind[16];

    if (!br_ready)
    {
        br_init(&br); /* a window that existed before this code path */
        br_ready = 1;
    }
    surf_fill_rect(sid, 0, 0, BR_CLIENT_W, BR_CLIENT_H, WIN98_FACE);
    surf_fill_rect(sid, 0, 0, BR_CLIENT_W, BR_TOOLBAR_H, WIN98_FACE);
    surf_fill_rect(sid, 0, BR_TOOLBAR_H - 1u, BR_CLIENT_W, 1u, WIN98_SHADOW);

    surf_button(sid, 4u, 3u, 34u, 21u, "Back", br.hist_n > 0u);
    surf_button(sid, 40u, 3u, 38u, 21u, "Home", 1);
    surf_button(sid, 80u, 3u, 40u, 21u, "Reload", br.url_len > 0u);
    surf_button(sid, 122u, 3u, 26u, 21u, "Go", br.url_len > 0u);

    /* Address field: sunken white box, tail of the URL when it is longer
     * than the field so the caret end (the edit point) is always visible.
     * A URL the user has not typed yet is shown selected, because the next
     * keystroke replaces it. */
    {
        const char *show = br.url;
        if (br.url_len > 28u)
            show = br.url + br.url_len - 28u;
        surf_fill_rect(sid, 150u, 3u, 246u, 21u, WIN98_CLIENT_BG);
        surf_bevel(sid, 150u, 3u, 246u, 21u, 0);
        if (br_addr_sel && br.url_len > 0u)
        {
            surf_fill_rect(sid, 152u, 5u, 242u, 16u, WIN98_SELECT);
            surf_text(sid, 154u, 5u, show, WIN98_SELECT_FG, WIN98_SELECT);
        }
        else
            surf_text(sid, 154u, 5u, show, WIN98_TEXT, WIN98_CLIENT_BG);
    }

    /* The page: white paper, one fixed 8x16 cell per character. */
    surf_fill_rect(sid, 0, BR_TOOLBAR_H, BR_CLIENT_W, BR_STATUS_Y - BR_TOOLBAR_H,
                   WIN98_CLIENT_BG);
    for (r = 0; r < (uint32_t)BR_ROWS; r++) /* bound: BR_ROWS */
    {
        const char *ln = br_line(&br, (uint16_t)r);
        if (!ln)
            break;
        surf_text_grid(sid, BR_TEXT_X, BR_TEXT_Y + r * 16u, ln,
                       br_line_len(&br, (uint16_t)r), WIN98_TEXT);
    }

    /* Status strip: the tunnel state on the left, scroll position right. */
    surf_fill_rect(sid, 0, BR_STATUS_Y, BR_CLIENT_W, BR_STATUS_H, WIN98_FACE);
    surf_fill_rect(sid, 0, BR_STATUS_Y, BR_CLIENT_W, 1u, WIN98_SHADOW);
    br_status_text(status, sizeof(status));
    surf_text(sid, 6u, BR_STATUS_Y + 3u, status, WIN98_TEXT, WIN98_FACE);
    {
        uint32_t n = ui_num_str((uint32_t)br.scroll + 1u, ind);
        if (n + 1u < sizeof(ind))
        {
            ind[n++] = '/';
            n += ui_num_str((uint32_t)br.nlines, ind + n);
            ind[n] = '\0';
        }
        surf_text(sid, 360u, BR_STATUS_Y + 3u, ind, WIN98_TEXT_DIS, WIN98_FACE);
    }
}

static void browser_loaded(void)
{
    if (br.status != 1u && !(br.status == 3u && br.status_code != 0u))
        br_copy_url(br.url, br_current, sizeof(br_current));
    /* Whatever the outcome, the box now holds an address the user did not
     * just type, so it is selected again: the next keystroke starts a new
     * address instead of appending to the last one. */
    br_addr_sel = 1;
}

static void browser_fetch(void)
{
    /* The tunnel is a synchronous round trip: the display server blocks
     * inside br_tunnel_fetch() until the proxy answers or the receive
     * timeout expires, so the desktop cannot repaint while it runs. Painting
     * the busy status and PRESENTING it before the call is the difference
     * between a frozen window and a window that says what it is doing. */
    br.status = 1;
    br.status_code = 0;
    browser_fill();
    frame_dirty = 1;
    gui_present();
    (void)br_tunnel_fetch(&br_net, &br);
    browser_loaded();
    browser_fill();
    frame_dirty = 1;
}

static void browser_go(void)
{
    if (br_current[0] != '\0')
        br_hist_push(&br, br_current);
    br_url_set(&br, br.url);
    browser_fetch();
}

static void browser_home(void)
{
    if (br_current[0] != '\0')
        br_hist_push(&br, br_current);
    br_url_set(&br, BR_HOME_URL);
    browser_fetch();
}

static void browser_back(void)
{
    if (br_back(&br))
        browser_fetch();
}

static void browser_reload(void)
{
    browser_fetch();
}

static void browser_click(uint32_t lx, uint32_t ly)
{
    if (ly >= 3u && ly < 24u)
    {
        if (lx >= 4u && lx < 38u)
        {
            browser_back();
            return;
        }
        if (lx >= 40u && lx < 78u)
        {
            browser_home();
            return;
        }
        if (lx >= 80u && lx < 120u)
        {
            browser_reload();
            return;
        }
        if (lx >= 122u && lx < 148u)
        {
            browser_go();
            return;
        }
    }
    /* A press in the address field selects it, so the next key replaces the
     * URL instead of appending to it. The field is the only editable control
     * in the client, and it spans the band right of the Go button. */
    if (ly >= 3u && ly < 24u && lx >= 150u && lx < 396u)
    {
        br_addr_sel = 1;
        browser_fill();
        frame_dirty = 1;
        return;
    }
    frame_dirty = 1;
}

static int browser_key(uint16_t code)
{
    char ch;
    if (code == KEY_ENTER || code == 96u)
    {
        browser_go();
        return 1;
    }
    if (code == KEY_BACKSPACE)
    {
        /* Backspace on the selected field clears the whole address, the way
         * a selected text box does; otherwise it deletes one character. */
        if (br_addr_sel)
        {
            br_url_clear(&br);
            br_addr_sel = 0;
            browser_fill();
            frame_dirty = 1;
            return 1;
        }
        if (br_url_backspace(&br))
        {
            browser_fill();
            frame_dirty = 1;
        }
        return 1;
    }
    if (code == KEY_UP)
    {
        br_scroll_by(&br, -1);
        browser_fill();
        frame_dirty = 1;
        return 1;
    }
    if (code == KEY_DOWN)
    {
        br_scroll_by(&br, 1);
        browser_fill();
        frame_dirty = 1;
        return 1;
    }
    if (code == KEY_PAGEUP)
    {
        br_scroll_by(&br, -(int)BR_ROWS + 1);
        browser_fill();
        frame_dirty = 1;
        return 1;
    }
    if (code == KEY_PAGEDOWN)
    {
        br_scroll_by(&br, (int)BR_ROWS - 1);
        browser_fill();
        frame_dirty = 1;
        return 1;
    }
    if (code == KEY_HOME)
    {
        br_scroll_by(&br, -(int)br.nlines);
        browser_fill();
        frame_dirty = 1;
        return 1;
    }
    if (code == KEY_END)
    {
        br_scroll_by(&br, (int)br.nlines);
        browser_fill();
        frame_dirty = 1;
        return 1;
    }
    ch = keycode_to_ascii(code, &kbd_mods);
    if (ch >= ' ' && ch < 0x7F)
    {
        /* First keystroke on a selected address replaces it. */
        if (br_addr_sel)
        {
            br_url_clear(&br);
            br_addr_sel = 0;
        }
        if (br_url_insert(&br, ch))
        {
            browser_fill();
            frame_dirty = 1;
        }
        return 1;
    }
    return 0;
}

/* ---- opening windows ---------------------------------------------------
 * A server window is a WM slot this process creates and paints itself. Open
 * raises an existing window (restoring it when minimized); Close destroys it,
 * which is why every open path tolerates a missing window. */
static void win_title(uint32_t id, const char *s)
{
    uint32_t off = 0;
    while (s[off] != '\0' && off + 4u < (uint32_t)WM_TITLE_MAX)
    {
        uint32_t k, word = 0;
        for (k = 0; k < 4u; k++) /* bound: 4 */
            word |= (uint32_t)(uint8_t)s[off + k] << (8u * k);
        wm_set_title(id, off, word);
        off += 4u;
    }
}

static void desktop_open_panel(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                               const char *title, void (*fill)(void))
{
    wm_info_t wi;
    if (wm_get(id, &wi) == 0)
    {
        if (wm_minimized(id))
            wm_restore(id);
        else
            wm_raise(id);
        (void)wm_set_focus((int)id); /* opening it also gives it the keyboard */
        frame_dirty = 1;
        return;
    }
    /* Hosted panel: same allocator rule as an app window — no surface,
     * no window. The no-menu client is the largest this rect can grow,
     * so the allocation stays valid if a menu band appears later. */
    if (surf_acquire(id, wm_client_w(w), wm_client_h(h)) != 0)
        return;
    if (wm_create(id, x, y, w, h) != 0)
    {
        surf_pool_free(&surf_pool, id);
        return;
    }
    win_title(id, title);
    fill();
    wm_raise(id);
    (void)wm_set_focus((int)id);
    frame_dirty = 1;
}

/* File System and Trash are one app (apps/files): one compartment, one
 * model, two windows. The desktop asks for a role; the app creates that
 * window or raises it. The hosted panels stay as the fallback for an image
 * built without build/files.elf, the same rule as every other app. */
static void desktop_open_files(uint32_t role)
{
    app_slot_t *s = &app_slots[APP_FILES];
    if (app_launch(s) == 0)
    {
        gui_send_event((unsigned long)s->tid, GUI_EV_OPEN, role, 0u, 0u);
        return;
    }
    if (role == EX_ROLE_TRASH)
        desktop_open_panel(TRASH_WIN_ID, TR_WIN_X, TR_WIN_Y, TRASH_WIN_W, TRASH_WIN_H, "Trash",
                           trash_fill);
    else
        desktop_open_panel(EXPLORER_WIN_ID, EX_WIN_X, EX_WIN_Y, EXPLORER_WIN_W, EXPLORER_WIN_H,
                           "File System", explorer_fill);
}

static void desktop_open_explorer(void)
{
    desktop_open_files(EX_ROLE_FILES);
}

static void desktop_open_trash(void)
{
    desktop_open_files(EX_ROLE_TRASH);
}

/* Calculator is a standalone app ELF. The hosted panel stays as a fallback
 * for an image that lacks the app (a build without build/calc.elf): a
 * missing optional slot fails SPAWN, and the desktop still opens the window
 * it used to. Once every image ships the ELF the fallback can go. */
static void desktop_open_calc(void)
{
    if (app_launch(&app_slots[APP_CALC]) == 0)
        return;
    desktop_open_panel(CALC_WIN_ID, CALC_WIN_X, CALC_WIN_Y, (uint32_t)CALC_WIN_W,
                       (uint32_t)CALC_WIN_H, "Calculator", calc_fill);
}

static void desktop_open_mines(void)
{
    /* Standalone app (apps/mines); the hosted panel is the fallback for an
     * image built without build/mines.elf, same as the Calculator. */
    if (app_launch(&app_slots[APP_MINES]) == 0)
        return;
    desktop_open_panel(MINES_WIN_ID, MINES_WIN_X, MINES_WIN_Y, (uint32_t)MINES_WIN_W,
                       (uint32_t)MINES_WIN_H, "Minesweeper", mines_fill);
}

/* Paint starts with a blank sheet and the pencil; a reopened window keeps
 * whatever the user drew, because the canvas IS the surface. */
static void desktop_open_paint(void)
{
    wm_info_t wi;
    int fresh;
    /* Standalone app (apps/paint); the hosted panel is the fallback for an
     * image built without build/paint.elf, same as the other apps. */
    if (app_launch(&app_slots[APP_PAINT]) == 0)
        return;
    fresh = wm_get(PAINT_WIN_ID, &wi) != 0;
    if (fresh)
        pa_init(&pa_state);
    desktop_open_panel(PAINT_WIN_ID, PAINT_WIN_X, PAINT_WIN_Y, (uint32_t)PAINT_WIN_W,
                       (uint32_t)PAINT_WIN_H, "Paint", paint_fill);
}

/* Solitaire deals on its first open (the zero-initialised model has no cards
 * and no selection) and keeps the game in progress afterwards. */
static void desktop_open_solitaire(void)
{
    wm_info_t wi;
    int fresh;
    /* Standalone app (apps/solitaire); the hosted panel is the fallback for
     * an image built without build/solitaire.elf, same as the others. */
    if (app_launch(&app_slots[APP_SOL]) == 0)
        return;
    fresh = wm_get(SOL_WIN_ID, &wi) != 0;
    if (fresh)
    {
        sol_seed = 0x51ED5EEDu;
        sol_deal(&sol_state, sol_seed);
    }
    desktop_open_panel(SOL_WIN_ID, SOL_WIN_X, SOL_WIN_Y, (uint32_t)SOL_WIN_W,
                       (uint32_t)SOL_WIN_H, "Solitaire", sol_fill);
}

/* Character Map starts on the first glyph with an empty copy string. */
static void desktop_open_charmap(void)
{
    wm_info_t wi;
    int fresh;
    /* Standalone app (apps/charmap); the hosted panel is the fallback for
     * an image built without build/charmap.elf, same as the other apps. */
    if (app_launch(&app_slots[APP_CHARMAP]) == 0)
        return;
    fresh = wm_get(CHARMAP_WIN_ID, &wi) != 0;
    if (fresh)
        cm_init(&cm_state);
    /* The caption is capped at WM_TITLE_MAX (16 bytes), so the 98 name is
     * shortened rather than truncated mid-word; the window's own header
     * already says what font this is. */
    desktop_open_panel(CHARMAP_WIN_ID, CHARMAP_WIN_X, CHARMAP_WIN_Y, (uint32_t)CHARMAP_WIN_W,
                       (uint32_t)CHARMAP_WIN_H, "Char Map", cm_fill);
}

/* The Browser opens on its start page and never resets a live session: an
 * open preferably restores/raises the window so a half-read tunnel page and
 * its history survive a trip to the Start menu. A FRESH open fetches the
 * proxy's home page immediately: an empty page waiting for Enter is not a
 * browser, and if the host proxy is not running the user needs to see that
 * on the page (and how to fix it) rather than after guessing to press Enter.
 * The window is created and painted first, so the busy frame is visible
 * while the tunnel blocks. */
static void desktop_open_browser(void)
{
    wm_info_t wi;
    int fresh;
    /* Standalone app (apps/browser). It creates its own window, fetches the
     * home page on the first frame and does the tunnel round trip in its own
     * compartment, so a slow host fetch no longer freezes the desktop. The
     * hosted panel below remains the fallback for an image without
     * build/browser.elf, same rule as every other app. */
    if (app_launch(&app_slots[APP_BROWSER]) == 0)
        return;
    fresh = wm_get(BROWSER_WIN_ID, &wi) != 0;
    if (fresh)
    {
        br_init(&br);
        br_ready = 1;
        br_addr_sel = 1;
    }
    desktop_open_panel(BROWSER_WIN_ID, BROWSER_WIN_X, BROWSER_WIN_Y, BROWSER_WIN_W,
                       BROWSER_WIN_H, "Browser", browser_fill);
    /* Only fetch when the window really exists: a failed create paints into
     * no surface, and a synchronous tunnel would freeze the desktop for
     * nothing. */
    if (fresh && wm_get(BROWSER_WIN_ID, &wi) == 0)
        browser_home();
}

/* Opening the editor restores it when minimized (desktop_open_panel does
 * that) and re-titles it, because the caption carries the unsaved marker. */
static void desktop_open_editor(void)
{
    /* Standalone app (apps/editor); the hosted panel is the fallback for an
     * image built without build/editor.elf, same as Calculator and Mines. */
    if (app_launch(&app_slots[APP_EDITOR]) == 0)
        return;
    desktop_open_panel(EDITOR_WIN_ID, EDITOR_WIN_X, EDITOR_WIN_Y, (uint32_t)EDITOR_WIN_W,
                       (uint32_t)EDITOR_WIN_H, "Editor", editor_fill);
    editor_title();
}

/* Desktop machine-lifecycle request.
 *
 * V2_POWER is init-only by design (kernel/power.h): a display server is an
 * unprivileged compartment and must not be able to halt the machine, so this
 * does NOT widen that rule. It does what a user would instead - it TYPES the
 * command at the shell prompt, through the same console key path the
 * keyboard and the serial line use. The shell (V2_T_INIT) is then the thread
 * that issues the SBI SRST, exactly as it does for a typed `reboot`. */
static void desktop_power_request(const char *cmd)
{
    uint32_t i;
    /* Bound is the Run dialog's field (the largest string this path can
     * receive); the shell owns the real line limit. */
    for (i = 0; cmd[i] != '\0' && i < (uint32_t)CHROME_RUN_TEXT_MAX; i++) /* bound: 38 */
        gui_send_key_event(0, (uint32_t)(uint8_t)cmd[i], 0u, 1u);
    gui_send_key_event(0, (uint32_t)'\n', 0u, 1u);
}

/* ---- PCI Bochs display bind (D5) -------------------------------------- *
 * The kernel only maps three fixed U-mode windows: this function's one
 * config page (GUI_ECAM_UVA), the VBE register page (GUI_VBE_UVA) and the
 * LFB window (GUI_LFB_UVA). All PCI policy lives here: verify the bochs ID,
 * size and validate BAR0 (LFB) and BAR2 (VBE), assign the physical bases the
 * kernel mapped, enable MEM + bus master, then program 800x600x32 and read
 * the registers back. Any failure prints one negative marker and returns 0;
 * gui_main parks, so no desktop marker can claim a display that is not
 * actually programmed. */
static int gui_bind_fail(void)
{
    u_puts("GUI: display bind failed\n");
    return 0;
}

/* The VBE register file, published so present() can flip frames. Set by
 * gui_bind_display before the first paint; NULL would fault, so binding is a
 * precondition of painting. */
static volatile uint16_t *vbe_regs;
/* The frame the NEXT present composes into (0 = front VRAM leaf, 1 = the
 * back megapage). After a flip it names the buffer that is off screen. */
static uint32_t frame_back;

static volatile uint32_t *frame_ptr(uint32_t which)
{
    return (volatile uint32_t *)(which ? GUI_LFB2_FRAME_UVA : GUI_LFB_UVA);
}

static int gui_bind_display(void)
{
    volatile uint32_t *cfg = (volatile uint32_t *)GUI_ECAM_UVA;
    volatile uint16_t *vbe = (volatile uint16_t *)(GUI_VBE_UVA + PCI_VBE_BAR_OFFSET);
    uint32_t id, bar, mask, size, cmd;

    /* Bus 0, device 1, function 0: QEMU virt puts the host bridge in slot 0
     * and bochs-display in slot 1. The kernel mapped exactly this page. */
    id = cfg[0]; /* offset 0x00: vendor | (device << 16) */
    if (id == 0xFFFFFFFFu || (id & 0xFFFFu) != BOCHS_VEN || (id >> 16) != BOCHS_DEV)
        return gui_bind_fail();
    u_puts("GUI: Bochs VGA found (bus=0 dev=1 fn=0)\n");

    /* BAR0 (LFB): a 32-bit memory BAR, prefetchable or not, sized by the
     * standard all-ones probe. Reject I/O BARS, 64-bit BARs and a nonzero
     * high word: this server assigns a 32-bit address and the kernel's LFB
     * leaf names that exact base. */
    bar = cfg[4]; /* offset 0x10 */
    if ((bar & 0x1u) != 0u || ((bar >> 1) & 0x3u) == 0x2u || cfg[5] != 0u)
        return gui_bind_fail();
    cfg[4] = 0xFFFFFFFFu;
    mask = cfg[4];
    cfg[4] = bar; /* restore before deciding */
    size = pci_bar_size(mask);
    /* The sized mask is a bring-up detail, not a log line: pci_bar_ok below
     * is the check that matters, and a rejection already prints one marker. */
    u_log_dbg("GUI: bar0 sized\n");
    if (size < (uint32_t)PCI_FB_MIN || !pci_bar_ok((uint32_t)PCI_LFB_PHYS, size))
        return gui_bind_fail();

    /* BAR2 (Bochs VBE register file): must be a 32-bit MMIO BAR of at least
     * one page; the kernel mapped exactly one page at GUI_VBE_PHYS. */
    bar = cfg[6]; /* offset 0x18 */
    if ((bar & 0x1u) != 0u || ((bar >> 1) & 0x3u) == 0x2u)
        return gui_bind_fail();
    cfg[6] = 0xFFFFFFFFu;
    mask = cfg[6];
    cfg[6] = bar;
    size = pci_bar_size(mask);
    u_log_dbg("GUI: bar2 sized\n");
    if (size < 0x1000u || !pci_bar_ok((uint32_t)PCI_VBE_PHYS, size))
        return gui_bind_fail();

    cfg[4] = (uint32_t)PCI_LFB_PHYS;
    cfg[6] = (uint32_t)PCI_VBE_PHYS;
    cmd = cfg[1]; /* offset 0x04: command register */
    cfg[1] = cmd | 0x6u; /* MEM space + bus master */
    __asm__ volatile("fence iorw,iorw" ::: "memory");

    /* Program the one mode the compositor paints. VBE registers are 16-bit
     * words at BAR2 + 0x500; disable before changing the mode, then read the
     * whole set back so a device that ignored a write fails here. */
    vbe[PCI_VBE_IDX_ENABLE] = 0; /* disable before reprogramming */
    vbe[PCI_VBE_IDX_XRES] = 800;
    vbe[PCI_VBE_IDX_YRES] = 600;
    vbe[PCI_VBE_IDX_BPP] = 32;
    /* Double buffer: an 800x1200 virtual screen whose two 600-row halves are
     * the compositor's frames. Starting at offset 0 shows the front frame. */
    vbe[PCI_VBE_IDX_VIRT_WIDTH] = 800;
    vbe[PCI_VBE_IDX_VIRT_HEIGHT] = (uint16_t)PCI_VBE_VIRT_H;
    vbe[PCI_VBE_IDX_X_OFFSET] = 0;
    vbe[PCI_VBE_IDX_Y_OFFSET] = 0;
    vbe[PCI_VBE_IDX_ENABLE] = (uint16_t)PCI_VBE_ENABLE_LFB;
    __asm__ volatile("fence iorw,iorw" ::: "memory");
    if (!pci_vbe_mode_ok(vbe[PCI_VBE_IDX_ID], vbe[PCI_VBE_IDX_XRES], vbe[PCI_VBE_IDX_YRES],
                         vbe[PCI_VBE_IDX_BPP], vbe[PCI_VBE_IDX_ENABLE]))
        return gui_bind_fail();
    if (!pci_vbe_pan_ok(vbe[PCI_VBE_IDX_VIRT_WIDTH], vbe[PCI_VBE_IDX_VIRT_HEIGHT],
                        vbe[PCI_VBE_IDX_X_OFFSET], vbe[PCI_VBE_IDX_Y_OFFSET]))
        return gui_bind_fail();
    vbe_regs = vbe;

    u_puts("GUI: bochs 800x600x32\n");
    u_log_dbg("GUI: double buffered\n");
    return 1;
}

/* ---- VirtIO input ------------------------------------------------------ */
static virtio_input_ring_t kbd_ring __attribute__((aligned(4096)));
static virtio_input_ring_t mouse_ring __attribute__((aligned(4096)));
static kbd_modifiers_t kbd_mods;
static mouse_state_t mouse;

/* ---- compositor: terminal surface + windows -> LFB (S4d) --------------- *
 * The terminal surface (fb) is the bottom layer and the pointer is the top
 * one. BOTH are painted only into the back frame, by present(), never onto
 * the frame the display is scanning. A save-under sprite was the last
 * exception and it was wrong twice over: writing 256 pixels straight into
 * the scanout buffer shows as a torn pointer, and after a flip the saved
 * pixels came from the OTHER buffer, so moving the mouse left a trail of
 * stale desktop behind it - the flicker this path used to produce. Pointer
 * motion now costs one present, which is a 480k-word copy. */
#define CURSOR_PX 16

static void lfb_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t cx, cy, cw, ch, r, c;
    uint32_t v = 0xFF000000u | (rgb & 0x00FFFFFFu);
    if (!rect_clip_fill(x, y, w, h, &cx, &cy, &cw, &ch))
        return;
    for (r = 0; r < ch; r++) /* bound: 600 */
        for (c = 0; c < cw; c++) /* bound: 800 */
            lfb[(cy + r) * FB_WIDTH + (cx + c)] = v;
}

/* Windows 98 relief: a 2px bevel. Raised is white then #DFDFDF on the top
 * and left, #808080 then black on the bottom and right; sunken swaps the
 * pairs. That is the whole of 98's 3D vocabulary - no gradients anywhere. */
static void lfb_bevel(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int raised)
{
    if (w < 2u || h < 2u)
        return;
    lfb_fill(x, y, w, 1u, raised ? WIN98_HI : WIN98_SHADOW);
    lfb_fill(x, y, 1u, h, raised ? WIN98_HI : WIN98_SHADOW);
    lfb_fill(x, y + h - 1u, w, 1u, raised ? WIN98_DARK : WIN98_HI);
    lfb_fill(x + w - 1u, y, 1u, h, raised ? WIN98_DARK : WIN98_HI);
    if (w > 3u && h > 3u)
    {
        lfb_fill(x + 1u, y + 1u, w - 3u, 1u, raised ? WIN98_LT : WIN98_DARK);
        lfb_fill(x + 1u, y + 1u, 1u, h - 3u, raised ? WIN98_LT : WIN98_DARK);
        lfb_fill(x + 1u, y + h - 2u, w - 2u, 1u, raised ? WIN98_SHADOW : WIN98_FACE);
        lfb_fill(x + w - 2u, y + 1u, 1u, h - 2u, raised ? WIN98_SHADOW : WIN98_FACE);
    }
}

/* One caption button: grey face, raised bevel, black glyph. `which` is the
 * index chrome_btn_hit() returns, so what is painted is what is clickable.
 * A background window's buttons look identical - in 98 only the caption
 * band changes colour - so the state argument is not needed. */
static void lfb_button(uint32_t bx, uint32_t by, int which, int active)
{
    uint32_t r;
    (void)active;
    lfb_fill(bx, by, (uint32_t)CHROME_BTN, (uint32_t)CHROME_BTN, WIN98_FACE);
    lfb_bevel(bx, by, (uint32_t)CHROME_BTN, (uint32_t)CHROME_BTN, 1);
    if (which == CHROME_BTN_CLOSE)
    {
        /* Close: two 1px diagonals, eight pixels long, inset 5px. */
        for (r = 0; r < 7u; r++) /* bound: 7 */
        {
            lfb_fill(bx + 5u + r, by + 5u + r, 1u, 1u, WIN98_TEXT);
            lfb_fill(bx + 11u - r, by + 5u + r, 1u, 1u, WIN98_TEXT);
        }
    }
    else
    {
        /* Minimize: a short bar sitting on the bottom of the face. */
        lfb_fill(bx + 5u, by + 11u, 7u, 2u, WIN98_TEXT);
    }
}

/* A menu label in the UI font: '&' is a mnemonic marker, never ink, and the
 * marked letter gets the 1px underline 98 draws. The caller guarantees the
 * run fits, exactly like ink_text. */
static void lfb_menu_label(uint32_t x, uint32_t y, const char *s, uint32_t fg)
{
    uint32_t i, cx = x;
    int mnemonic = 0;

    for (i = 0; i + 1u < (uint32_t)MENU_LABEL && s[i] != '\0'; i++) /* bound: MENU_LABEL */
    {
        uint32_t adv;
        if (s[i] == '&')
        {
            mnemonic = (s[i + 1u] != '\0' && s[i + 1u] != '&');
            continue;
        }
        adv = ui_adv(s[i]);
        glyph_span((uint32_t *)lfb, FB_WIDTH, cx, y, s[i], adv, fg, 0);
        if (mnemonic)
            lfb_fill(cx, y + 13u, adv, 1u, fg);
        mnemonic = 0;
        cx += adv;
    }
}

/* One window, in 98's paint order: face-grey body, 2px raised relief, a
 * flat caption between the side borders (navy when focused, grey when not),
 * the caption buttons, then the client surface inside a 1px sunken line. */
static void lfb_window(const wm_info_t *wi, int active)
{
    uint32_t cw = wm_client_w(wi->w);
    uint32_t ch = win_client_h(wi);
    uint32_t cx = wm_client_x(wi->x);
    uint32_t cy = win_client_y(wi);
    /* The console is the one window with no pool surface: its
     * 640x400 backing store lives in the desktop surface at CONSOLE_PX_*,
     * where the console service paints it. Same stride/bounds arithmetic,
     * just a different source rectangle. */
    int con = (wi->id == WM_CONSOLE_ID);
    const uint32_t *src = con ? fb : surf_base(wi->id);
    uint32_t st = con ? (uint32_t)FB_WIDTH : surf_stride(wi->id);
    uint32_t sx0 = con ? (uint32_t)CONSOLE_PX_X : 0u;
    uint32_t sy0 = con ? (uint32_t)CONSOLE_PX_Y : 0u;
    uint32_t r, c;
    uint32_t tx = wi->x + (uint32_t)CHROME_BORDER;
    uint32_t tw = wi->w - 2u * (uint32_t)CHROME_BORDER;

    lfb_fill(wi->x, wi->y, wi->w, wi->h, WIN98_FACE);
    lfb_bevel(wi->x, wi->y, wi->w, wi->h, 1);
    /* 98 sets the caption 2px below the top edge rather than centring it,
     * which is what keeps the look once the bar is taller than 18px. */
    lfb_fill(tx, wi->y + 1u, tw, (uint32_t)CHROME_H - 1u,
             active ? WIN98_TITLE : WIN98_TITLE_IN);
    ink_text((uint32_t *)lfb, FB_WIDTH, tx + (uint32_t)CHROME_TITLE_INSET, wi->y + 3u, wi->title,
             chrome_title_chars(wi->w), active ? WIN98_TITLE_FG : WIN98_TITLE_FG_IN, 1);
    for (r = 0; r < (uint32_t)CHROME_BTN_COUNT; r++) /* bound: 2 */
        lfb_button(chrome_btn_x(wi->x, wi->w, r), chrome_btn_y(wi->y), (int)r, active);
    if (wi->menubar)
    {
        /* Non-client band: face grey like the frame, titles inset from the
         * border. The open title is inked selected, and a title stays
         * highlighted while its popup is up (the popup itself is a separate
         * layer painted after every window). */
        const menu_t *mm = &menus[wi->id];
        uint32_t by = wi->y + (uint32_t)CHROME_H;
        uint32_t ty = chrome_text_y((uint32_t)CHROME_MENUBAR_H, (uint32_t)FONT_H);

        lfb_fill(tx, by, tw, (uint32_t)CHROME_MENUBAR_H, WIN98_FACE);
        for (r = 0; r < (uint32_t)mm->nbars && r < (uint32_t)MENU_BARS; r++) /* bound: 4 */
        {
            uint32_t bx = tx + menu_title_x(mm, r);
            uint32_t bw = menu_title_w(mm, r);
            int sel = (open_menu_win == (int)wi->id && open_menu_bar == (int)r);
            /* A title that would cross the inner frame is not drawn: the
             * band is non-client, so it must never ink into the desktop. */
            if (bx + bw > wi->x + wi->w - (uint32_t)CHROME_BORDER)
                break;
            if (sel)
                lfb_fill(bx, by + 1u, bw, (uint32_t)CHROME_MENUBAR_H - 1u, WIN98_SELECT);
            lfb_menu_label(bx + (uint32_t)CHROME_MENUBAR_TITLE_PAD, by + ty,
                           mm->bar[r].label, sel ? WIN98_SELECT_FG : WIN98_TEXT);
        }
    }
    for (r = 0; r < ch; r++) /* bound: CHROME_WORK_H */
        for (c = 0; c < cw; c++) /* bound: FB_WIDTH */
            lfb[(cy + r) * FB_WIDTH + (cx + c)] = src[(sy0 + r) * st + sx0 + c];
    /* Client edge: the inverse of the frame's relief, so a page reads as
     * inset into the window. */
    lfb_fill(cx - 1u, cy - 1u, cw + 2u, 1u, WIN98_SHADOW);
    lfb_fill(cx - 1u, cy - 1u, 1u, ch + 2u, WIN98_SHADOW);
    lfb_fill(cx - 1u, cy + ch, cw + 2u, 1u, WIN98_HI);
    lfb_fill(cx + cw, cy - 1u, 1u, ch + 2u, WIN98_HI);
}

/* The popup attached to the open bar. It is not clipped to its window: a
 * menu near the bottom opens upward (menu_popup_box), and 98 lets the popup
 * cross the frame. It is painted after every window, so it is always on top
 * of the desktop chrome it overlaps. */
static void lfb_menu_popup(void)
{
    wm_info_t wi;
    const menu_t *mm;
    menu_box_t b;
    uint32_t row, i;

    if (open_menu_win < 0 || open_menu_bar < 0)
        return;
    if (wm_get((uint32_t)open_menu_win, &wi) != 0 || !wi.menubar)
        return;
    mm = &menus[open_menu_win];
    if ((uint32_t)open_menu_bar >= (uint32_t)mm->nbars)
        return;
    b = menu_popup_box(mm, (uint32_t)open_menu_bar, wi.x, wi.y);
    lfb_fill(b.x, b.y, b.w, b.h, WIN98_FACE);
    lfb_bevel(b.x, b.y, b.w, b.h, 1);

    row = b.y + (uint32_t)MENU_POPUP_BORDER;
    for (i = 0; i < (uint32_t)mm->bar[open_menu_bar].nitems; i++) /* bound: MENU_ITEMS */
    {
        const menu_item_t *it = &mm->bar[open_menu_bar].item[i];
        uint32_t h = menu_item_h(mm, (uint32_t)open_menu_bar, i);
        if (it->kind == (uint8_t)MENU_KIND_SEP)
        {
            /* A separator is two grooves: shadow over highlight, inset from
             * both frame edges so it reads as a divider, not a row. */
            lfb_fill(b.x + (uint32_t)MENU_POPUP_BORDER + 4u, row + h / 2u,
                     b.w - 2u * (uint32_t)MENU_POPUP_BORDER - 8u, 1u, WIN98_SHADOW);
            lfb_fill(b.x + (uint32_t)MENU_POPUP_BORDER + 4u, row + h / 2u + 1u,
                     b.w - 2u * (uint32_t)MENU_POPUP_BORDER - 8u, 1u, WIN98_HI);
        }
        else
        {
            int sel = (open_menu_item == (int)i);
            int dis = (it->flags & MENU_F_DISABLE) != 0u;
            uint32_t fg = sel ? WIN98_SELECT_FG : (dis ? WIN98_TEXT_DIS : WIN98_TEXT);
            if (sel)
                lfb_fill(b.x + (uint32_t)MENU_POPUP_BORDER, row,
                         b.w - 2u * (uint32_t)MENU_POPUP_BORDER, h, WIN98_SELECT);
            if ((it->flags & MENU_F_CHECK) != 0u)
            {
                /* A six-pixel tick in the gutter, the width the check column
                 * leaves between the frame and the text. */
                uint32_t gx = b.x + (uint32_t)MENU_POPUP_BORDER + 5u;
                uint32_t gy = row + 5u;
                lfb_fill(gx, gy + 5u, 1u, 1u, fg);
                lfb_fill(gx + 1u, gy + 6u, 1u, 1u, fg);
                lfb_fill(gx + 2u, gy + 5u, 1u, 1u, fg);
                lfb_fill(gx + 3u, gy + 4u, 1u, 1u, fg);
                lfb_fill(gx + 4u, gy + 3u, 1u, 1u, fg);
                lfb_fill(gx + 5u, gy + 2u, 1u, 1u, fg);
            }
            lfb_menu_label(b.x + (uint32_t)MENU_POPUP_BORDER + (uint32_t)MENU_POPUP_GUTTER,
                           row + chrome_text_y((uint32_t)MENU_ITEM_H, (uint32_t)FONT_H),
                           it->label, fg);
        }
        row += h;
    }
}

/* The common message box: caption, a text block split on the '\n' the app
 * sent, and the right-aligned button row. Server-owned and modal, exactly
 * like the Run dialog. */
static void lfb_mbox(void)
{
    wm_info_t wi;
    const char *title = "Message";
    uint32_t x, y, tx, ty, i, line;
    uint32_t count = mbox_buttons;

    if (!mbox_open)
        return;
    if (wm_get(mbox_win, &wi) == 0)
        title = wi.title;
    x = chrome_mbox_x();
    y = chrome_mbox_y();
    tx = chrome_mbox_text_x();
    ty = chrome_mbox_text_y();

    lfb_fill(x, y, (uint32_t)CHROME_MBOX_W, (uint32_t)CHROME_MBOX_H, WIN98_FACE);
    lfb_fill(x + 1u, y + 1u, (uint32_t)CHROME_MBOX_W - 2u,
             (uint32_t)CHROME_H - 2u, WIN98_TITLE);
    ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, title, (uint32_t)WM_TITLE_MAX - 1u,
             WIN98_TITLE_FG, 1);

    /* Lines break only where the message says so; the text is already the
     * three lines the caller wants to show. A line wider than the box is
     * clipped at the margin instead of inking over the desktop behind it. */
    line = 0u;
    i = 0u;
    while (i <= mbox_len && line < (uint32_t)CHROME_MBOX_LINES) /* bound: 96 */
    {
        uint32_t start = i, n = 0u;
        uint32_t wpx = 0u;
        uint32_t avail = (uint32_t)CHROME_MBOX_W - 2u * (uint32_t)CHROME_MBOX_MARGIN;
        while (i < mbox_len && mbox_text[i] != '\n')
        {
            uint32_t adv = ui_adv(mbox_text[i]);
            if (wpx + adv <= avail)
            {
                wpx += adv;
                n++;
            }
            i++;
        }
        ink_text((uint32_t *)lfb, FB_WIDTH, tx, ty + line * (uint32_t)CHROME_MBOX_LINE_H,
                 &mbox_text[start], n, WIN98_TEXT, 0);
        line++;
        if (i < mbox_len && mbox_text[i] == '\n')
            i++;
        else
            break;
    }

    for (i = 0; i < count; i++) /* bound: 2 */
    {
        uint32_t bx = chrome_mbox_btn_x(count, i);
        uint32_t by = chrome_mbox_btn_y();
        const char *label = (i == (uint32_t)CHROME_MBOX_BTN_OK) ? "OK" : "Cancel";
        uint32_t lw = ui_text_w(label);
        lfb_fill(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
        lfb_bevel(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, 1);
        ink_text((uint32_t *)lfb, FB_WIDTH, bx + ((uint32_t)CHROME_RUN_BTN_W - lw) / 2u,
                 by + chrome_text_y((uint32_t)CHROME_RUN_BTN_H, (uint32_t)FONT_H), label, 6u,
                 WIN98_TEXT, 0);
    }
    lfb_bevel(x, y, (uint32_t)CHROME_MBOX_W, (uint32_t)CHROME_MBOX_H, 1);
}

static int start_open;
/* Start-menu row under the pointer (or -1). The paint path and the click
 * path both read chrome_menu_hit(), so the highlight always matches what
 * a press would activate. */
static int menu_hover = -1;
/* Title-bar drag: -1 when idle, else the slot being moved plus the offset
 * from the outer rect's origin to the grab point. Release ends the drag. */
static int drag_slot = -1;
static uint32_t drag_dx, drag_dy;
/* Client window (id) that took the last left press in its client area, or
 * -1. Motion and release go to it as ASEND events, so an app sees a drag
 * even when the pointer leaves its rectangle (offsets stay client-local;
 * an app clamps them itself). */
static int client_grab = -1;

/* Status widgets: a 16px keyboard and mouse, inked when the transport is
 * bound and dimmed when it is not. Drawing the absent state - rather than
 * dropping the widget - is what makes the tray a status area: the shape says
 * which device the slot is for, the tone says whether it works. */
static void tray_kbd_glyph(uint32_t x, uint32_t y, int on)
{
    uint32_t ink = on ? WIN98_TEXT : WIN98_TEXT_DIS;
    uint32_t body = on ? WIN98_CLIENT_BG : WIN98_FACE;
    uint32_t r, c;

    lfb_fill(x, y + 3u, 15u, 10u, WIN98_SHADOW); /* 1px outline */
    lfb_fill(x + 1u, y + 4u, 13u, 8u, body);
    for (r = 0; r < 2u; r++)       /* bound: 2 key rows */
        for (c = 0; c < 5u; c++)   /* bound: 5 key columns */
            lfb_fill(x + 2u + c * 2u, y + 5u + r * 2u, 1u, 1u, ink);
    lfb_fill(x + 4u, y + 9u, 7u, 1u, ink); /* space bar */
}

static void tray_mouse_glyph(uint32_t x, uint32_t y, int on)
{
    uint32_t ink = on ? WIN98_TEXT : WIN98_TEXT_DIS;
    uint32_t body = on ? WIN98_CLIENT_BG : WIN98_FACE;

    lfb_fill(x + 3u, y + 2u, 10u, 13u, WIN98_SHADOW); /* 1px outline */
    lfb_fill(x + 4u, y + 3u, 8u, 11u, body);
    lfb_fill(x + 7u, y + 3u, 1u, 3u, ink); /* split between the buttons */
    lfb_fill(x + 4u, y + 6u, 8u, 1u, ink); /* under the buttons */
    lfb_fill(x + 7u, y + 9u, 1u, 3u, ink); /* wheel slot */
}

/* Taskbar strip order: slot id ascending. A window keeps its button position
 * for as long as it lives, so a press always lands on the window the user
 * sees there. (Win98 appends new buttons to the strip; a fixed slot table
 * gives the same stability for the eight windows this desktop can host.) */
static uint32_t desktop_task_ids(uint32_t *ids)
{
    uint32_t n = 0, i;
    wm_info_t wi;
    for (i = 0; i < (uint32_t)WM_N; i++) /* bound: WM_N */
        if (wm_get(i, &wi) == 0)
            ids[n++] = i;
    return n;
}

/* Taskbar: a flat grey bar under a 1px white edge, the Start button on the
 * left, one button per open window, and the notification area on the right.
 * Painted after the windows every frame, so it is always the topmost chrome. */
static void lfb_taskbar(void)
{
    uint32_t ty = (uint32_t)CHROME_WORK_H;
    uint32_t i, count, tw;
    uint32_t ids[WM_N];
    int active_slot = wm_active();

    lfb_fill(0, ty, FB_WIDTH, (uint32_t)CHROME_TASKBAR_H, WIN98_FACE);
    lfb_fill(0, ty, FB_WIDTH, 1u, WIN98_HI);

    /* Start button: raised grey, four-colour flag, bold black label. While
     * the menu is open it reads pressed into the bar, as 98 latches it. */
    {
        uint32_t sx = 2u, sy = ty + 3u, sh = (uint32_t)CHROME_TASKBAR_H - 6u;
        lfb_fill(sx, sy, (uint32_t)CHROME_START_W, sh, WIN98_FACE);
        lfb_bevel(sx, sy, (uint32_t)CHROME_START_W, sh, !start_open);
        lfb_fill(chrome_flag_x(sx), sy + 5u, 6u, 6u, WIN98_FLAG_RED);
        lfb_fill(chrome_flag_x(sx) + 7u, sy + 5u, 6u, 6u, WIN98_FLAG_GREEN);
        lfb_fill(chrome_flag_x(sx), sy + 12u, 6u, 6u, WIN98_FLAG_BLUE);
        lfb_fill(chrome_flag_x(sx) + 7u, sy + 12u, 6u, 6u, WIN98_FLAG_YELLOW);
        ink_text((uint32_t *)lfb, FB_WIDTH, chrome_start_text_x(sx),
                 sy + chrome_text_y(sh, (uint32_t)FONT_H), "Start", 5u, WIN98_TEXT, 1);
    }

    /* One button per open window, sharing the strip's width. The active
     * window's button is pressed in; a minimized window keeps a raised one,
     * because that button is what brings it back. */
    count = desktop_task_ids(ids);
    tw = chrome_taskbtn_w(count);
    for (i = 0; i < count; i++) /* bound: WM_N */
    {
        wm_info_t wi;
        uint32_t id = ids[i];
        uint32_t bx = chrome_taskbtn_x(i, count);
        uint32_t by = ty + 4u;
        uint32_t bh = (uint32_t)CHROME_TASKBAR_H - 8u;
        uint32_t tc = (tw > 10u) ? (tw - 10u) / 8u : 0u;
        int down;
        if (wm_get(id, &wi) != 0)
            continue;
        down = ((int)id == active_slot) && !wm_minimized(id);
        lfb_fill(bx, by, tw, bh, WIN98_FACE);
        lfb_bevel(bx, by, tw, bh, !down);
        if (tc > 0u)
            ink_text((uint32_t *)lfb, FB_WIDTH, bx + 5u,
                     by + chrome_text_y(bh, (uint32_t)FONT_H), wi.title, tc, WIN98_TEXT, 0);
    }

    /* Notification area: status widgets, a groove, then the time of day.
     * Everything in it is state this server owns - the transports it bound
     * and the RTC it reads - so the strip reports rather than decorates. */
    {
        uint32_t tx = chrome_tray_x();
        uint32_t ih = (uint32_t)CHROME_TASKBAR_H - 6u;
        uint32_t iy = ty + 3u;
        uint32_t icon_y = iy + (ih - (uint32_t)CHROME_TRAY_ICON_W) / 2u;
        uint32_t cw = ui_text_w(tray_clock);

        lfb_bevel(tx + 1u, iy, (uint32_t)CHROME_TRAY_W - 2u, ih, 0);
        tray_kbd_glyph(chrome_tray_icon_x(0), icon_y, kbd_ready);
        tray_mouse_glyph(chrome_tray_icon_x(1), icon_y, mouse_ready);
        /* 1px groove (shadow then highlight): the bar's own relief in
         * miniature, so the clock reads as a field of its own. */
        lfb_fill(tx + (uint32_t)CHROME_TRAY_SEP_X, iy + 4u, 1u, ih - 8u, WIN98_SHADOW);
        lfb_fill(tx + (uint32_t)CHROME_TRAY_SEP_X + 1u, iy + 4u, 1u, ih - 8u, WIN98_HI);
        /* Right-aligned: "9:05 PM" and "12:59 PM" share the same right
         * edge, so the tray never shifts when the hour grows. */
        ink_text((uint32_t *)lfb, FB_WIDTH, chrome_tray_clock_right() - cw,
                 ty + chrome_text_y((uint32_t)CHROME_TASKBAR_H, (uint32_t)FONT_H), tray_clock, 8u,
                 WIN98_TEXT, 0);
    }
}

/* Menu entry glyphs: a monitor for File System, a blue help tile for
 * Help and Support. Both are painted inside a CHROME_MENU_GLYPH box, so
 * the label column never shifts between rows. */
static void menu_glyph(uint32_t gx, uint32_t gy, int which)
{
    /* The 16x16 copy of the app's own icon, centred in the 20px row box, so
     * a menu entry can never show a different picture than the desktop
     * shortcut it opens. */
    /* Row index -> the icon of the window that row opens. Calculator and
     * Minesweeper have no desktop shortcut in this build, so they draw a
     * 16px mark of their own instead of borrowing another app's art. */
    switch (which)
    {
    case 0:
        icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, icon_mycomputer, 1);
        break;
    case 1: /* Browser: a blue globe (a page with a meridian ring) */
        lfb_fill(gx + 2u, gy + 2u, 16u, 16u, WIN98_DARK);
        lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_CLIENT_BG);
        lfb_fill(gx + 5u, gy + 3u, 10u, 1u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 5u, gy + 16u, 10u, 1u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 4u, gy + 5u, 1u, 9u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 15u, gy + 5u, 1u, 9u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 9u, gy + 4u, 1u, 11u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 5u, gy + 9u, 10u, 1u, WIN98_FLAG_BLUE);
        break;
    case 2:
        icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, icon_file, 1);
        break;
    case 3: /* Calculator: a grey body with a 3x3 key grid and a blank display */
        lfb_fill(gx + 3u, gy + 2u, 14u, 16u, WIN98_DARK);
        lfb_fill(gx + 4u, gy + 3u, 12u, 14u, WIN98_FACE);
        lfb_fill(gx + 5u, gy + 4u, 10u, 4u, WIN98_CLIENT_BG);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++)
                lfb_fill(gx + 5u + (uint32_t)c * 4u, gy + 10u + (uint32_t)r * 2u, 3u, 1u,
                         WIN98_SHADOW);
        break;
    case 4: /* Minesweeper: the mine blob on the face grey */
        lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_FACE);
        lfb_fill(gx + 6u, gy + 6u, 8u, 8u, WIN98_DARK);
        lfb_fill(gx + 7u, gy + 5u, 6u, 10u, WIN98_DARK);
        lfb_fill(gx + 8u, gy + 8u, 2u, 2u, WIN98_HI);
        break;
    case 5: /* Paint: a white sheet with four colour dots and a brush */
        lfb_fill(gx + 2u, gy + 3u, 15u, 13u, WIN98_DARK);
        lfb_fill(gx + 3u, gy + 4u, 13u, 11u, WIN98_CLIENT_BG);
        lfb_fill(gx + 5u, gy + 6u, 3u, 3u, WIN98_FLAG_RED);
        lfb_fill(gx + 10u, gy + 6u, 3u, 3u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 5u, gy + 10u, 3u, 3u, WIN98_FLAG_GREEN);
        lfb_fill(gx + 10u, gy + 10u, 3u, 3u, WIN98_FLAG_YELLOW);
        for (int k = 0; k < 5; k++)
            lfb_fill(gx + 12u + (uint32_t)k, gy + 14u - (uint32_t)k, 2u, 1u, WIN98_DARK);
        break;
    case 6: /* Solitaire: a navy card back with a red pip */
        lfb_fill(gx + 3u, gy + 2u, 12u, 16u, WIN98_DARK);
        lfb_fill(gx + 4u, gy + 3u, 10u, 14u, WIN98_CLIENT_BG);
        lfb_fill(gx + 5u, gy + 4u, 8u, 12u, WIN98_TITLE);
        lfb_fill(gx + 7u, gy + 7u, 4u, 4u, WIN98_FLAG_RED);
        lfb_fill(gx + 8u, gy + 6u, 2u, 1u, WIN98_FLAG_RED);
        break;
    case 7: /* Character Map: a 4x3 glyph grid on a white sheet */
        lfb_fill(gx + 2u, gy + 2u, 16u, 16u, WIN98_DARK);
        lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_CLIENT_BG);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++)
                lfb_fill(gx + 5u + (uint32_t)c * 3u, gy + 5u + (uint32_t)r * 4u, 1u, 2u,
                         WIN98_TEXT);
        lfb_fill(gx + 5u, gy + 10u, 1u, 2u, WIN98_SELECT);
        break;
    default:
        icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, icon_bin, 1);
        break;
    }
}

/* Start menu: a grey panel under a navy title band, one band per row, and a
 * grey footer with the dismissal hint. The hover fill comes from
 * chrome_menu_hit() - the same geometry a click uses. */
/* A 16x16 "window with a prompt" mark for the Run row. It deliberately does
 * not reuse an app's icon: this row opens a text box, not an application. */
static void run_glyph(uint32_t gx, uint32_t gy)
{
    lfb_fill(gx + 2u, gy + 2u, 16u, 16u, WIN98_DARK);
    lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_CLIENT_BG);
    glyph_span((uint32_t *)lfb, FB_WIDTH, gx + 6u, gy + 4u, '>', 1u, WIN98_TEXT, 0);
}

static void lfb_start_panel(int hover)
{
    uint32_t px = 2u, py = chrome_panel_y();
    uint32_t r;
    static const char *const labels[CHROME_MENU_N] = {
        "File System", "Browser", "Text Editor", "Calculator", "Minesweeper",
        "Paint", "Solitaire", "Character Map", "Trash", "Run...",
        "Restart", "Turn Off Computer"};

    lfb_fill(px, py, (uint32_t)CHROME_PANEL_W, (uint32_t)CHROME_PANEL_H, WIN98_FACE);
    lfb_fill(px + 1u, py + 1u, (uint32_t)CHROME_PANEL_W - 2u,
             (uint32_t)CHROME_PANEL_HEAD - 2u, WIN98_TITLE);
    ink_text((uint32_t *)lfb, FB_WIDTH, px + 6u, py + 3u, "MoonlightOS v2", 14u, WIN98_TITLE_FG, 1);
    /* 98 puts a hairline above the shutdown block; it has no icon column. */
    lfb_fill(px + 3u, chrome_menu_row_y((uint32_t)CHROME_MENU_LIFE) - 3u,
             (uint32_t)CHROME_PANEL_W - 6u, 1u, WIN98_SHADOW);

    for (r = 0; r < (uint32_t)CHROME_MENU_N; r++) /* bound: CHROME_MENU_N */
    {
        uint32_t ry = chrome_menu_row_y(r);
        uint32_t ty = ry + chrome_text_y((uint32_t)CHROME_MENU_ROW_H, (uint32_t)FONT_H);
        int hot = ((int)r == hover);
        if (hot)
            lfb_fill(px + 3u, ry, (uint32_t)CHROME_PANEL_W - 6u, (uint32_t)CHROME_MENU_ROW_H,
                     WIN98_SELECT);
        if (chrome_menu_is_app(r))
            menu_glyph(px + (uint32_t)CHROME_MENU_GLYPH_X,
                       ry + ((uint32_t)CHROME_MENU_ROW_H - (uint32_t)CHROME_MENU_GLYPH) / 2u, (int)r);
        else if (chrome_menu_action(r) == CHROME_MENU_ACT_RUN)
            run_glyph(px + (uint32_t)CHROME_MENU_GLYPH_X,
                      ry + ((uint32_t)CHROME_MENU_ROW_H - (uint32_t)CHROME_MENU_GLYPH) / 2u);
        ink_text((uint32_t *)lfb, FB_WIDTH, px + (uint32_t)CHROME_MENU_TEXT_X, ty, labels[r], 19u,
                 hot ? WIN98_SELECT_FG : WIN98_TEXT, 0);
    }

    lfb_fill(px + 3u, chrome_menu_foot_y() - 8u, (uint32_t)CHROME_PANEL_W - 6u, 1u, WIN98_SHADOW);
    ink_text((uint32_t *)lfb, FB_WIDTH, px + 6u,
             chrome_menu_foot_y() + chrome_text_y((uint32_t)CHROME_MENU_FOOT_H, (uint32_t)FONT_H),
             "Click outside to close", 22u, WIN98_TEXT, 0);
    /* 2px raised edge closes the panel, so it reads as a floating window. */
    lfb_bevel(px, py, (uint32_t)CHROME_PANEL_W, (uint32_t)CHROME_PANEL_H, 1);
}

/* ---- Run dialog (Start > Run...) --------------------------------------- *
 * The desktop's own command surface. It executes nothing itself: it resolves
 * a GUI name to the code that already opens that window, sends the two power
 * words down the power path (which TYPES them at the shell prompt - V2_POWER
 * stays init-only by design), and hands every other string to the same
 * console key path, so a command typed here behaves exactly like one typed at
 * the prompt: same parsing, same output, same errors.
 *
 * MODAL by construction: while it is open gui_handle_key() routes every key
 * here and returns, so a half-typed command cannot leak into the TTY, and a
 * press outside cancels WITHOUT also reaching the icon or window under the
 * pointer. */
static int run_open;
static uint32_t run_len;
static char run_text[CHROME_RUN_TEXT_MAX + 1];

static void lfb_run_dialog(void)
{
    uint32_t x = chrome_run_x(), y = chrome_run_y();
    uint32_t fx = chrome_run_field_x(), fy = chrome_run_field_y();
    uint32_t by = chrome_run_btn_y();
    uint32_t i;

    lfb_fill(x, y, (uint32_t)CHROME_RUN_W, (uint32_t)CHROME_RUN_H, WIN98_FACE);
    lfb_fill(x + 1u, y + 1u, (uint32_t)CHROME_RUN_W - 2u, (uint32_t)CHROME_H - 2u, WIN98_TITLE);
    ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, "Run", 3u, WIN98_TITLE_FG, 1);
    /* 37 cells: the longest prompt that fits between the side insets at an
     * 8px advance (340 - 24 - 8 = 308px of room). */
    ink_text((uint32_t *)lfb, FB_WIDTH, x + 12u, y + 28u,
             "Type the name of a program or command.", 37u, WIN98_TEXT, 0);

    /* Sunken edit field: white page, the typed text, and the caret just past
     * it. The caret is painted here, so the dialog needs no timer to blink. */
    lfb_fill(fx, fy, chrome_run_field_w(), chrome_run_field_h(), WIN98_CLIENT_BG);
    lfb_bevel(fx, fy, chrome_run_field_w(), chrome_run_field_h(), 0);
    ink_text((uint32_t *)lfb, FB_WIDTH, fx + 4u, fy + chrome_text_y(chrome_run_field_h(), (uint32_t)FONT_H),
             run_text, run_len, WIN98_TEXT, 0);
    lfb_fill(fx + 4u + ui_text_w(run_text), fy + 4u, 1u, chrome_run_field_h() - 8u, WIN98_TEXT);

    for (i = 0; i < (uint32_t)CHROME_RUN_BTN_COUNT; i++) /* bound: 2 */
    {
        uint32_t bx = chrome_run_btn_x(i);
        const char *label = (i == (uint32_t)CHROME_RUN_BTN_OK) ? "OK" : "Cancel";
        uint32_t lw = ui_text_w(label);
        lfb_fill(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
        lfb_bevel(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, 1);
        ink_text((uint32_t *)lfb, FB_WIDTH, bx + ((uint32_t)CHROME_RUN_BTN_W - lw) / 2u,
                 by + chrome_text_y((uint32_t)CHROME_RUN_BTN_H, (uint32_t)FONT_H), label, 6u,
                 WIN98_TEXT, 0);
    }
    lfb_bevel(x, y, (uint32_t)CHROME_RUN_W, (uint32_t)CHROME_RUN_H, 1);
}

/* Case-insensitive equality against a lowercase literal (the dialog already
 * lowercases what it matched, so the table reads as written). */
static int run_eq(const char *s, const char *lit)
{
    while (*s && *s == *lit)
    {
        s++;
        lit++;
    }
    return *s == *lit;
}

static void run_close(void)
{
    if (!run_open)
        return;
    run_open = 0;
    run_len = 0;
    run_text[0] = '\0';
    frame_dirty = 1;
}

/* Resolve and run. The dialog is closed FIRST: acting may open a window (or
 * type a line that redraws the terminal), and a modal box left on top of the
 * result would hide it. */
static void run_submit(void)
{
    char cmd[CHROME_RUN_TEXT_MAX + 1];
    uint32_t i;
    if (!run_open)
        return;
    if (run_len == 0u)
    {
        run_close();
        return;
    }
    for (i = 0; i <= run_len; i++) /* bound: TEXT_MAX+1 */
        cmd[i] = run_text[i];
    for (i = 0; i < run_len; i++) /* bound: TEXT_MAX */
        if (cmd[i] >= 'A' && cmd[i] <= 'Z')
            cmd[i] = (char)(cmd[i] + 32);
    run_close();

    if (run_eq(cmd, "explorer") || run_eq(cmd, "computer") || run_eq(cmd, "my computer") ||
        run_eq(cmd, "files") || run_eq(cmd, "file system"))
        desktop_open_explorer();
    else if (run_eq(cmd, "edit") || run_eq(cmd, "editor") || run_eq(cmd, "notepad"))
        desktop_open_editor();
    else if (run_eq(cmd, "trash") || run_eq(cmd, "recycle bin"))
        desktop_open_trash();
    else if (run_eq(cmd, "calc") || run_eq(cmd, "calculator"))
        desktop_open_calc();
    else if (run_eq(cmd, "winmine") || run_eq(cmd, "minesweeper") || run_eq(cmd, "mines"))
        desktop_open_mines();
    else if (run_eq(cmd, "paint") || run_eq(cmd, "mspaint"))
        desktop_open_paint();
    else if (run_eq(cmd, "sol") || run_eq(cmd, "solitaire"))
        desktop_open_solitaire();
    else if (run_eq(cmd, "charmap") || run_eq(cmd, "character map"))
        desktop_open_charmap();
    else if (run_eq(cmd, "reboot") || run_eq(cmd, "restart"))
        desktop_power_request("reboot");
    else if (run_eq(cmd, "shutdown") || run_eq(cmd, "poweroff"))
        desktop_power_request("poweroff");
    else
        desktop_power_request(cmd); /* the shell runs it, exactly as typed */
    frame_dirty = 1;
}

/* One key press while the dialog is modal. Escape and a click outside cancel;
 * Enter runs; Backspace edits; printable ASCII appends up to the field. */
static void run_key(uint16_t code)
{
    char ch;
    if (code == 1u) /* KEY_ESC */
    {
        run_close();
        return;
    }
    if (code == 28u || code == 96u) /* KEY_ENTER, KEY_KPENTER */
    {
        run_submit();
        return;
    }
    if (code == 14u) /* KEY_BACKSPACE */
    {
        if (run_len > 0u)
            run_text[--run_len] = '\0';
        frame_dirty = 1;
        return;
    }
    /* Ctrl combos are not text (keycode_to_ascii would hand back 0x01..0x1A). */
    if (kbd_mods.ctrl)
        return;
    ch = keycode_to_ascii(code, &kbd_mods);
    if (ch < ' ' || ch >= 0x7F || run_len >= (uint32_t)CHROME_RUN_TEXT_MAX)
        return;
    run_text[run_len++] = ch;
    run_text[run_len] = '\0';
    frame_dirty = 1;
}

/* Draw the arrow into the back frame at the clamped pointer position. A
 * pure painter: it owns no pixels and restores nothing, because the frame
 * it draws on has just been composed from scratch. */
static void cursor_draw(void)
{
    int x = mouse.x, y = mouse.y;
    if (x > FB_WIDTH - CURSOR_PX)
        x = FB_WIDTH - CURSOR_PX;
    if (y > FB_HEIGHT - CURSOR_PX)
        y = FB_HEIGHT - CURSOR_PX;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    cursor_render(lfb, x, y);
}

/* True when this frame will paint the console's client at its home rect:
 * the window exists, is not minimized, and has not been moved. Only then
 * is the console's backing-store rectangle in the desktop surface legitimate
 * screen content; otherwise it is stale terminal text and the desktop copy
 * below has to substitute wallpaper. */
static int console_home_drawn;

/* Desktop-layer pixel for a fully composed frame. */
static uint32_t desktop_px(uint32_t x, uint32_t y)
{
    if (!console_home_drawn &&
        x >= (uint32_t)CONSOLE_PX_X &&
        x < (uint32_t)CONSOLE_PX_X + (uint32_t)CONSOLE_PX_W &&
        y >= (uint32_t)CONSOLE_PX_Y &&
        y < (uint32_t)CONSOLE_PX_Y + (uint32_t)CONSOLE_PX_H)
        return wall_px(x, y);
    return fb[y * FB_WIDTH + x];
}

/* Desktop-layer copy for rows [y0, y1) of the back frame, leaving the
 * rectangles of the windows that will be painted on top untouched.
 *
 * The desktop surface is the bottom layer, so a plain full-frame copy paints
 * bare desktop over every window first and only then puts the windows back:
 * for as long as that walk takes, the screen shows the desktop with the
 * windows missing, which is the flash seen on a click. Skipping their rects
 * removes it - a window is drawn only by its own opaque painter, and the
 * pixels under it stay that window's until it moves or closes. */
static void lfb_blit_desktop(const wm_info_t *win, int n, uint32_t y0, uint32_t y1)
{
    uint32_t y;
    if (y0 > (uint32_t)FB_HEIGHT)
        y0 = (uint32_t)FB_HEIGHT;
    if (y1 > (uint32_t)FB_HEIGHT)
        y1 = (uint32_t)FB_HEIGHT;
    for (y = y0; y < y1; y++) /* bound: 600 */
    {
        uint32_t xs[WM_N], xe[WM_N];
        uint32_t cur = 0;
        int m = 0, k;
        /* Covered spans on this row, sorted by start. At most WM_N of them,
         * so insertion sort is the whole story. */
        for (k = 0; k < n; k++) /* bound: WM_N */
        {
            uint32_t s, e;
            int j;
            if (y < win[k].y || y >= win[k].y + win[k].h)
                continue;
            s = win[k].x;
            e = win[k].x + win[k].w;
            j = m;
            while (j > 0 && xs[j - 1] > s) /* bound: WM_N */
            {
                xs[j] = xs[j - 1];
                xe[j] = xe[j - 1];
                j--;
            }
            xs[j] = s;
            xe[j] = e;
            m++;
        }
        for (k = 0; k < m; k++) /* bound: WM_N */
        {
            uint32_t s = xs[k] > (uint32_t)FB_WIDTH ? (uint32_t)FB_WIDTH : xs[k];
            uint32_t e = xe[k] > (uint32_t)FB_WIDTH ? (uint32_t)FB_WIDTH : xe[k];
            for (; cur < s; cur++) /* bound: 800 */
                lfb[y * FB_WIDTH + cur] = desktop_px(cur, y);
            if (e > cur)
                cur = e; /* overlapping rects: the later end wins */
        }
        for (; cur < (uint32_t)FB_WIDTH; cur++) /* bound: 800 */
            lfb[y * FB_WIDTH + cur] = desktop_px(cur, y);
    }
}

/* Compose the frame: terminal surface, then windows bottom-to-top, then the
 * pointer. Only paint-order matters; the terminal surface keeps the pixels
 * windows cover, so raising/destroying one always recomposes correctly.
 *
 * DOUBLE BUFFERED (S4g): the whole frame is always composed into the BACK
 * frame and only then flipped into view with one VBE Y_OFFSET write. Nothing
 * is painted onto the scanout buffer, so no intermediate state can be seen -
 * which is exactly the flicker a single-buffer compositor showed on every
 * click, drag or typed line (the frame went out over MMIO piece by piece
 * while the display was reading it). The back frame is one frame stale, so a
 * partial repaint is impossible by construction: every present is a full
 * recompose, and damage tracking only decides WHEN to compose. */
static void gui_present(void)
{
    uint32_t ids[WM_N];
    wm_info_t win[WM_N];
    wm_info_t con;
    int n = wm_order(ids, WM_N);
    int m = 0;
    /* The caption band shows FOCUS, not z-order: a window can be on top and
     * still not own the keyboard, and exactly one caption is navy at a
     * time. lfb_window() applies that rule to every window now, the
     * console included, so there is no separate desktop caption to paint. */
    int active = wm_focused();

    /* Whether the console window itself will paint its home rect this
     * frame. When it will not (moved or minimized), the desktop copy must
     * replace that rectangle's stale terminal text with wallpaper. */
    console_home_drawn = wm_get(WM_CONSOLE_ID, &con) == 0 &&
                         !wm_minimized(WM_CONSOLE_ID) &&
                         con.x == CONSOLE_WIN_X && con.y == CONSOLE_WIN_Y;

    /* Paint list in z-order, bottom first. A record that will not read is a
     * window that is gone, and a window that is gone occupies no pixels. */
    for (int k = 0; k < n; k++) /* bound: WM_N */
    {
        if (wm_get(ids[k], &win[m]) == 0)
            m++;
    }

    lfb = frame_ptr(frame_back);
    lfb_blit_desktop(win, m, 0u, (uint32_t)FB_HEIGHT);
    for (int k = 0; k < m; k++) /* bound: WM_N */
        lfb_window(&win[k], (int)win[k].id == active);
    lfb_taskbar();
    if (start_open)
        lfb_start_panel(menu_hover);
    lfb_menu_popup();
    if (run_open)
        lfb_run_dialog();
    if (mbox_open)
        lfb_mbox();
    cursor_draw();

    /* Flip: the frame just composed becomes the visible 600-row half. */
    if (vbe_regs)
        vbe_regs[PCI_VBE_IDX_Y_OFFSET] = (uint16_t)(frame_back ? (uint32_t)FB_HEIGHT : 0u);
    frame_back ^= 1u;

    frame_dirty = 0;
    dirty_y0 = (uint32_t)FB_HEIGHT;
    dirty_y1 = 0;
}

/* Motion while the left button is held: follow the pointer with the grab
 * offset the press recorded, clamped by wm_drag_*() so the window can never
 * leave the desktop or cover the taskbar. */
static void gui_mouse_drag(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    uint32_t nx, ny;
    if (drag_slot < 0)
        return;
    if (wm_get((uint32_t)drag_slot, &wi) != 0)
    {
        drag_slot = -1;
        return;
    }
    nx = wm_drag_x((int32_t)px, drag_dx, wi.w);
    ny = wm_drag_y((int32_t)py, drag_dy, wi.h);
    if (nx == wi.x && ny == wi.y)
        return;
    if (wm_move((uint32_t)drag_slot, nx, ny) == 0)
        frame_dirty = 1;
}

/* Everything that must follow a pointer position change, whether the
 * device reported a delta (virtio-mouse) or an absolute axis
 * (virtio-tablet). One home for it is what makes both devices behave
 * identically: a drag follows the grab offset, and the Start menu's hover
 * row is recomputed from chrome_menu_hit(), the same test a click uses. */
static void gui_pointer_moved(void)
{
    if (mouse.left && drag_slot >= 0)
    {
        gui_mouse_drag((uint32_t)mouse.x, (uint32_t)mouse.y);
        return;
    }
    /* A held left button over a client window belongs to that app: it gets
     * client-local motion (inside the rectangle only, so a drag that leaves
     * the window just stops updating, as on a real desktop). */
    if (mouse.left && client_grab >= 0)
    {
        wm_info_t cw;
        if (wm_get((uint32_t)client_grab, &cw) == 0 &&
            gui_is_client((uint32_t)client_grab) &&
            (uint32_t)mouse.x >= wm_client_x(cw.x) &&
            (uint32_t)mouse.y >= win_client_y(&cw) &&
            (uint32_t)mouse.x < wm_client_x(cw.x) + wm_client_w(cw.w) &&
            (uint32_t)mouse.y < win_client_y(&cw) + win_client_h(&cw))
        {
            uint32_t lx = (uint32_t)mouse.x - wm_client_x(cw.x);
            uint32_t ly = (uint32_t)mouse.y - win_client_y(&cw);
            gui_send_event((unsigned long)wm_owner((uint32_t)client_grab),
                           GUI_EV_MOUSE_MOVE, (uint32_t)client_grab,
                           (lx << 16) | ly, 1u);
            frame_dirty = 1;
            return;
        }
    }
    /* An open window menu tracks the pointer over its popup and titles. Its
     * own highlight is the only feedback, and no other region (Paint stroke,
     * Start row) may react while it owns the input. */
    if (open_menu_win >= 0)
    {
        gui_menu_hover((uint32_t)mouse.x, (uint32_t)mouse.y);
        return;
    }
    /* A held left button that is not moving a window is a Paint stroke: the
     * canvas follows the pointer until the button is released. */
    if (mouse.left)
        paint_drag((uint32_t)mouse.x, (uint32_t)mouse.y);
    if (start_open)
    {
        int h = chrome_menu_hit((uint32_t)mouse.x, (uint32_t)mouse.y);
        if (h != menu_hover)
        {
            menu_hover = h;
            frame_dirty = 1;
        }
    }
}

/* One left press, routed by region: taskbar chrome first, then the start
 * panel (modal for one click), then the window under the pointer — its
 * control buttons if the press is in the title bar, otherwise raise and
 * begin a title-bar drag. */
/* Run one Start-menu row. Both the mouse and the keyboard (Ctrl+Esc, arrows,
 * Enter) end up here, so a row behaves the same however it was chosen. */
static void start_menu_activate(int item)
{
    switch (chrome_menu_action((uint32_t)item))
    {
    case CHROME_MENU_ACT_COMPUTER:
        desktop_open_explorer();
        break;
    case CHROME_MENU_ACT_BROWSER:
        desktop_open_browser();
        break;
    case CHROME_MENU_ACT_EDITOR:
        desktop_open_editor();
        break;
    case CHROME_MENU_ACT_CALC:
        desktop_open_calc();
        break;
    case CHROME_MENU_ACT_MINES:
        desktop_open_mines();
        break;
    case CHROME_MENU_ACT_PAINT:
        desktop_open_paint();
        break;
    case CHROME_MENU_ACT_SOL:
        desktop_open_solitaire();
        break;
    case CHROME_MENU_ACT_CHARMAP:
        desktop_open_charmap();
        break;
    case CHROME_MENU_ACT_TRASH:
        desktop_open_trash();
        break;
    case CHROME_MENU_ACT_RUN:
        run_open = 1;
        run_len = 0;
        run_text[0] = '\0';
        break;
    case CHROME_MENU_ACT_RESTART:
        desktop_power_request("reboot");
        break;
    case CHROME_MENU_ACT_OFF:
        desktop_power_request("poweroff");
        break;
    default:
        break;
    }
    frame_dirty = 1;
}

/* ---- window menu input -------------------------------------------------- */

static void menu_popup_close(void)
{
    if (open_menu_win < 0 && open_menu_bar < 0 && open_menu_item < 0)
        return;
    open_menu_win = -1;
    open_menu_bar = -1;
    open_menu_item = -1;
    frame_dirty = 1;
}

/* Open (or switch to) a bar and highlight its first usable row, the way
 * 98 leaves the keyboard on the first command when a title is clicked. */
static void menu_popup_open(int win, int bar)
{
    if (win < 0 || win >= (int)WM_N || bar < 0 || bar >= (int)MENU_BARS)
        return;
    if ((uint32_t)bar >= (uint32_t)menus[win].nbars)
        return;
    open_menu_win = win;
    open_menu_bar = bar;
    open_menu_item = menu_item_first(&menus[win], (uint32_t)bar);
    frame_dirty = 1;
}

/* Send the highlighted command and close. The app sees only the id, exactly
 * like a WM_COMMAND from a 98 menu. */
static void menu_popup_activate(void)
{
    int win = open_menu_win, bar = open_menu_bar, item = open_menu_item;
    uint16_t cmd;

    if (win < 0 || bar < 0 || item < 0)
    {
        menu_popup_close();
        return;
    }
    if (!menu_item_selectable(&menus[win], (uint32_t)bar, (uint32_t)item))
    {
        menu_popup_close();
        return;
    }
    cmd = menus[win].bar[bar].item[item].cmd;
    menu_popup_close();
    if (cmd != 0u)
    {
        wm_info_t wi;
        if (wm_get((uint32_t)win, &wi) == 0)
            gui_send_event((unsigned long)wm_owner((uint32_t)win), GUI_EV_COMMAND,
                           (uint32_t)win, (uint32_t)cmd, 0u);
    }
    frame_dirty = 1;
}

/* 1 when the press belonged to an open menu. A click on another title
 * switches bars, a click on a row chooses it, and a click anywhere else
 * dismisses the menu and is swallowed - the press that closes a menu must
 * not also hit the window it was over. */
static int gui_menu_click(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    menu_box_t b;
    int item, bar;

    if (open_menu_win < 0)
        return 0;
    if (wm_get((uint32_t)open_menu_win, &wi) != 0)
    {
        menu_popup_close();
        return 1;
    }
    b = menu_popup_box(&menus[open_menu_win], (uint32_t)open_menu_bar, wi.x, wi.y);
    item = menu_popup_hit(&menus[open_menu_win], (uint32_t)open_menu_bar, &b, px, py);
    if (item >= 0)
    {
        open_menu_item = item;
        menu_popup_activate();
        return 1;
    }
    bar = menu_bar_hit(&menus[open_menu_win], wi.x, wi.y, px, py);
    if (bar >= 0)
    {
        if (bar == open_menu_bar)
            menu_popup_close();
        else
            menu_popup_open(open_menu_win, bar);
        return 1;
    }
    menu_popup_close();
    return 1;
}

/* Track the highlighted row while a popup is open. Moving across the title
 * row switches bars (98's click-and-slide behaviour); moving onto a
 * separator or a disabled row leaves nothing highlighted. */
static void gui_menu_hover(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    menu_box_t b;
    int item, bar;

    if (open_menu_win < 0)
        return;
    if (wm_get((uint32_t)open_menu_win, &wi) != 0)
    {
        menu_popup_close();
        return;
    }
    bar = menu_bar_hit(&menus[open_menu_win], wi.x, wi.y, px, py);
    if (bar >= 0)
    {
        if (bar != open_menu_bar)
            menu_popup_open(open_menu_win, bar);
        return;
    }
    b = menu_popup_box(&menus[open_menu_win], (uint32_t)open_menu_bar, wi.x, wi.y);
    item = menu_popup_hit(&menus[open_menu_win], (uint32_t)open_menu_bar, &b, px, py);
    if (item >= 0 && !menu_item_selectable(&menus[open_menu_win], (uint32_t)open_menu_bar,
                                           (uint32_t)item))
        item = -1;
    if (item != open_menu_item)
    {
        open_menu_item = item;
        frame_dirty = 1;
    }
}

static void gui_mouse_press(uint32_t px, uint32_t py)
{
    int slot;
    uint32_t ids[WM_N];
    uint32_t count;
    wm_info_t wi;

    drag_slot = -1;

    /* The message box is the topmost modal: a press on a button answers it,
     * any other press is swallowed so it cannot reach the window below. */
    if (mbox_open)
    {
        int b = chrome_mbox_btn_hit(px, py, mbox_buttons);
        if (b == (int)CHROME_MBOX_BTN_OK)
            mbox_close(GUI_MBOX_OK);
        else if (b == (int)CHROME_MBOX_BTN_CANCEL)
            mbox_close(GUI_MBOX_CANCEL);
        return;
    }

    if (chrome_in_taskbar(py))
    {
        /* The taskbar is chrome, not the modal: a click here closes an open
         * window menu first, then does its normal job. */
        menu_popup_close();
        if (chrome_in_start(px, py))
        {
            start_open = !start_open;
            menu_hover = -1;
            frame_dirty = 1;
            return;
        }
        count = desktop_task_ids(ids);
        slot = chrome_taskbtn_hit(px, py, count);
        if (slot >= 0)
            slot = (int)ids[slot];
        if (slot >= 0 && wm_get((uint32_t)slot, &wi) == 0)
        {
            /* XP: a minimized window restores, the active one minimizes,
             * anything else comes forward. */
            switch (wm_taskbtn_action(slot == wm_active(), wm_minimized((uint32_t)slot)))
            {
            case WM_TASK_RESTORE:
                wm_restore((uint32_t)slot);
                (void)wm_set_focus(slot);
                break;
            case WM_TASK_MIN:
                wm_minimize((uint32_t)slot);
                break;
            default:
                wm_raise((uint32_t)slot);
                (void)wm_set_focus(slot);
                break;
            }
            start_open = 0;
            menu_hover = -1;
            frame_dirty = 1;
            return;
        }
        if (start_open)
        {
            start_open = 0;
            menu_hover = -1;
            frame_dirty = 1;
        }
        return;
    }

    /* The Run dialog is modal: OK runs, Cancel or anywhere outside dismisses.
     * Checked before every other hit test, so the press that closes it cannot
     * also activate an icon or raise a window underneath. */
    if (run_open)
    {
        if (chrome_run_btn_hit(px, py) == (int)CHROME_RUN_BTN_OK)
            run_submit();
        else
            run_close();
        return;
    }

    /* An open window menu is modal for one press: it either chooses a row,
     * switches bars or dismisses, and never also reaches what is underneath. */
    if (gui_menu_click(px, py))
        return;

    if (start_open)
    {
        /* A menu row runs its entry; a press anywhere else dismisses the
         * panel instead of also reaching the window it landed on. */
        int item = chrome_menu_hit(px, py);
        start_open = 0;
        menu_hover = -1;
        frame_dirty = 1;
        if (item < 0)
            return;
        start_menu_activate(item);
        return;
    }

    /* Desktop icons: a first press selects, a press on the already-selected
     * icon activates it. A press anywhere else clears the selection and
     * still reaches the window under the pointer. */
    {
        int ic = icon_hit(px, py);
        if (ic >= 0)
        {
            if (icon_selected == ic)
            {
                /* Activation clears the caption box the way XP drops the
                 * selection when the shortcut opens. */
                icon_selected = -1;
                desktop_icon_redraw((uint32_t)ic);
                if (ic == ICON_TRASH)
                    desktop_open_trash();
                else
                    desktop_open_explorer();
            }
            else
            {
                icon_selected = ic;
                desktop_icon_redraw((uint32_t)ic);
                frame_dirty = 1;
            }
            return;
        }
        if (icon_selected >= 0)
        {
            uint32_t was = (uint32_t)icon_selected;
            icon_selected = -1;
            desktop_icon_redraw(was);
            frame_dirty = 1;
        }
    }

    slot = wm_hit(px, py);
    if (slot < 0 || wm_get((uint32_t)slot, &wi) != 0)
    {
        /* A press on the wallpaper hands the keyboard back to the terminal.
         * The terminal is a window now, so its caption is what turns navy;
         * when it is minimized, no window owns the keyboard and the shell
         * still receives keys through the fallback in gui_handle_key(). */
        int want = -1;
        wm_info_t con;
        if (wm_get(WM_CONSOLE_ID, &con) == 0 && !wm_minimized(WM_CONSOLE_ID))
            want = (int)WM_CONSOLE_ID;
        if (wm_set_focus(want) == 0)
            frame_dirty = 1;
        return;
    }
    /* Focus follows the press, before any control inside the window acts on
     * it (so a click on Delete both focuses and deletes). */
    if (wm_set_focus(slot) == 0)
        frame_dirty = 1;
    /* The non-client menu band sits between the caption and the client. A
     * press on a title opens (or toggles) its bar; a press on the band but
     * between titles closes any open menu. */
    if (wi.menubar && py >= wi.y + (uint32_t)CHROME_H &&
        py < wi.y + (uint32_t)CHROME_H + (uint32_t)CHROME_MENUBAR_H)
    {
        int bar = menu_bar_hit(&menus[slot], wi.x, wi.y, px, py);
        wm_raise((uint32_t)slot);
        if (bar < 0)
            menu_popup_close();
        else if (open_menu_win == slot && open_menu_bar == bar)
            menu_popup_close();
        else
            menu_popup_open(slot, bar);
        return;
    }
    if (py >= wi.y && py < wi.y + (uint32_t)CHROME_H)
    {
        int btn = chrome_btn_hit(wi.x, wi.y, wi.w, px, py);
        if (btn == CHROME_BTN_CLOSE)
        {
            /* The terminal is part of the machine, not an app: closing it
             * hides it in the taskbar instead of tearing down the shell.
             * A client app is told first, so it can exit with its window. */
            if ((uint32_t)slot == WM_CONSOLE_ID)
                wm_minimize((uint32_t)slot);
            else
                gui_close_window((uint32_t)slot);
            return;
        }
        if (btn == CHROME_BTN_MIN)
        {
            wm_minimize((uint32_t)slot);
            frame_dirty = 1;
            return;
        }
        /* Bare title bar: raise it and pick it up. */
        wm_raise((uint32_t)slot);
        drag_slot = slot;
        drag_dx = px - wi.x;
        drag_dy = py - wi.y;
        frame_dirty = 1;
        return;
    }
    wm_raise((uint32_t)slot);
    /* A client window's client area belongs to its app: translate to
     * client-local pixels (the space its painters use) and push the event.
     * The server keeps the frame, caption and close button, so the app never
     * implements window management. */
    if (gui_is_client((uint32_t)slot) &&
        px >= wm_client_x(wi.x) && py >= win_client_y(&wi) &&
        px < wm_client_x(wi.x) + wm_client_w(wi.w) &&
        py < win_client_y(&wi) + win_client_h(&wi))
    {
        uint32_t lx = px - wm_client_x(wi.x), ly = py - win_client_y(&wi);
        client_grab = slot;
        gui_send_event((unsigned long)wm_owner((uint32_t)slot), GUI_EV_MOUSE_DOWN,
                       (uint32_t)slot, (lx << 16) | ly, 1u);
        frame_dirty = 1;
        return;
    }
    /* The remaining windows are server-hosted, so a press inside their
     * client area belongs to that app's own controls: translate to
     * client-local pixels (exactly the space their painters use) and hand
     * it over. */
    if (((uint32_t)slot == EXPLORER_WIN_ID || (uint32_t)slot == TRASH_WIN_ID ||
         (uint32_t)slot == EDITOR_WIN_ID || (uint32_t)slot == CALC_WIN_ID ||
         (uint32_t)slot == MINES_WIN_ID || (uint32_t)slot == PAINT_WIN_ID ||
         (uint32_t)slot == SOL_WIN_ID || (uint32_t)slot == CHARMAP_WIN_ID ||
         (uint32_t)slot == BROWSER_WIN_ID) &&
        px >= wm_client_x(wi.x) && py >= win_client_y(&wi) &&
        px < wm_client_x(wi.x) + wm_client_w(wi.w) && py < win_client_y(&wi) + win_client_h(&wi))
    {
        uint32_t lx = px - wm_client_x(wi.x), ly = py - win_client_y(&wi);
        if ((uint32_t)slot == EXPLORER_WIN_ID)
            explorer_click(lx, ly);
        else if ((uint32_t)slot == EDITOR_WIN_ID)
            editor_click(lx, ly);
        else if ((uint32_t)slot == CALC_WIN_ID)
            calc_click(lx, ly);
        else if ((uint32_t)slot == MINES_WIN_ID)
            mines_click(lx, ly);
        else if ((uint32_t)slot == PAINT_WIN_ID)
            paint_click(lx, ly);
        else if ((uint32_t)slot == SOL_WIN_ID)
            sol_board_click(lx, ly);
        else if ((uint32_t)slot == CHARMAP_WIN_ID)
            charmap_click(lx, ly);
        else if ((uint32_t)slot == BROWSER_WIN_ID)
            browser_click(lx, ly);
        else
            trash_click(lx, ly);
    }
    frame_dirty = 1;
}

/* Right press: Minesweeper's flag gesture. Every other window on this
 * desktop ignores it - there is no context menu to open, and 98 itself does
 * nothing on a right click outside one. */
static void gui_mouse_press_right(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    int slot;

    /* Modals and menus own the input: a right press only dismisses an open
     * menu, and cannot reach a window under a dialog. */
    if (mbox_open || run_open)
        return;
    if (open_menu_win >= 0)
    {
        menu_popup_close();
        return;
    }
    slot = wm_hit(px, py);
    if (slot < 0 || wm_get((uint32_t)slot, &wi) != 0)
        return;
    if (gui_is_client((uint32_t)slot))
    {
        if (px < wm_client_x(wi.x) || py < win_client_y(&wi) ||
            px >= wm_client_x(wi.x) + wm_client_w(wi.w) ||
            py >= win_client_y(&wi) + win_client_h(&wi))
            return;
        wm_raise((uint32_t)slot);
        gui_send_event((unsigned long)wm_owner((uint32_t)slot), GUI_EV_MOUSE_DOWN,
                       (uint32_t)slot,
                       ((px - wm_client_x(wi.x)) << 16) |
                           (py - win_client_y(&wi)),
                       2u);
        frame_dirty = 1;
        return;
    }
    if ((uint32_t)slot != MINES_WIN_ID)
        return;
    if (px < wm_client_x(wi.x) || py < win_client_y(&wi) ||
        px >= wm_client_x(wi.x) + wm_client_w(wi.w) ||
        py >= win_client_y(&wi) + win_client_h(&wi))
        return;
    wm_raise((uint32_t)slot);
    mines_click_right(px - wm_client_x(wi.x), py - win_client_y(&wi));
    frame_dirty = 1;
}

/* Confirm the discovered VirtIO input transports (device ID 18). The kernel
 * maps EXACTLY the transport it discovered for each device in its own
 * window at KBD_MMIO_UVA / MOUSE_MMIO_UVA (R1.2), so each is a one-page
 * identity check, not a scan. An absent device maps a read-only zero page,
 * so the probe reads zeros and leaves that pointer NULL. Returns (mouse in
 * *m, kbd in *k); either may be NULL if not found. */
static void gui_find_input(volatile uint32_t **m, volatile uint32_t **k)
{
    volatile uint32_t *mk = (volatile uint32_t *)MOUSE_MMIO_UVA;
    volatile uint32_t *kk = (volatile uint32_t *)KBD_MMIO_UVA;
    *m = (volatile uint32_t *)0;
    *k = (volatile uint32_t *)0;
    if (mk[0] == 0x74726976u && mk[1] == 2u && mk[2] == 18u)
        *m = mk;
    if (kk[0] == 0x74726976u && kk[1] == 2u && kk[2] == 18u)
        *k = kk;
}

/* ---- keyboard event handler ------------------------------------------- */

/* Keys while a window menu is open: arrows move between bars/rows, Enter
 * chooses, Esc closes, a mnemonic letter chooses its row, anything else
 * dismisses the menu and is swallowed (98 does the same). Returns 1 because
 * the menu owns every key while it is up. */
static int gui_menu_key(uint16_t code)
{
    char ch;

    if (open_menu_win < 0)
        return 0;
    if (code == KEY_ESC)
    {
        menu_popup_close();
        return 1;
    }
    if (code == KEY_LEFT || code == KEY_RIGHT)
    {
        int n = (int)menus[open_menu_win].nbars;
        if (n > 0)
        {
            int bar = (open_menu_bar + (code == KEY_LEFT ? n - 1 : 1)) % n;
            menu_popup_open(open_menu_win, bar);
        }
        return 1;
    }
    if (code == KEY_UP || code == KEY_DOWN)
    {
        int nx = menu_item_next(&menus[open_menu_win], (uint32_t)open_menu_bar,
                                open_menu_item, code == KEY_UP ? -1 : 1);
        if (nx >= 0 && nx != open_menu_item)
        {
            open_menu_item = nx;
            frame_dirty = 1;
        }
        return 1;
    }
    if (code == KEY_ENTER || code == 96 /* KEY_KPENTER */ || code == KEY_SPACE)
    {
        menu_popup_activate();
        return 1;
    }
    ch = keycode_to_ascii(code, &kbd_mods);
    if (ch != 0)
    {
        int item = menu_item_mnemonic(&menus[open_menu_win], (uint32_t)open_menu_bar, ch);
        if (item >= 0)
        {
            open_menu_item = item;
            menu_popup_activate();
            return 1;
        }
    }
    menu_popup_close();
    return 1;
}

static void gui_handle_key(uint16_t code, uint32_t value)
{
    int pressed = (value != 0); /* 2 is the Linux input repeat value */
    /* Live-key marker: the only UART proof that the input path
     * (virtio-input -> gui -> console -> tty -> shell) reached userspace, so
     * it must appear once. It used to print per event, which turned every
     * keystroke into a line on the boot terminal; once is what the gate needs
     * and all a dmesg-like log should carry (tools/verify.sh pins it). */
    static int key_announced;
    u_log_once(&key_announced, "GUI: KEY\n");
    update_modifiers(&kbd_mods, code, pressed);

    /* Message box first: it is the topmost modal, so Enter answers OK and
     * Esc answers Cancel (or OK when there is no Cancel). Releases are
     * dropped, exactly as the Run dialog does. */
    if (mbox_open)
    {
        if (!pressed)
            return;
        if (code == KEY_ESC)
            mbox_close(mbox_buttons > 1u ? GUI_MBOX_CANCEL : GUI_MBOX_OK);
        else if (code == KEY_ENTER || code == 96 /* KEY_KPENTER */ || code == KEY_SPACE)
            mbox_close(GUI_MBOX_OK);
        return;
    }

    /* Modal surface: the dialog owns the keyboard while it is open, so a
     * half-typed command can never reach the TTY. Release events are dropped
     * too - there is nothing for the console to un-press. */
    if (run_open)
    {
        if (pressed)
            run_key(code);
        return;
    }

    /* An open window menu owns every key until it closes: a press acts on
     * it and a release is swallowed so the app never sees half a gesture. */
    if (open_menu_win >= 0)
    {
        if (pressed)
            (void)gui_menu_key(code);
        return;
    }

    /* Start menu by keyboard: Ctrl+Esc opens it (the shortcut 98 has always
     * had), the arrows move the highlight, Enter runs the highlighted row and
     * Esc closes it. Without this the menu would be mouse-only, which also
     * meant no QEMU script could ever reach a program in it. */
    if (pressed && kbd_mods.ctrl && code == KEY_ESC)
    {
        start_open = !start_open;
        menu_hover = -1;
        frame_dirty = 1;
        return;
    }
    if (start_open)
    {
        if (!pressed)
            return; /* the menu owns the release events too */
        if (code == KEY_ESC)
        {
            start_open = 0;
            menu_hover = -1;
            frame_dirty = 1;
            return;
        }
        if (code == KEY_UP || code == KEY_DOWN)
        {
            int n = (int)CHROME_MENU_N;
            menu_hover = (menu_hover < 0) ? 0 : (menu_hover + (code == KEY_UP ? n - 1 : 1)) % n;
            frame_dirty = 1;
            return;
        }
        if (code == KEY_ENTER || code == 96 /* KEY_KPENTER */)
        {
            int item = menu_hover;
            start_open = 0;
            menu_hover = -1;
            frame_dirty = 1;
            if (item >= 0)
                start_menu_activate(item);
            return;
        }
        /* Any other key dismisses the menu and still does its normal job. */
        start_open = 0;
        menu_hover = -1;
        frame_dirty = 1;
    }

    /* Alt+letter opens the matching title of the focused window's menu, the
     * other half of 98's menu keyboard model (the arrows then move inside
     * it). Only a window that declared a menu can claim the key; everything
     * else falls through to the shortcuts and the app. */
    if (pressed && kbd_mods.alt && !kbd_mods.ctrl)
    {
        char ach = keycode_to_ascii(code, &kbd_mods);
        int foc = wm_focused();
        wm_info_t fwi;
        if (ach != 0 && ach != ' ' && foc >= 0 && wm_get((uint32_t)foc, &fwi) == 0 &&
            fwi.menubar)
        {
            int bar = menu_bar_mnemonic(&menus[foc], ach);
            if (bar >= 0)
            {
                (void)wm_set_focus(foc);
                menu_popup_open(foc, bar);
                return;
            }
        }
    }

    /* Desktop shortcuts the display server consumes instead of forwarding.
     * Alt+Tab raises the BOTTOM window, which cycles the stack; Alt+F4 closes
     * the active one. Both return without a console event so the shell never
     * sees a stray Ctrl/Alt code it would render as garbage. */
    if (pressed && kbd_mods.alt && code == 15u) /* KEY_TAB */
    {
        uint32_t ids[WM_N];
        if (wm_order(ids, WM_N) > 1)
        {
            wm_raise(ids[0]);
            (void)wm_set_focus((int)ids[0]); /* the raised window takes keys */
            frame_dirty = 1;
        }
        return;
    }
    if (pressed && kbd_mods.alt && code == 62u) /* KEY_F4 */
    {
        /* The focused window is what the user means; fall back to the
         * topmost one when the desktop holds focus. */
        int act = wm_focused();
        if (act < 0)
            act = wm_active();
        if (act >= 0)
        {
            /* Alt+F4 on the terminal hides it; the shell keeps running.
             * A client app is told before its window goes away. */
            if ((uint32_t)act == WM_CONSOLE_ID)
                wm_minimize((uint32_t)act);
            else
                gui_close_window((uint32_t)act);
            frame_dirty = 1;
        }
        return;
    }

    /* A focused client window owns every key event, press and release,
     * because a real control needs both (a held arrow, a mod-click). The
     * server never interprets these keys: the app's own model does. */
    {
        int foc = wm_focused();
        if (foc >= 0 && gui_is_client((uint32_t)foc))
        {
            uint32_t mods = 0;
            if (kbd_mods.shift)
                mods |= KEY_MOD_SHIFT;
            if (kbd_mods.ctrl)
                mods |= KEY_MOD_CTRL;
            if (kbd_mods.alt)
                mods |= KEY_MOD_ALT;
            gui_send_event((unsigned long)wm_owner((uint32_t)foc), GUI_EV_KEY,
                           (uint32_t)foc, (uint32_t)code,
                           (uint32_t)value | (mods << 16));
            return;
        }
    }

    /* A focused server-hosted window owns the keys it understands (arrows
     * move its selection, Enter opens, Backspace goes up, Delete deletes).
     * Anything else falls through to the console below, so the prompt still
     * works while a window holds focus. */
    {
        int foc = wm_focused();
        if (foc >= 0 && pressed && desktop_window_key(foc, code))
            return;
    }

    /* Build modifier flags for IPC message */
    uint32_t mod_flags = 0;
    if (kbd_mods.shift)
        mod_flags |= KEY_MOD_SHIFT;
    if (kbd_mods.ctrl)
        mod_flags |= KEY_MOD_CTRL;
    if (kbd_mods.alt)
        mod_flags |= KEY_MOD_ALT;

    /* Get ASCII character (0 if non-printable) */
    char ch = keycode_to_ascii(code, &kbd_mods);

    /* Forward key event to Console service via IPC */
    gui_send_key_event(code, (uint32_t)(uint8_t)ch, mod_flags, pressed ? 1 : 0);

    /* No local echo: the TTY layer echoes through the console render
     * path at the authoritative cursor. A local echo here races it at
     * a stale cursor (text appears lines above, overwriting output). */
}

/* One input event, routed by TYPE rather than by which transport carried
 * it. Both dev-18 transports are polled through this path, because which
 * one QEMU hands the pointer slot depends on device attach order and on
 * the backend (a virtio-tablet and a virtio-mouse are the same device ID).
 * Deciding here means a pointer attached in either slot still moves the
 * cursor and clicks, and a keyboard in either slot still types: the
 * kernel keeps owning discovery and routing, this server owns meaning. */
static void gui_input_event(const volatile struct virtio_input_event *ev, int *moved)
{
    if (ev->type == EV_REL)
    {
        if (ev->code == REL_X)
            mouse_move(&mouse, (int32_t)ev->value, 0);
        if (ev->code == REL_Y)
            mouse_move(&mouse, 0, (int32_t)ev->value);
        *moved = 1;
        gui_pointer_moved();
    }
    else if (ev->type == EV_ABS)
    {
        /* Absolute pointer (virtio-tablet): the device names the
         * position, so the host cursor maps 1:1 with no grab - what makes
         * the pointer work in a QEMU window and over VNC. */
        if (ev->code == ABS_X || ev->code == ABS_Y)
        {
            mouse_abs(&mouse, ev->code, ev->value);
            *moved = 1;
            gui_pointer_moved();
        }
    }
    else if (ev->type == EV_KEY)
    {
        if (ev->code >= BTN_LEFT && ev->code <= BTN_MIDDLE)
        {
            int was_down = mouse.left;
            int was_right = mouse.right;
            mouse_button(&mouse, ev->code, ev->value != 0);
            /* A fresh left press drives the chrome: taskbar, control
             * buttons, title-bar raise/drag. Releasing drops whatever the
             * press picked up. */
            if (mouse.left && !was_down)
                gui_mouse_press((uint32_t)mouse.x, (uint32_t)mouse.y);
            /* A fresh right press is Minesweeper's flag gesture; no other
             * window on this desktop has a context menu to open. */
            if (mouse.right && !was_right)
                gui_mouse_press_right((uint32_t)mouse.x, (uint32_t)mouse.y);
            if (!mouse.left)
            {
                /* A client that took the press also gets the release, even
                 * if the pointer left its rectangle: a button that never
                 * sees the up event would stay latched. */
                if (was_down && client_grab >= 0)
                {
                    wm_info_t cw;
                    if (wm_get((uint32_t)client_grab, &cw) == 0 &&
                        gui_is_client((uint32_t)client_grab))
                    {
                        int32_t lx = (int32_t)mouse.x - (int32_t)wm_client_x(cw.x);
                        int32_t ly = (int32_t)mouse.y - (int32_t)win_client_y(&cw);
                        if (lx < 0)
                            lx = 0;
                        if (ly < 0)
                            ly = 0;
                        gui_send_event((unsigned long)wm_owner((uint32_t)client_grab),
                                       GUI_EV_MOUSE_UP, (uint32_t)client_grab,
                                       ((uint32_t)lx << 16) | (uint32_t)ly, 1u);
                    }
                    client_grab = -1;
                }
                drag_slot = -1;
                paint_release((uint32_t)mouse.x, (uint32_t)mouse.y);
            }
        }
        else
        {
            gui_handle_key(ev->code, ev->value);
        }
    }
}

/* ---- main entry point -------------------------------------------------- */
void gui_main(void)
{
    u_log_dbg("GUI: thread 10 starting\n");

    /* 1. Bind the Bochs display (fail closed: assign BARs + VBE mode).
     * Without a programmed display there is no desktop to claim, so park
     * before painting and before the "desktop ready" marker. */
    if (!gui_bind_display())
        u_park();

    /* 2. Paint the desktop: flat background, the console window, shortcuts.
     * The console service fills its own client box when it starts. The
     * surface pool starts empty: every client window takes its surface
     * from surf_acquire at create and returns it via gui_surfaces_gc. */
    surf_pool_init(&surf_pool);
    ex_init(&ex);
    desktop_paint();
    desktop_console_create();
    for (uint32_t i = 0; i < (uint32_t)ICON_N; i++) /* bound: ICON_N */
        desktop_icon_paint(i);
    frame_dirty = 1;

    u_puts("GUI: framebuffer initialised\n");

    /* 3. Discover VirtIO input devices */
    volatile uint32_t *kbd_mmio_ptr;
    volatile uint32_t *mouse_mmio_ptr;
    gui_find_input(&mouse_mmio_ptr, &kbd_mmio_ptr);

    /* kbd_ready / mouse_ready are file-scope: the tray's status widgets
     * report exactly these two bindings, so the bar cannot claim a device
     * the server did not bring up. */
    if (kbd_mmio_ptr)
    {
        kbd_ready = virtio_input_init(&kbd_ring, kbd_mmio_ptr, KBD_L1_INDEX);
        if (kbd_ready)
            u_puts("GUI: keyboard ready\n");
        else
            u_puts("GUI: keyboard init failed\n");
    }
    else
    {
        u_puts("GUI: no keyboard transport found\n");
    }

    if (mouse_mmio_ptr)
    {
        mouse_ready = virtio_input_init(&mouse_ring, mouse_mmio_ptr, MOUSE_L1_INDEX);
        if (mouse_ready)
            u_puts("GUI: mouse ready\n");
        else
            u_puts("GUI: mouse init failed\n");
    }
    else
    {
        u_puts("GUI: no mouse transport found\n");
    }

    /* Serial keyboard: the UART0 page is always wired by the kernel, so a
     * serial terminal (or the appliance's local VT) can type even when no
     * virtio-input device exists. */
    serial_kbd_ready = serial_input_init();
    u_log_dbg("GUI: serial input ready\n");

    kbd_modifiers_init(&kbd_mods);
    mouse_init(&mouse);

    /* First frame: client windows from the boot demo may already be queued,
     * but the desktop is visible now even before they arrive. The tray clock
     * is sampled here so the very first frame already carries the time. */
    (void)tray_clock_sync();
    /* Boot evidence: the tray's first sample, or CLOCK_NO_TIME when the RTC
     * page is not there (the gate in clock.h). */
    u_puts("GUI: tray clock ");
    u_puts(tray_clock);
    u_puts("\n");
    frame_dirty = 1;
    gui_present();
    u_puts("GUI: desktop ready\n");

    /* 4. Event loop: WAIT for IRQ notify bits, poll rings */
    for (;;)
    {
        long notify = u_wait();
        int mouse_moved = 0;

        if (notify & SERIAL_IRQ_BIT && serial_kbd_ready)
        {
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            serial_input_drain();
            __asm__ volatile("fence iorw,iorw" ::: "memory");
        }

        if (notify & KBD_IRQ_BIT && kbd_ready)
        {
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            int recycled = 0;
            int queue_error = 0;
            for (;;)
            {
                uint16_t desc_id;
                int state = virtio_input_next(&kbd_ring, 16, &desc_id);
                if (state == 0)
                    break;
                if (state < 0)
                {
                    queue_error = 1;
                    break;
                }
                gui_input_event(&kbd_ring.events[desc_id], &mouse_moved);
                if (!virtio_input_recycle(&kbd_ring, 16, desc_id))
                {
                    queue_error = 1;
                    break;
                }
                recycled++;
            }
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            if (queue_error)
            {
                /* R1.4: the leaf is READ-ONLY, so we cannot write STATUS here
                 * (that store would fault and park us). Just stop polling. */
                kbd_ready = 0;
            }
            else if (recycled)
            {
                virtio_input_notify(&kbd_ring);
            }
            else
            {
                virtio_input_ack(&kbd_ring);
            }
        }

        if (notify & MOUSE_IRQ_BIT && mouse_ready)
        {
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            int recycled = 0;
            int queue_error = 0;
            for (;;)
            {
                uint16_t desc_id;
                int state = virtio_input_next(&mouse_ring, 16, &desc_id);
                if (state == 0)
                    break;
                if (state < 0)
                {
                    queue_error = 1;
                    break;
                }
                gui_input_event(&mouse_ring.events[desc_id], &mouse_moved);
                if (!virtio_input_recycle(&mouse_ring, 16, desc_id))
                {
                    queue_error = 1;
                    break;
                }
                recycled++;
            }
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            if (queue_error)
            {
                /* R1.4: READ-ONLY leaf - no STATUS write (would park us). */
                mouse_ready = 0;
            }
            else if (recycled)
            {
                virtio_input_notify(&mouse_ring);
            }
            else
            {
                virtio_input_ack(&mouse_ring);
            }
        }
        /* Render drain: the console posts FILL/PUTS/CURSOR/SCROLL and the
         * demo client posts WM calls here; neither RECVs (client calls get
         * a reply on the sender's endpoint). WAIT returns instantly while
         * our endpoint has backlog (0x10 = queued); only this thread RECVs
         * ep 10, so one blocking RECV per wake is race-free. */
        if ((unsigned long)notify & 0x10UL)
        {
            uint64_t m[4] = {0, 0, 0, 0};
            unsigned long sender = 0;
            /* Every wire message is at most V2_MSG_MAX (4) words. RECV
             * returns the sender's word count; the zero-filled tail keeps
             * the unused lanes harmless for the shorter tags. */
            if (gui_render_recv(m, &sender) > 0)
                gui_rpc_dispatch(m, sender);
        }

        /* One composite per wake: console paint marked terminal rows, or a
         * window call/raise marked the frame. The composite is always a full
         * recompose into the back frame plus a flip, and the pointer is part
         * of that frame - so motion marks the frame dirty rather than patching
         * the scanout buffer. Every event of this wake is already collapsed
         * into `mouse_moved`, so a burst of motion still costs one composite. */
        if (mouse_moved)
            frame_dirty = 1;
        /* Editor save pump: one `write` command per wake, so a page reaches
         * the shell as a short series of commands instead of one burst. */
        if (editor_save_step())
            frame_dirty = 1;
        /* Tray clock: the kernel's tick hands out CLOCK_IRQ_BIT once a second
         * even while the desktop is idle. Only a changed minute marks the
         * frame dirty, so an idle desktop costs one RTC read per second and
         * no composite. */
        if ((unsigned long)notify & CLOCK_IRQ_BIT)
        {
            if (tray_clock_sync())
                frame_dirty = 1;
        }

        /* A silent paint batch holds its composite until the COMPOSE that
         * ends it; the watchdog releases a batch whose app never finished. */
        if (defer_present && ++defer_quiet > DEFER_QUIET_MAX)
        {
            defer_present = 0;
            defer_quiet = 0;
        }
        if ((frame_dirty || dirty_y0 < dirty_y1) && !defer_present)
        {
            /* A self-test window exists: the frame is building, not showing.
             * The watchdog releases a desktop whose demo never finished, so
             * a broken self-test cannot leave the display frozen. */
            if (selftest_windows == 0)
                gui_present();
            else if (++selftest_quiet > SELFTEST_QUIET_MAX)
                selftest_windows = 0;
        }
    }
}
