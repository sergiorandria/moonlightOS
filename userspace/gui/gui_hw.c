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
#include "chrome_win.h"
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
#include "../lib/moonlight.h"
#include "paint.h"
#include "solitaire.h"
#include "icons.h"
#include "input.h"
#include "pci.h"
#include "rect.h"
#include "readback.h"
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

/* ---- file readback capture ---------------------------------------------- *
 * The display server renders every console glyph, so a file read can be
 * observed in that stream: FILE_READ types `cat -x <path>` (the shell's
 * hex mode between MOONREAD markers, gui/readback.h) and this state
 * watches the shadow grid below for the end marker. Rows the terminal
 * scrolls off the top during a capture are kept in frd_hist (row-stride
 * CONSOLE_GRID_COLS) so a long hex dump still parses whole. The capture
 * times out after a few tray-clock ticks (the loop's 1 Hz wake), so a
 * wedged shell can never hang the requesting app's event. */
static void gui_send_event(unsigned long tid, uint32_t tag, uint32_t a,
                           uint32_t b, uint32_t c);
static char con_grid[CONSOLE_GRID_ROWS][CONSOLE_GRID_COLS];
#define FRD_HIST_ROWS 80u
static char frd_hist[FRD_HIST_ROWS][CONSOLE_GRID_COLS];
static uint8_t frd_buf[GUI_FRD_MAX];
static uint32_t frd_len;
static int frd_active;
static uint32_t frd_hist_rows;
static uint32_t frd_ticks;
static uint32_t frd_win;
static unsigned long frd_owner;

static void frd_finish(uint32_t result)
{
    unsigned long owner = frd_owner;
    uint32_t win = frd_win;
    frd_active = 0;
    if (result != GUI_READ_OK)
        frd_len = 0u;
    if (owner != 0u)
        gui_send_event(owner, GUI_EV_FILEREAD, win, result, frd_len);
}

/* The end marker just landed in the grid: snapshot the live grid after
 * the scrolled-off history and let the parser decode the lot. */
static void frd_scan_finish(void)
{
    uint32_t r, c;
    for (r = 0; r < (uint32_t)CONSOLE_GRID_ROWS && frd_hist_rows < FRD_HIST_ROWS; r++)
    {
        for (c = 0; c < (uint32_t)CONSOLE_GRID_COLS; c++) /* bound: COLS */
            frd_hist[frd_hist_rows][c] = con_grid[r][c];
        frd_hist_rows++;
    }
    {
        int rc = rb_scan(&frd_hist[0][0], frd_hist_rows, (uint32_t)CONSOLE_GRID_COLS,
                         frd_buf, (uint32_t)GUI_FRD_MAX, &frd_len);
        if (rc == 1)
            frd_finish(GUI_READ_OK);
        else if (rc == 0)
            frd_finish(GUI_READ_ERR);
        /* rc < 0 with an end marker present means the decode itself was
         * malformed (odd nibble / over cap): report the error, not a hang. */
        else
            frd_finish(GUI_READ_ERR);
    }
}

/* One tray-clock tick (1 Hz): a capture older than a few ticks failed. */
static void frd_tick(void)
{
    if (frd_active && ++frd_ticks > 4u)
        frd_finish(GUI_READ_ERR);
}

static inline int con_cell_ok(uint32_t col, uint32_t row)
{
    return col < (uint32_t)CONSOLE_GRID_COLS && row < (uint32_t)CONSOLE_GRID_ROWS;
}

static inline uint32_t con_px_x(uint32_t col)
{
    return (uint32_t)col * (uint32_t)FONT_W;
}

static inline uint32_t con_px_y(uint32_t row)
{
    return (uint32_t)row * (uint32_t)FONT_H;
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
    /* The console client is a pool surface like every window's (id 9):
     * writes land in the surface, never the desktop, and frame_dirty
     * recomposites the window over the desktop. Clamping above is to the
     * 640x400 text grid; surf_fill_rect clips again to the live surface,
     * which a shrink may have made smaller than the grid. */
    if (surf_pool_live(&surf_pool, WM_CONSOLE_ID))
        surf_fill_rect(WM_CONSOLE_ID, x, y, x1 - x, y1 - y, rgb);
    /* Shadow grid (readback capture): a fill blanks the cells it covers. */
    {
        uint32_t cx0 = x / FONT_W, cy0 = y / FONT_H;
        uint32_t cx1 = (x1 - 1u) / FONT_W, cy1 = (y1 - 1u) / FONT_H;
        uint32_t cx, cy;
        if (cx1 >= (uint32_t)CONSOLE_GRID_COLS)
            cx1 = (uint32_t)CONSOLE_GRID_COLS - 1u;
        if (cy1 >= (uint32_t)CONSOLE_GRID_ROWS)
            cy1 = (uint32_t)CONSOLE_GRID_ROWS - 1u;
        for (cy = cy0; cy <= cy1; cy++) /* bound: GRID_ROWS */
            for (cx = cx0; cx <= cx1; cx++) /* bound: GRID_COLS */
                con_grid[cy][cx] = ' ';
    }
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
    {
        uint32_t *base = surf_base(WM_CONSOLE_ID);
        uint32_t st = surf_stride(WM_CONSOLE_ID);
        if (base && st >= (uint32_t)CONSOLE_PX_W)
        {
            for (r = 0; r < rows; r++) /* bound: 400 */
            {
                uint32_t *dst = &base[r * st];
                const uint32_t *src = &base[(r + shift) * st];
                for (c = 0; c < (uint32_t)CONSOLE_PX_W; c++) /* bound: 640 */
                    dst[c] = src[c];
            }
        }
    }
    con_fill(0, rows, (uint32_t)CONSOLE_PX_W, shift, con_bg);
    /* Shadow grid: rows scrolled off the top are kept for a running
     * readback capture, the rest shift up with the pixels. */
    {
        uint32_t k, q;
        if (frd_active)
            for (k = 0; k < n && frd_hist_rows < FRD_HIST_ROWS; k++)
            {
                for (q = 0; q < (uint32_t)CONSOLE_GRID_COLS; q++) /* bound: COLS */
                    frd_hist[frd_hist_rows][q] = con_grid[k][q];
                frd_hist_rows++;
            }
        for (k = 0; k + n < (uint32_t)CONSOLE_GRID_ROWS; k++) /* bound: GRID_ROWS */
            for (q = 0; q < (uint32_t)CONSOLE_GRID_COLS; q++) /* bound: COLS */
                con_grid[k][q] = con_grid[k + n][q];
        for (; k < (uint32_t)CONSOLE_GRID_ROWS; k++)
            for (q = 0; q < (uint32_t)CONSOLE_GRID_COLS; q++) /* bound: COLS */
                con_grid[k][q] = ' ';
    }
    frame_dirty = 1;
}

/* One console cell. The cell is bounds-checked once here, so glyph_at's
 * inner loops stay unchecked. The glyph lands in the console surface;
 * frame_dirty (not fb_damage) is the present trigger now that the
 * terminal is a composited window, not a desktop rectangle. */
static void con_glyph(char c, uint32_t col, uint32_t row, uint32_t fg, uint32_t bg)
{
    uint32_t *base;
    uint32_t st;
    if (!con_cell_ok(col, row))
        return;
    base = surf_base(WM_CONSOLE_ID);
    st = surf_stride(WM_CONSOLE_ID);
    if (!base || st == 0u)
        return;
    glyph_at(base, st, con_px_x(col), con_px_y(row), c, fg, bg);
    if (col < (uint32_t)CONSOLE_GRID_COLS && row < (uint32_t)CONSOLE_GRID_ROWS)
        con_grid[row][col] = c;
    if (frd_active && row < (uint32_t)CONSOLE_GRID_ROWS &&
        rb_row_contains(con_grid[row], (uint32_t)CONSOLE_GRID_COLS, RB_END))
        frd_scan_finish();
    frame_dirty = 1;
}

/* Positioned cursor for console CURSOR RPCs (cell coords). Tracks the last
 * position so the old 2px underline is erased first: without that every
 * newline leaves a white ghost. Erase paints the console's own bg. */
static uint32_t last_cur_x = 0xFFFFFFFFu;
static uint32_t last_cur_y = 0xFFFFFFFFu;

static void con_cursor_erase(void)
{
    uint32_t x0, y0, x;
    uint32_t *base;
    uint32_t st;
    if (last_cur_x == 0xFFFFFFFFu)
        return;
    if (!con_cell_ok(last_cur_x, last_cur_y))
    {
        last_cur_x = 0xFFFFFFFFu;
        return;
    }
    base = surf_base(WM_CONSOLE_ID);
    st = surf_stride(WM_CONSOLE_ID);
    if (!base || st == 0u)
    {
        last_cur_x = 0xFFFFFFFFu;
        return;
    }
    x0 = con_px_x(last_cur_x);
    y0 = con_px_y(last_cur_y) + (uint32_t)FONT_H - 2u;
    for (x = 0; x < (uint32_t)FONT_W; x++) /* bound: 8 */
    {
        base[y0 * st + x0 + x] = 0xFF000000u | con_bg;
        base[(y0 + 1u) * st + x0 + x] = 0xFF000000u | con_bg;
    }
    frame_dirty = 1;
    last_cur_x = 0xFFFFFFFFu;
}

static void con_cursor_at(uint32_t col, uint32_t row)
{
    uint32_t x0, y0, x;
    uint32_t *base;
    uint32_t st;
    if (!con_cell_ok(col, row))
        return;
    con_cursor_erase();
    base = surf_base(WM_CONSOLE_ID);
    st = surf_stride(WM_CONSOLE_ID);
    if (!base || st == 0u)
        return;
    x0 = con_px_x(col);
    y0 = con_px_y(row) + (uint32_t)FONT_H - 2u;
    for (x = 0; x < (uint32_t)FONT_W; x++) /* bound: 8 */
    {
        base[y0 * st + x0 + x] = 0xFFFFFFFFu;
        base[(y0 + 1u) * st + x0 + x] = 0xFFFFFFFFu;
    }
    frame_dirty = 1;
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
        {
            wm_restore(s->win);
            gui_send_event((unsigned long)wm_owner(s->win), GUI_EV_PAINT, s->win, 0u, 0u);
        }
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

/* ---- the text clipboard ------------------------------------------------- *
 * One string in the display server, window-agnostic: any window owner may
 * set or get it (the gui_window_rpc ownership check has already passed by
 * the time these run). SET arrives in 16-byte chunks like the message box
 * text (GUI_CLIP_MORE while more follow; the last chunk commits and
 * broadcasts GUI_EV_CLIPBOARD to every client owner). GET answers one
 * 6-byte piece per call with the total length in the reply's top 16 bits,
 * so the caller loops on offset until it holds the whole string. The live
 * buffer is what the console paste (Ctrl+V with no client focused) types. */
static char clip_buf[GUI_CLIP_MAX + 1];
static uint32_t clip_len;
static int clip_pending;
static unsigned long clip_from;
static char clip_stage[GUI_CLIP_MAX + 1];
static uint32_t clip_stage_len;

static void clip_chunk(uint32_t flags, uint64_t lo, uint64_t hi,
                       unsigned long sender, int silent)
{
    uint32_t i;

    if (!clip_pending || clip_from != sender)
    {
        clip_pending = 1;
        clip_from = sender;
        clip_stage_len = 0u;
        clip_stage[0] = '\0';
    }
    for (i = 0; i < 16u; i++) /* bound: 16 wire bytes */
    {
        uint64_t w = (i < 8u) ? lo : hi;
        char c = (char)((w >> (8u * (i & 7u))) & 0xFFu);
        if (c == '\0')
            break;
        if (clip_stage_len < (uint32_t)GUI_CLIP_MAX)
            clip_stage[clip_stage_len++] = c;
    }
    clip_stage[clip_stage_len] = '\0';

    if ((flags & GUI_CLIP_MORE) != 0u)
    {
        window_reply(sender, GUI_R_OK, silent);
        return;
    }
    clip_pending = 0;
    clip_len = clip_stage_len;
    for (i = 0; i <= clip_len; i++) /* bound: GUI_CLIP_MAX+1 */
        clip_buf[i] = clip_stage[i];
    /* Every client owner hears about the change (a full queue drops the
     * notice for that app, which is fine: the text itself is the state). */
    {
        uint32_t id;
        for (id = 0; id < (uint32_t)WM_N; id++) /* bound: WM_N */
            if (gui_is_client(id))
                gui_send_event((unsigned long)wm_owner(id), GUI_EV_CLIPBOARD, 0u, 0u, 0u);
    }
    window_reply(sender, GUI_R_OK, silent);
}

static void clip_get(uint32_t off, unsigned long sender, int silent)
{
    uint64_t v = (uint64_t)clip_len << 48;
    uint32_t i;

    if (off > clip_len)
        off = clip_len;
    for (i = 0; i < 6u && off + i < clip_len; i++) /* bound: 6 */
        v |= (uint64_t)(uint8_t)clip_buf[off + i] << (8u * i);
    window_reply(sender, (long)v, silent);
}

/* ---- file readback (path in, captured bytes out) ------------------------ *
 * The path arrives in CLIP-shaped chunks; the commit types
 * `cat -x <path>` at the console prompt through the ordinary key path and
 * arms the capture (state above, at the console painters). One capture at
 * a time: a second commit while one runs is refused. The typed command
 * scrolls through the user's terminal like any shell command typed for
 * them — visible, and the price of having no read service. */
static char frd_path[64];
static uint32_t frd_path_len;
static int frd_path_pending;
static unsigned long frd_path_from;

static void frd_begin(const char *path, uint32_t win, unsigned long sender)
{
    uint32_t i;
    static const char pre[] = "cat -x ";
    frd_active = 1;
    frd_hist_rows = 0u;
    frd_ticks = 0u;
    frd_len = 0u;
    frd_win = win;
    frd_owner = sender;
    for (i = 0; pre[i] != '\0'; i++) /* bound: 7 */
        gui_send_key_event(0, (uint32_t)(uint8_t)pre[i], 0u, 1u);
    for (i = 0; path[i] != '\0'; i++) /* bound: path cap */
        gui_send_key_event(0, (uint32_t)(uint8_t)path[i], 0u, 1u);
    gui_send_key_event(0, (uint32_t)'\n', 0u, 1u);
}

static void frd_chunk(uint32_t flags, uint64_t lo, uint64_t hi,
                      uint32_t win, unsigned long sender, int silent)
{
    uint32_t i;

    if (frd_active)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    if (!frd_path_pending || frd_path_from != sender)
    {
        frd_path_pending = 1;
        frd_path_from = sender;
        frd_path_len = 0u;
        frd_path[0] = '\0';
    }
    for (i = 0; i < 16u; i++) /* bound: 16 wire bytes */
    {
        uint64_t w = (i < 8u) ? lo : hi;
        char c = (char)((w >> (8u * (i & 7u))) & 0xFFu);
        if (c == '\0')
            break;
        if (frd_path_len < (uint32_t)sizeof(frd_path) - 1u)
            frd_path[frd_path_len++] = c;
    }
    frd_path[frd_path_len] = '\0';

    if ((flags & GUI_CLIP_MORE) != 0u)
    {
        window_reply(sender, GUI_R_OK, silent);
        return;
    }
    frd_path_pending = 0;
    if (frd_path_len == 0u)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    frd_begin(frd_path, win, sender);
    window_reply(sender, GUI_R_OK, silent);
}

static void frd_get(uint32_t off, unsigned long sender, int silent)
{
    uint64_t v = (uint64_t)frd_len << 48;
    uint32_t i;

    if (off > frd_len)
        off = frd_len;
    for (i = 0; i < 6u && off + i < frd_len; i++) /* bound: 6 */
        v |= (uint64_t)frd_buf[off + i] << (8u * i);
    window_reply(sender, (long)v, silent);
}

/* The common file dialog (defined with the other chrome modals below, ahead
 * of the registry table): the RPC points here. */
static int chrome_win_modal_open(void);
static void fdlg_begin(uint32_t mode, uint32_t win, unsigned long sender);
static void fdlg_get(uint32_t off, unsigned long sender, int silent);
static void fdlg_cancel_for(uint32_t win);

/* Tell a window's owner the client size it actually has. The app applies it
 * on receipt, so it can relayout; an event dropped by a slow app is re-sent
 * when the resize gesture ends. The console has no owner app to notify. */
static void gui_resize_notify(uint32_t id)
{
    wm_info_t wi;
    if (id == WM_CONSOLE_ID || wm_get(id, &wi) != 0)
        return;
    gui_send_event((unsigned long)wm_owner(id), GUI_EV_SIZE, id,
                   (wm_client_w(wi.w) << 16) | win_client_h(&wi), 0u);
}

/* Copy the top-left cols x rows overlap between two live surfaces. Strides
 * are taken from the pool, so callers pass the copy size, not geometry. */
static void surf_copy_overlap(uint32_t dst, uint32_t src, uint32_t cols, uint32_t rows)
{
    uint32_t *d = surf_base(dst);
    const uint32_t *s = surf_base(src);
    uint32_t ds = surf_stride(dst);
    uint32_t ss = surf_stride(src);
    uint32_t r, c;
    if (!d || !s || ds == 0u || ss == 0u)
        return;
    if (cols > ds)
        cols = ds;
    if (cols > ss)
        cols = ss;
    for (r = 0; r < rows; r++) /* bound: SURF_MAX_H */
        for (c = 0; c < cols; c++) /* bound: SURF_MAX_W */
            d[r * ds + c] = s[r * ss + c];
}

/* Give a window a new outer rect and reallocate its client surface. The
 * caller has already checked the placement; this owns the RAM side: a new
 * client that does not fit is refused before anything changes, and the old
 * surface is handed back if the compositor rejects the rect. The old
 * pixels are preserved across the reallocation when the temp slot can hold
 * them (the common case): stash them aside, free/alloc, copy the overlap
 * back, and clear only the newly exposed strips — so a Paint drawing, or
 * the console's text, survives a drag. When the temp alloc fails the new
 * client is cleared whole, exactly as a refused preserve must be. Clear
 * colour is the page colour, except the console whose paper is con_bg.
 * Then the owner gets GUI_EV_SIZE. 0 on success, -1 when nothing changed. */
static int gui_window_apply_rect(uint32_t id, uint32_t x, uint32_t y,
                                 uint32_t w, uint32_t h)
{
    wm_info_t wi;
    uint32_t cw, ch, old_w, old_h, clear_rgb;
    int preserved;

    if (wm_get(id, &wi) != 0)
        return -1;
    if (!wm_place_ok_for(id, x, y, w, h))
        return -1;
    cw = wm_client_w(w);
    ch = wm_client_h_menu(h, wi.menubar);
    if (!surf_wh_ok((cw << 16) | ch))
        return -1;
    old_w = surf_pool_w(&surf_pool, id);
    old_h = surf_pool_h(&surf_pool, id);
    if (old_w == 0u || old_h == 0u)
        return -1; /* a client window without a surface is corrupt */
    /* A larger client is checked before the free: the pool must hold it on
     * top of everything else. A smaller one always fits the block it is
     * about to release, so free/alloc never strands the window. */
    if ((uint64_t)cw * (uint64_t)ch > (uint64_t)old_w * (uint64_t)old_h &&
        !surf_pool_fit(&surf_pool, cw, ch))
        return -1;
    clear_rgb = (id == (uint32_t)WM_CONSOLE_ID) ? con_bg : WIN98_CLIENT_BG;
    /* Stash the old pixels in the temp slot before the free. Failure only
     * costs the preserve, never the resize. */
    preserved = surf_pool_alloc(&surf_pool, SURF_TMP_ID, old_w, old_h) == 0;
    if (preserved)
        surf_copy_overlap(SURF_TMP_ID, id, old_w, old_h);
    surf_pool_free(&surf_pool, id);
    if (surf_pool_alloc(&surf_pool, id, cw, ch) != 0)
    {
        if (surf_pool_alloc(&surf_pool, id, old_w, old_h) == 0 && preserved)
            surf_copy_overlap(id, SURF_TMP_ID, old_w, old_h);
        if (preserved)
            surf_pool_free(&surf_pool, SURF_TMP_ID);
        return -1; /* rollback above */
    }
    if (wm_resize(id, x, y, w, h) != 0)
    {
        surf_pool_free(&surf_pool, id);
        if (surf_pool_alloc(&surf_pool, id, old_w, old_h) == 0 && preserved)
            surf_copy_overlap(id, SURF_TMP_ID, old_w, old_h);
        if (preserved)
            surf_pool_free(&surf_pool, SURF_TMP_ID);
        return -1;
    }
    /* A plain resize ends any maximized state (98 unmaximizes on a move);
     * the toggle path re-marks it via wm_commit_maximize when it wants it. */
    (void)wm_set_maximized(id, 0);
    if (preserved)
    {
        uint32_t cols = cw < old_w ? cw : old_w;
        uint32_t rows = ch < old_h ? ch : old_h;
        surf_copy_overlap(id, SURF_TMP_ID, cols, rows);
        surf_pool_free(&surf_pool, SURF_TMP_ID);
        /* Only the newly exposed strips take the clear colour: the right
         * strip (full new height) and the bottom strip (preserved width). */
        if (cw > old_w)
            surf_fill_rect(id, old_w, 0, cw - old_w, ch, clear_rgb);
        if (ch > old_h)
            surf_fill_rect(id, 0, old_h, cols, ch - old_h, clear_rgb);
    }
    else
        surf_fill_rect(id, 0, 0, cw, ch, clear_rgb);
    frame_dirty = 1;
    gui_resize_notify(id);
    if (!preserved)
    {
        /* The resize fell back to a cleared surface: the preserved pixels
         * the app may be relying on (Paint's drawing) are gone, so ask for
         * a full repaint in the WM_PAINT shape, after the size landed. */
        if (id != (uint32_t)WM_CONSOLE_ID)
            gui_send_event((unsigned long)wm_owner(id), GUI_EV_PAINT, id, 0u, 0u);
    }
    return 0;
}

/* WM_RESIZE: the client asks for a new CLIENT size. Clamp it to the frame
 * minimums and the work-area caps, fit the resulting outer rect back inside
 * the frame, then let gui_window_apply_rect own the surface. The reply is
 * the granted client size packed cw<<16|ch, or GUI_R_DENY when the pool
 * cannot grant it (the window keeps its current size). The console takes
 * part like any window now that its client is a pool surface. */
static void gui_window_resize(uint32_t id, uint32_t req_cw, uint32_t req_ch,
                              unsigned long sender, int silent)
{
    wm_info_t wi;
    uint32_t band, cw, ch, x, y, w, h;

    if (wm_get(id, &wi) != 0)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    band = (uint32_t)WM_CHROME_H +
           (wi.menubar ? (uint32_t)CHROME_MENUBAR_H : 0u);
    cw = req_cw;
    if (cw < (uint32_t)WM_MIN_W - 2u * (uint32_t)CHROME_BORDER)
        cw = (uint32_t)WM_MIN_W - 2u * (uint32_t)CHROME_BORDER;
    if (cw > (uint32_t)WM_MAX_W - 2u * (uint32_t)CHROME_BORDER)
        cw = (uint32_t)WM_MAX_W - 2u * (uint32_t)CHROME_BORDER;
    ch = req_ch;
    if (ch < (uint32_t)WM_MIN_H - band)
        ch = (uint32_t)WM_MIN_H - band;
    if (ch > (uint32_t)WM_MAX_H - band)
        ch = (uint32_t)WM_MAX_H - band;
    x = wi.x;
    y = wi.y;
    w = cw + 2u * (uint32_t)CHROME_BORDER;
    h = ch + band;
    if (!wm_fit_rect(&x, &y, w, h) ||
        gui_window_apply_rect(id, x, y, w, h) != 0)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    window_reply(sender, (long)((cw << 16) | ch), silent);
}

/* Maximize toggle: the caption button and caption double-click land here.
 * The target rect is the whole work area (or the saved restore rect);
 * apply_rect owns the surface, and only a granted rect commits the flag,
 * so a pool refusal leaves the window exactly as it was. Returns the new
 * maximized state (1/0), or -1 when nothing changed. */
static int gui_window_toggle_maximize(uint32_t id)
{
    wm_info_t wi;
    uint32_t x, y, w, h;

    if (wm_get(id, &wi) != 0)
        return -1;
    if (wm_maximize_target(id, &x, &y, &w, &h) != 0)
        return -1;
    if (gui_window_apply_rect(id, x, y, w, h) != 0)
        return -1;
    (void)wm_commit_maximize(id, &wi);
    wm_raise(id);
    return wi.maximized ? 0 : 1;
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
        fdlg_cancel_for(id); /* its owner's dialog dies with the window */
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
    else if (tag == GUI_RPC_WM_RESIZE)
    {
        gui_window_resize(id, (uint32_t)(w1 >> 16), (uint32_t)(w1 & 0xFFFFu),
                          sender, silent);
    }
    else if (tag == GUI_RPC_CLIP_SET)
    {
        clip_chunk(w1, gui_rq(m, 16), gui_rq(m, 24), sender, silent);
    }
    else if (tag == GUI_RPC_CLIP_GET)
    {
        clip_get(w1, sender, silent);
    }
    else if (tag == GUI_RPC_FILEDLG)
    {
        if (chrome_win_modal_open())
            window_reply(sender, GUI_R_DENY, silent);
        else
        {
            fdlg_begin(w1 & 0xFFu, id, sender);
            window_reply(sender, GUI_R_OK, silent);
        }
    }
    else if (tag == GUI_RPC_FILEDLG_GET)
    {
        fdlg_get(w1, sender, silent);
    }
    else if (tag == GUI_RPC_FILE_READ)
    {
        frd_chunk(w1, gui_rq(m, 16), gui_rq(m, 24), id, sender, silent);
    }
    else if (tag == GUI_RPC_FILE_READ_GET)
    {
        frd_get(w1, sender, silent);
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
 * and reconstructed at 2x from its 16-colour palette. Doubling by nearest
 * neighbour made every source pixel a hard 2x2 block; instead each output
 * pixel is a fixed 3:1 bilinear blend in RGB. Destination x maps to source
 * x/2 - 1/4, so the sample is 9/16 one palette entry, 3/16 each of its two
 * neighbours and 1/16 the diagonal. The LFB is 32-bit, so the blend may land
 * between palette entries - that is what turns the coarse 400x300 source
 * into a moon that reads photographic at 800x600. Nothing is precomputed:
 * the wall is 60,000 bytes of rodata and no 800x600 buffer ever exists: a
 * wallpaper on this machine must not cost a second framebuffer. Every
 * desktop repaint goes through wall_px(), so an icon erase and the boot
 * paint can never disagree about what the background is. */

/* Palette colour at source pixel (sx,sy), clamped to the image edge: the
 * reconstruction samples one pixel past the border at x=0 and x=799. */
static uint32_t wall_src(int32_t sx, int32_t sy)
{
    uint32_t x = (sx < 0) ? 0u : (uint32_t)sx;
    uint32_t y = (sy < 0) ? 0u : (uint32_t)sy;
    const uint8_t *row;
    uint8_t packed;

    if (x >= (uint32_t)MOON_WALL_W)
        x = (uint32_t)MOON_WALL_W - 1u;
    if (y >= (uint32_t)MOON_WALL_H)
        y = (uint32_t)MOON_WALL_H - 1u;
    row = &moon_wall_px[y * MOON_WALL_ROW_BYTES];
    packed = row[x >> 1];
    return moon_wall_pal[(x & 1u) ? (uint32_t)(packed & 0x0Fu) : (uint32_t)(packed >> 4)];
}

/* Wallpaper pixel at desktop (x,y). Also what a vacated console backing
 * store is replaced with, instead of leaving terminal text on the desktop.
 * R and B ride in one packed lane: the 9+3+3+1 weights sum to 16 and no
 * field can carry into the other, so this is two multiplies per channel
 * pair instead of twelve. */
static uint32_t wall_px(uint32_t x, uint32_t y)
{
    uint32_t sx = x >> 1;
    uint32_t sy = y >> 1;
    int32_t ax = (x & 1u) ? 1 : -1; /* neighbour away from the sample centre */
    int32_t ay = (y & 1u) ? 1 : -1;
    uint32_t c00 = wall_src((int32_t)sx, (int32_t)sy);
    uint32_t c10 = wall_src((int32_t)sx + ax, (int32_t)sy);
    uint32_t c01 = wall_src((int32_t)sx, (int32_t)sy + ay);
    uint32_t c11 = wall_src((int32_t)sx + ax, (int32_t)sy + ay);
    uint32_t rb = ((c00 & 0x00FF00FFu) * 9u + (c10 & 0x00FF00FFu) * 3u +
                   (c01 & 0x00FF00FFu) * 3u + (c11 & 0x00FF00FFu) + 0x00080008u) >> 4;
    uint32_t g = (((c00 >> 8) & 0xFFu) * 9u + ((c10 >> 8) & 0xFFu) * 3u +
                  ((c01 >> 8) & 0xFFu) * 3u + ((c11 >> 8) & 0xFFu) + 8u) >> 4;

    return 0xFF000000u | (rb & 0x00FF00FFu) | ((g & 0xFFu) << 8);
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
 * real WM window now (id 9) with the same chrome, focus, drag policy and
 * pool surface as every application:
 *
 *  - its client is a 640x400 pool surface (surf_acquire at create), painted
 *    by the con_* painters above and composited by lfb_window() like any
 *    app's, so moving/resizing/maximizing it needs no special case: the
 *    generic resize path preserves its pixels across the reallocation.
 *  - the text grid stays 640x400 cells whatever the window grows to; the
 *    extra client area is the resized surface's clear colour (con_bg,
 *    applied by gui_window_apply_rect for this id). */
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
    /* The pool is empty this early in boot, so the 640x400 surface fits the
     * first segment; if it ever did not, the window still opens and
     * lfb_window paints the face-grey body with no client blit. */
    if (surf_acquire(WM_CONSOLE_ID, (uint32_t)CONSOLE_PX_W, (uint32_t)CONSOLE_PX_H) == 0)
        surf_fill_rect(WM_CONSOLE_ID, 0, 0, (uint32_t)CONSOLE_PX_W,
                       (uint32_t)CONSOLE_PX_H, con_bg);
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

/* The live modifier state the key handlers read. Declared up here (rather
 * than beside the editor, which is where it started) because the Calculator
 * takes plain characters and its handler lives above the editor section. */
static kbd_modifiers_t kbd_mods;

/* ---- opening windows: launch only ------------------------------------ *
 * Every app is a standalone ELF (apps/<name>, initrd 12-19 in every
 * shipped image). The desktop spawns it into a compartment and the app
 * creates and owns its window through the client ABI; the server keeps
 * only the registry row. There is no server-hosted fallback panel: the
 * shared model headers (gui/calc.h, gui/mines.h, ...) stay authoritative
 * for geometry because the apps include them, but paint, input and
 * state for each window live in the app compartment. A launch that
 * fails (custom image without the ELF, no free compartment) is reported
 * with a message box rather than a second-class hosted window. */
static void gui_mbox_show(const char *text)
{
    uint32_t i = 0;
    if (mbox_open)
        return; /* one box at a time; a second failure stays log-only */
    while (text[i] != '\0' && i < (uint32_t)CHROME_MBOX_TEXT_MAX) /* bound: CHROME_MBOX_TEXT_MAX */
    {
        mbox_text[i] = text[i];
        i++;
    }
    mbox_text[i] = '\0';
    mbox_len = i;
    mbox_pending = 0;
    mbox_win = 0;
    mbox_owner = 0; /* server-owned box: mbox_close sends no event */
    mbox_buttons = 1u;
    mbox_open = 1;
    frame_dirty = 1;
}

/* Tell the user an app did not start. The name is a string literal at
 * every call site; the second line names the two failure causes (image
 * built without the ELF, no free compartment) in one short sentence. */
static void desktop_launch_failed(const char *name)
{
    char buf[80];
    uint32_t n = 0, i;
    const char *suffix = " could not start.\nImage missing or no app slot free.";
    for (i = 0; name[i] != '\0' && n + 1u < (uint32_t)sizeof(buf); i++) /* bound: sizeof buf */
        buf[n++] = name[i];
    for (i = 0; suffix[i] != '\0' && n + 1u < (uint32_t)sizeof(buf); i++) /* bound: sizeof buf */
        buf[n++] = suffix[i];
    buf[n] = '\0';
    gui_mbox_show(buf);
}

/* File System and Trash are one app (apps/files): one compartment, one
 * model, two windows. The desktop asks for a role; the app creates that
 * window or raises it. */
static void desktop_open_files(uint32_t role)
{
    app_slot_t *s = &app_slots[APP_FILES];
    if (app_launch(s) == 0)
    {
        gui_send_event((unsigned long)s->tid, GUI_EV_OPEN, role, 0u, 0u);
        return;
    }
    desktop_launch_failed(role == EX_ROLE_TRASH ? "Trash" : "File System");
}

static void desktop_open_explorer(void)
{
    desktop_open_files(EX_ROLE_FILES);
}

static void desktop_open_trash(void)
{
    desktop_open_files(EX_ROLE_TRASH);
}

static void desktop_open_calc(void)
{
    if (app_launch(&app_slots[APP_CALC]) != 0)
        desktop_launch_failed("Calculator");
}

static void desktop_open_mines(void)
{
    if (app_launch(&app_slots[APP_MINES]) != 0)
        desktop_launch_failed("Minesweeper");
}

static void desktop_open_paint(void)
{
    if (app_launch(&app_slots[APP_PAINT]) != 0)
        desktop_launch_failed("Paint");
}

static void desktop_open_solitaire(void)
{
    if (app_launch(&app_slots[APP_SOL]) != 0)
        desktop_launch_failed("Solitaire");
}

static void desktop_open_charmap(void)
{
    if (app_launch(&app_slots[APP_CHARMAP]) != 0)
        desktop_launch_failed("Character Map");
}

static void desktop_open_browser(void)
{
    if (app_launch(&app_slots[APP_BROWSER]) != 0)
        desktop_launch_failed("Browser");
}

static void desktop_open_editor(void)
{
    if (app_launch(&app_slots[APP_EDITOR]) != 0)
        desktop_launch_failed("Editor");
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

/* Focused caption band: 98's navy -> #1084D0 ramp, one column at a time.
 * Only the active band ramps; an unfocused window paints the flat grey
 * directly. chrome_title_rgb() owns the arithmetic, so tests/test_gui.c can
 * pin the endpoints and the midpoint. */
static void lfb_title_band(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t c;
    for (c = 0; c < w; c++) /* bound: FB_WIDTH */
        lfb_fill(x + c, y, 1u, h, chrome_title_rgb(c, w));
}

/* Windows 98 relief: a 2px bevel. Raised is white then #DFDFDF on the top
 * and left, #808080 then black on the bottom and right; sunken swaps the
 * pairs. That is the whole of 98's 3D vocabulary; the only ramp in the
 * skin is the focused caption above. */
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
 * `maximized` swaps the square glyph for the two-square restore glyph. A
 * background window's buttons look identical - in 98 only the caption band
 * changes colour - so focus needs no say here. */
static void lfb_button(uint32_t bx, uint32_t by, int which, int maximized)
{
    uint32_t r;
    uint32_t ink = WIN98_TEXT;
    lfb_fill(bx, by, (uint32_t)CHROME_BTN, (uint32_t)CHROME_BTN, WIN98_FACE);
    lfb_bevel(bx, by, (uint32_t)CHROME_BTN, (uint32_t)CHROME_BTN, 1);
    if (which == CHROME_BTN_CLOSE)
    {
        /* Close: two 1px diagonals, eight pixels long, inset 5px. */
        for (r = 0; r < 7u; r++) /* bound: 7 */
        {
            lfb_fill(bx + 5u + r, by + 5u + r, 1u, 1u, ink);
            lfb_fill(bx + 11u - r, by + 5u + r, 1u, 1u, ink);
        }
    }
    else if (which == CHROME_BTN_MAX)
    {
        if (!maximized)
        {
            /* Maximize: a square with the thick top edge 98 draws. */
            lfb_fill(bx + 5u, by + 5u, 8u, 2u, ink);
            lfb_fill(bx + 5u, by + 12u, 8u, 1u, ink);
            lfb_fill(bx + 5u, by + 6u, 1u, 6u, ink);
            lfb_fill(bx + 12u, by + 6u, 1u, 6u, ink);
        }
        else
        {
            /* Restore: two overlapping squares, back one up-right. */
            lfb_fill(bx + 6u, by + 4u, 8u, 2u, ink);
            lfb_fill(bx + 13u, by + 5u, 1u, 5u, ink);
            lfb_fill(bx + 4u, by + 8u, 8u, 2u, ink);
            lfb_fill(bx + 4u, by + 13u, 8u, 1u, ink);
            lfb_fill(bx + 4u, by + 9u, 1u, 4u, ink);
            lfb_fill(bx + 11u, by + 9u, 1u, 4u, ink);
        }
    }
    else
    {
        /* Minimize: a short bar sitting on the bottom of the face. */
        lfb_fill(bx + 5u, by + 11u, 7u, 2u, ink);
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
 * caption between the side borders (navy ramp when focused, flat grey when
 * not), the caption buttons, then the client surface inside a 1px sunken
 * line. */
static void lfb_window(const wm_info_t *wi, int active)
{
    uint32_t cw = wm_client_w(wi->w);
    uint32_t ch = win_client_h(wi);
    uint32_t cx = wm_client_x(wi->x);
    uint32_t cy = win_client_y(wi);
    /* Every window's client is its pool surface, the console included:
     * same stride/bounds arithmetic for all. A missing surface (only the
     * boot-time console alloc can fail) leaves the face-grey body. */
    const uint32_t *src = surf_base(wi->id);
    uint32_t st = surf_stride(wi->id);
    uint32_t r, c;
    uint32_t tx = wi->x + (uint32_t)CHROME_BORDER;
    uint32_t tw = wi->w - 2u * (uint32_t)CHROME_BORDER;

    lfb_fill(wi->x, wi->y, wi->w, wi->h, WIN98_FACE);
    lfb_bevel(wi->x, wi->y, wi->w, wi->h, 1);
    /* 98 sets the caption 2px below the top edge rather than centring it,
     * which is what keeps the look once the bar is taller than 18px. */
    if (active)
        lfb_title_band(tx, wi->y + 1u, tw, (uint32_t)CHROME_H - 1u);
    else
        lfb_fill(tx, wi->y + 1u, tw, (uint32_t)CHROME_H - 1u, WIN98_TITLE_IN);
    ink_text((uint32_t *)lfb, FB_WIDTH, tx + (uint32_t)CHROME_TITLE_INSET, wi->y + 3u, wi->title,
             chrome_title_chars(wi->w), active ? WIN98_TITLE_FG : WIN98_TITLE_FG_IN, 1);
    for (r = 0; r < (uint32_t)CHROME_BTN_COUNT; r++) /* bound: 3 */
        lfb_button(chrome_btn_x(wi->x, wi->w, r), chrome_btn_y(wi->y), (int)r,
                   wi->maximized);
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
    if (src && st >= cw)
        for (r = 0; r < ch; r++) /* bound: CHROME_WORK_H */
            for (c = 0; c < cw; c++) /* bound: FB_WIDTH */
                lfb[(cy + r) * FB_WIDTH + (cx + c)] = src[r * st + c];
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
    lfb_title_band(x + 1u, y + 1u, (uint32_t)CHROME_MBOX_W - 2u,
                   (uint32_t)CHROME_H - 2u);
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
/* Frame-border resize: -1 when idle, else the slot being resized and the
 * edge bits (WM_EDGE_*) the press grabbed. A resize takes priority over a
 * caption drag, so the side bands work even beside the title. */
static int resize_slot = -1;
static int resize_edge;
/* Caption double-click: the last bare-caption press (slot, point, RTC time).
 * A second press on the same caption within GUI_DBLCLICK_NS toggles
 * maximize; a real drag clears it, so two separate grabs of the title bar
 * never read as a double-click. */
#define GUI_DBLCLICK_NS 500000000ULL
static int cap_last_slot = -1;
static uint32_t cap_last_x, cap_last_y;
static uint64_t cap_last_ns;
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

/* Start menu: a grey panel under a ramped title band, one band per row, and
 * a grey footer with the dismissal hint. The hover fill comes from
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
    lfb_title_band(px + 1u, py + 1u, (uint32_t)CHROME_PANEL_W - 2u,
                   (uint32_t)CHROME_PANEL_HEAD - 2u);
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
    lfb_title_band(x + 1u, y + 1u, (uint32_t)CHROME_RUN_W - 2u, (uint32_t)CHROME_H - 2u);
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

/* Desktop-layer pixel for a fully composed frame. The console's pixels
 * live in its own surface now, so the desktop rectangle at its home rect
 * is plain wallpaper again — no substitution case remains. */
static uint32_t desktop_px(uint32_t x, uint32_t y)
{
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
/* ---- chrome-owned modal windows: the registry ------------------------- *
 * Server-owned dialogs (message box, Run dialog, future file dialogs) are
 * not WM windows: they have no surface, no z-order slot and no owner app.
 * What they share is a lifecycle the input paths must respect — while one
 * is open it paints last, swallows presses and keys, and blocks input to
 * everything below it. That lifecycle is this table, so adding a modal is
 * one descriptor (open test + paint + press + key), not another branch
 * scattered through gui_mouse_press/gui_handle_key.
 *
 * Order is paint order (bottom first); input scans it topmost-first, so
 * the LAST open entry wins, exactly as the hand-written branches did.
 * `over_taskbar` marks the entries that also swallow taskbar presses (the
 * message box): they are dispatched before the taskbar hit test, the rest
 * after it (the Run dialog still lets the taskbar work). The Start panel
 * and window-menu popups are deliberately not here: they are non-modal
 * overlays coupled to the taskbar/menu state, not dialogs. */

static int mbox_is_open(void) { return mbox_open; }
static int run_is_open(void) { return run_open; }

static int mbox_press(uint32_t px, uint32_t py)
{
    int b = chrome_mbox_btn_hit(px, py, mbox_buttons);
    if (b == (int)CHROME_MBOX_BTN_OK)
        mbox_close(GUI_MBOX_OK);
    else if (b == (int)CHROME_MBOX_BTN_CANCEL)
        mbox_close(GUI_MBOX_CANCEL);
    return 1; /* modal: any other press is swallowed here too */
}

static int mbox_key(uint16_t code, int pressed)
{
    if (!pressed)
        return 1; /* releases are dropped, as the Run dialog does */
    if (code == KEY_ESC)
        mbox_close(mbox_buttons > 1u ? GUI_MBOX_CANCEL : GUI_MBOX_OK);
    else if (code == KEY_ENTER || code == 96 /* KEY_KPENTER */ || code == KEY_SPACE)
        mbox_close(GUI_MBOX_OK);
    return 1;
}

static int run_press(uint32_t px, uint32_t py)
{
    if (chrome_run_btn_hit(px, py) == (int)CHROME_RUN_BTN_OK)
        run_submit();
    else
        run_close();
    return 1;
}

static int run_key_wrap(uint16_t code, int pressed)
{
    if (pressed)
        run_key(code);
    return 1;
}

/* ---- common file dialog (open/save) ------------------------------------- *
 * A registry modal over the fixed explorer tree: the current folder's live
 * children, a name field, Up navigation and Accept/Cancel. Clicking a
 * folder navigates into it; clicking a file selects it into the field;
 * typing edits the field; Enter (or Accept) resolves the field against the
 * folder — a bare name becomes <folder>/<name>, a name with a '/' is taken
 * as typed. Open mode accepts only names that resolve to a live file here
 * (Enter on a selected folder navigates instead); Save accepts any name.
 * The answer is GUI_EV_FILEDLG to the owner, the path fetched afterwards
 * with GUI_RPC_FILEDLG_GET. There is no directory reading behind this: the
 * tree is the same fixed table File System shows, which is also all an
 * app could do with a name today (Editor saves by name through the
 * console; nothing here reads file contents back). */

static ex_state_t fdlg_ex;
static int fdlg_open_flag;
static uint32_t fdlg_mode = GUI_FDLG_OPEN;
static uint32_t fdlg_win;
static unsigned long fdlg_owner;
static char fdlg_name[CHROME_FDLG_NAME_MAX + 1];
static uint32_t fdlg_len;
static int fdlg_sel = -1;
static char fdlg_result[128];
static uint32_t fdlg_result_len;

static void fdlg_begin(uint32_t mode, uint32_t win, unsigned long sender)
{
    ex_init(&fdlg_ex);
    fdlg_mode = mode == GUI_FDLG_SAVE ? GUI_FDLG_SAVE : GUI_FDLG_OPEN;
    fdlg_win = win;
    fdlg_owner = sender;
    fdlg_len = 0u;
    fdlg_name[0] = '\0';
    fdlg_sel = -1;
    fdlg_result_len = 0u;
    fdlg_result[0] = '\0';
    fdlg_open_flag = 1;
    frame_dirty = 1;
}

static int fdlg_is_open(void) { return fdlg_open_flag; }

static void fdlg_close(uint32_t result)
{
    unsigned long owner = fdlg_owner;
    uint32_t win = fdlg_win;
    if (!fdlg_open_flag)
        return;
    fdlg_open_flag = 0;
    frame_dirty = 1;
    if (owner != 0u)
        gui_send_event(owner, GUI_EV_FILEDLG, win, result, 0u);
}

/* The owning window died while its dialog was up: close with no event. */
static void fdlg_cancel_for(uint32_t win)
{
    if (fdlg_open_flag && fdlg_win == win)
    {
        fdlg_open_flag = 0;
        frame_dirty = 1;
    }
}

static void fdlg_get(uint32_t off, unsigned long sender, int silent)
{
    uint64_t v = (uint64_t)fdlg_result_len << 48;
    uint32_t i;

    if (off > fdlg_result_len)
        off = fdlg_result_len;
    for (i = 0; i < 6u && off + i < fdlg_result_len; i++) /* bound: 6 */
        v |= (uint64_t)(uint8_t)fdlg_result[off + i] << (8u * i);
    window_reply(sender, (long)v, silent);
}

static void fdlg_set_field(const char *s)
{
    uint32_t n = 0;
    while (s[n] != '\0' && n < (uint32_t)CHROME_FDLG_NAME_MAX) /* bound: NAME_MAX */
        n++;
    for (fdlg_len = 0; fdlg_len < n; fdlg_len++) /* bound: NAME_MAX */
        fdlg_name[fdlg_len] = s[fdlg_len];
    fdlg_name[fdlg_len] = '\0';
}

/* Resolve the field/selction into fdlg_result. 1 = acceptable (the caller
 * closes OK), 0 = not yet (folder navigation may have happened). */
static int fdlg_accept(void)
{
    char chosen[CHROME_FDLG_NAME_MAX + 1];
    uint32_t n = 0, i, count;
    uint32_t sel_id = EX_NONE;

    count = ex_child_count(&fdlg_ex, fdlg_ex.folder);
    if (fdlg_sel >= 0 && (uint32_t)fdlg_sel < count)
        sel_id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, (uint32_t)fdlg_sel);

    /* Enter on a selected folder navigates into it (open mode idiom),
     * unless the user typed a different name over it. */
    if (sel_id != (uint32_t)EX_NONE && ex_is_folder(sel_id))
    {
        const char *nm = ex_name(sel_id);
        uint32_t k = 0;
        int match = 1;
        while (k < fdlg_len && nm[k] != '\0')
        {
            if (nm[k] != fdlg_name[k])
                match = 0;
            k++;
        }
        if (nm[k] != '\0')
            match = 0;
        if (fdlg_len == 0u || match)
        {
            ex_goto(&fdlg_ex, sel_id);
            fdlg_sel = -1;
            fdlg_set_field("");
            frame_dirty = 1;
            return 0;
        }
    }

    if (fdlg_len > 0u)
    {
        for (i = 0; i < fdlg_len; i++) /* bound: NAME_MAX */
            chosen[n++] = fdlg_name[i];
    }
    else if (sel_id != (uint32_t)EX_NONE && !ex_is_folder(sel_id))
    {
        const char *nm = ex_name(sel_id);
        while (nm[n] != '\0' && n < (uint32_t)CHROME_FDLG_NAME_MAX) /* bound: NAME_MAX */
            n++;
        for (i = 0; i < n; i++) /* bound: NAME_MAX */
            chosen[i] = nm[i];
    }
    if (n == 0u)
        return 0;
    chosen[n] = '\0';

    if (fdlg_mode == GUI_FDLG_OPEN && chosen[0] != '/')
    {
        /* A relative name must be a live file in this folder. An absolute
         * path is taken as typed: the dialog's tree is the fixed explorer
         * table, while real files live in the shell's table, and the
         * readback capture surfaces the shell's own verdict. */
        const char *base = chosen;
        const char *p = chosen;
        uint32_t r;
        int found = 0;
        while (*p != '\0')
        {
            if (*p == '/')
                base = p + 1;
            p++;
        }
        for (r = 0; r < count; r++) /* bound: folder children */
        {
            uint32_t id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, r);
            const char *nm = ex_name(id);
            uint32_t k = 0;
            if (ex_is_folder(id))
                continue;
            while (nm[k] != '\0' && base[k] != '\0' && nm[k] == base[k])
                k++;
            if (nm[k] == '\0' && base[k] == '\0')
            {
                found = 1;
                break;
            }
        }
        if (!found)
            return 0;
    }

    /* Build the result path: a leading '/' is taken as typed. */
    fdlg_result_len = 0u;
    if (chosen[0] != '/')
    {
        char path[64];
        ex_path(&fdlg_ex, path, (uint32_t)sizeof(path));
        for (i = 0; path[i] != '\0' && fdlg_result_len < sizeof(fdlg_result) - 1u; i++)
            fdlg_result[fdlg_result_len++] = path[i]; /* bound: result cap */
        if (fdlg_result_len > 0u && fdlg_result[fdlg_result_len - 1u] != '/' &&
            fdlg_result_len < sizeof(fdlg_result) - 1u)
            fdlg_result[fdlg_result_len++] = '/';
    }
    for (i = 0; chosen[i] != '\0' && fdlg_result_len < sizeof(fdlg_result) - 1u; i++)
        fdlg_result[fdlg_result_len++] = chosen[i]; /* bound: result cap */
    fdlg_result[fdlg_result_len] = '\0';
    return fdlg_result_len > 0u;
}

static void fdlg_try_accept(void)
{
    if (fdlg_accept())
        fdlg_close(GUI_FDLG_OK);
    frame_dirty = 1;
}

static void lfb_fdlg(void)
{
    uint32_t x = chrome_fdlg_x(), y = chrome_fdlg_y();
    uint32_t lx = chrome_fdlg_list_x(), ly = chrome_fdlg_list_y();
    uint32_t lw = chrome_fdlg_list_w(), lh = chrome_fdlg_list_h();
    uint32_t fy = chrome_fdlg_field_y(), by = chrome_fdlg_btn_y();
    uint32_t count = ex_child_count(&fdlg_ex, fdlg_ex.folder);
    uint32_t r;

    lfb_fill(x, y, (uint32_t)CHROME_FDLG_W, (uint32_t)CHROME_FDLG_H, WIN98_FACE);
    lfb_title_band(x + 1u, y + 1u, (uint32_t)CHROME_FDLG_W - 2u, (uint32_t)CHROME_H - 2u);
    if (fdlg_mode == GUI_FDLG_SAVE)
        ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, "Save As", 7u, WIN98_TITLE_FG, 1);
    else
        ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, "Open", 4u, WIN98_TITLE_FG, 1);

    /* Folder list: sunken white box, one 20px row per live child. */
    lfb_fill(lx, ly, lw, lh, WIN98_CLIENT_BG);
    lfb_bevel(lx, ly, lw, lh, 0);
    for (r = 0; r < count && r < (uint32_t)CHROME_FDLG_ROWS; r++) /* bound: FDLG_ROWS */
    {
        uint32_t id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, r);
        uint32_t ry = ly + r * CHROME_FDLG_ROW_H;
        const char *nm = ex_name(id);
        const char *tp = ex_type_name(id);
        uint32_t tl = 0, ty2 = 0;
        int sel = (int)r == fdlg_sel;
        if (sel)
            lfb_fill(lx + 1u, ry + 1u, lw - 2u, CHROME_FDLG_ROW_H - 2u, WIN98_SELECT);
        while (nm[tl] != '\0' && tl < 24u) /* bound: 24 */
            tl++;
        while (tp[ty2] != '\0' && ty2 < 12u) /* bound: 12 */
            ty2++;
        ink_text((uint32_t *)lfb, FB_WIDTH, lx + 6u, ry + 2u, nm, tl,
                 sel ? WIN98_SELECT_FG : WIN98_TEXT, 0);
        ink_text((uint32_t *)lfb, FB_WIDTH, lx + 240u, ry + 2u, tp, ty2,
                 sel ? WIN98_SELECT_FG : WIN98_TEXT, 0);
    }

    /* Up button + "Name:" label + sunken field with caret. */
    lfb_fill(chrome_fdlg_up_x(), fy, CHROME_FDLG_UP_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
    lfb_bevel(chrome_fdlg_up_x(), fy, CHROME_FDLG_UP_W, (uint32_t)CHROME_RUN_BTN_H, 1);
    ink_text((uint32_t *)lfb, FB_WIDTH, chrome_fdlg_up_x() + 12u, fy + 3u, "Up", 2u, WIN98_TEXT, 0);
    ink_text((uint32_t *)lfb, FB_WIDTH, chrome_fdlg_up_x() + CHROME_FDLG_UP_W + 6u, fy + 3u,
             "Name:", 5u, WIN98_TEXT, 0);
    lfb_fill(chrome_fdlg_field_x(), fy, chrome_fdlg_field_w(), (uint32_t)CHROME_RUN_BTN_H,
             WIN98_CLIENT_BG);
    lfb_bevel(chrome_fdlg_field_x(), fy, chrome_fdlg_field_w(), (uint32_t)CHROME_RUN_BTN_H, 0);
    ink_text((uint32_t *)lfb, FB_WIDTH, chrome_fdlg_field_x() + 4u, fy + 3u, fdlg_name, fdlg_len,
             WIN98_TEXT, 0);
    lfb_fill(chrome_fdlg_field_x() + 4u + ui_text_w(fdlg_name), fy + 3u, 1u,
             (uint32_t)CHROME_RUN_BTN_H - 6u, WIN98_TEXT);

    for (r = 0; r < (uint32_t)CHROME_FDLG_BTN_COUNT; r++) /* bound: 2 */
    {
        uint32_t bx = chrome_fdlg_btn_x(r);
        const char *label = (r == (uint32_t)CHROME_FDLG_BTN_ACCEPT)
                                ? (fdlg_mode == GUI_FDLG_SAVE ? "Save" : "Open")
                                : "Cancel";
        uint32_t lw2 = ui_text_w(label);
        lfb_fill(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
        lfb_bevel(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, 1);
        ink_text((uint32_t *)lfb, FB_WIDTH, bx + ((uint32_t)CHROME_RUN_BTN_W - lw2) / 2u,
                 by + chrome_text_y((uint32_t)CHROME_RUN_BTN_H, (uint32_t)FONT_H), label, 6u,
                 WIN98_TEXT, 0);
    }
    lfb_bevel(x, y, (uint32_t)CHROME_FDLG_W, (uint32_t)CHROME_FDLG_H, 1);
}

static int fdlg_press(uint32_t px, uint32_t py)
{
    int b = chrome_fdlg_btn_hit(px, py);
    if (b == CHROME_FDLG_BTN_ACCEPT)
    {
        fdlg_try_accept();
        return 1;
    }
    if (b == CHROME_FDLG_BTN_CANCEL)
    {
        fdlg_close(GUI_FDLG_CANCEL);
        return 1;
    }
    if (chrome_fdlg_up_hit(px, py))
    {
        if (ex_can_up(&fdlg_ex))
        {
            ex_up(&fdlg_ex);
            fdlg_sel = -1;
            frame_dirty = 1;
        }
        return 1;
    }
    {
        int r = chrome_fdlg_row_at(py, ex_child_count(&fdlg_ex, fdlg_ex.folder));
        if (r >= 0)
        {
            uint32_t id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, (uint32_t)r);
            if (ex_is_folder(id))
            {
                ex_goto(&fdlg_ex, id);
                fdlg_sel = -1;
                fdlg_set_field("");
            }
            else
            {
                fdlg_sel = r;
                fdlg_set_field(ex_name(id));
            }
            frame_dirty = 1;
        }
    }
    return 1; /* modal: presses elsewhere in the dialog are swallowed */
}

static int fdlg_key(uint16_t code, int pressed)
{
    char ch;
    if (!pressed)
        return 1;
    if (code == KEY_ESC)
    {
        fdlg_close(GUI_FDLG_CANCEL);
        return 1;
    }
    if (code == KEY_ENTER || code == 96u /* KEY_KPENTER */)
    {
        fdlg_try_accept();
        return 1;
    }
    if (code == KEY_BACKSPACE)
    {
        if (fdlg_len > 0u)
            fdlg_name[--fdlg_len] = '\0';
        frame_dirty = 1;
        return 1;
    }
    if (code == KEY_UP || code == KEY_DOWN)
    {
        uint32_t count = ex_child_count(&fdlg_ex, fdlg_ex.folder);
        if (count > 0u)
        {
            int sel = fdlg_sel;
            if (code == KEY_DOWN)
                sel = sel < 0 ? 0 : (sel + 1 < (int)count ? sel + 1 : (int)count - 1);
            else
                sel = sel < 0 ? (int)count - 1 : (sel > 0 ? sel - 1 : 0);
            fdlg_sel = sel;
            fdlg_set_field(ex_name(ex_child_nth(&fdlg_ex, fdlg_ex.folder, (uint32_t)sel)));
            frame_dirty = 1;
        }
        return 1;
    }
    if (kbd_mods.ctrl)
        return 1;
    ch = keycode_to_ascii(code, &kbd_mods);
    if (ch < ' ' || ch >= 0x7F || fdlg_len >= (uint32_t)CHROME_FDLG_NAME_MAX)
        return 1;
    fdlg_name[fdlg_len++] = ch;
    fdlg_name[fdlg_len] = '\0';
    frame_dirty = 1;
    return 1;
}

static const chrome_win_t chrome_wins[] = {
    {"run", run_is_open, lfb_run_dialog, run_press, run_key_wrap, 0},
    {"message", mbox_is_open, lfb_mbox, mbox_press, mbox_key, 1},
    {"filedlg", fdlg_is_open, lfb_fdlg, fdlg_press, fdlg_key, 1},
};
#define CHROME_WIN_N (sizeof(chrome_wins) / sizeof(chrome_wins[0]))

/* The topmost open modal, or NULL (selection logic: chrome_win.h). */
static const chrome_win_t *chrome_win_active(void)
{
    int i = chrome_win_pick(chrome_wins, CHROME_WIN_N, CHROME_WIN_ANY);
    return i >= 0 ? &chrome_wins[i] : 0;
}

static int chrome_win_modal_open(void)
{
    return chrome_win_active() != 0;
}

/* Press dispatch. over_taskbar_only != 0 asks the pick for an over-taskbar
 * entry (the pre-taskbar call); 0 asks for an under-taskbar one (the
 * post-taskbar call). 1 = consumed. */
static int chrome_win_press(uint32_t px, uint32_t py, int over_taskbar_only)
{
    int i = chrome_win_pick(chrome_wins, CHROME_WIN_N,
                            over_taskbar_only ? CHROME_WIN_OVER : CHROME_WIN_UNDER);
    return i >= 0 ? chrome_wins[i].press(px, py) : 0;
}

/* Key dispatch, topmost-first. 1 = consumed (the modal owns the key). */
static int chrome_win_key(uint16_t code, int pressed)
{
    int i = chrome_win_pick(chrome_wins, CHROME_WIN_N, CHROME_WIN_ANY);
    return i >= 0 ? chrome_wins[i].key(code, pressed) : 0;
}

static void gui_present(void)
{
    uint32_t ids[WM_N];
    wm_info_t win[WM_N];
    uint32_t i;
    int n = wm_order(ids, WM_N);
    int m = 0;
    /* The caption band shows FOCUS, not z-order: a window can be on top and
     * still not own the keyboard, and exactly one caption is navy at a
     * time. lfb_window() applies that rule to every window now, the
     * console included, so there is no separate desktop caption to paint. */
    int active = wm_focused();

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
    for (i = 0; i < CHROME_WIN_N; i++) /* bound: CHROME_WIN_N */
        if (chrome_wins[i].is_open())
            chrome_wins[i].paint();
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
    cap_last_slot = -1; /* a moved window's next grab starts a fresh count */
    if (wm_move((uint32_t)drag_slot, nx, ny) == 0)
        frame_dirty = 1;
}

/* Motion while a frame border is held. The dragged edge follows the pointer
 * and the opposite edge stays put (wm_resize_drag), then the server
 * reallocates the client surface and tells the app. A rect that did not
 * change is not reallocated: pointer motion that only moves along the
 * grabbed edge must not churn the arena. */
static void gui_mouse_resize(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    uint32_t x, y, w, h;
    if (resize_slot < 0)
        return;
    if (wm_get((uint32_t)resize_slot, &wi) != 0)
    {
        resize_slot = -1;
        return;
    }
    x = wi.x;
    y = wi.y;
    w = wi.w;
    h = wi.h;
    wm_resize_drag(resize_edge, (int32_t)px, (int32_t)py, &x, &y, &w, &h);
    if (x == wi.x && y == wi.y && w == wi.w && h == wi.h)
        return;
    (void)gui_window_apply_rect((uint32_t)resize_slot, x, y, w, h);
}

/* Everything that must follow a pointer position change, whether the
 * device reported a delta (virtio-mouse) or an absolute axis
 * (virtio-tablet). One home for it is what makes both devices behave
 * identically: a drag follows the grab offset, and the Start menu's hover
 * row is recomputed from chrome_menu_hit(), the same test a click uses. */
static void gui_pointer_moved(void)
{
    if (mouse.left && resize_slot >= 0)
    {
        gui_mouse_resize((uint32_t)mouse.x, (uint32_t)mouse.y);
        return;
    }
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
     * own highlight is the only feedback, and no other region (window
     * drag, Start row) may react while it owns the input. */
    if (open_menu_win >= 0)
    {
        gui_menu_hover((uint32_t)mouse.x, (uint32_t)mouse.y);
        return;
    }
    /* Held-button drags on client windows (e.g. a Paint stroke) are the
     * app's own business: it receives the motion as events already. */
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
    resize_slot = -1;

    /* The topmost modal class that also blocks the taskbar (the message
     * box) answers first: a press on its button answers it, any other
     * press is swallowed so it cannot reach the window — or the taskbar —
     * below. */
    if (chrome_win_press(px, py, 1))
        return;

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
                /* Restored windows repaint in the WM_PAINT shape: their
                 * surface survived, but 98 apps re-ink on show, and an app
                 * that deferred painting while hidden gets its cue. */
                if ((uint32_t)slot != WM_CONSOLE_ID)
                    gui_send_event((unsigned long)wm_owner((uint32_t)slot),
                                   GUI_EV_PAINT, (uint32_t)slot, 0u, 0u);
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

    /* The remaining modal classes (the Run dialog): OK runs, Cancel or
     * anywhere outside dismisses. Checked after the taskbar (which stays
     * live under Run) but before every other hit test, so the press that
     * closes it cannot also activate an icon or raise a window beneath. */
    if (chrome_win_press(px, py, 0))
        return;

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
    /* A press on a frame border starts a resize. Checked before the menu
     * band and the caption: the side bands work at every height, exactly as
     * 98 lets the top corners resize even though the top edge is caption. */
    {
        int edge = wi.maximized ? 0 : wm_resize_edge(wi.x, wi.y, wi.w, wi.h, px, py);
        if (edge != 0)
        {
            wm_raise((uint32_t)slot);
            resize_slot = slot;
            resize_edge = edge;
            frame_dirty = 1;
            return;
        }
    }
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
        if (btn == CHROME_BTN_MAX)
        {
            (void)gui_window_toggle_maximize((uint32_t)slot);
            frame_dirty = 1;
            return;
        }
        /* Double-click on the bare caption toggles maximize (98). Timed on
         * the RTC the tray clock already reads; with no RTC (both samples
         * zero) the desktop-icon rule takes over — a second press on the
         * same caption at the same spot toggles, whenever it comes. A real
         * drag clears the count either way. A maximized window's caption
         * cannot drag, so there the press only ever waits for the second
         * click. */
        {
            uint64_t now = clock_rtc_ns(rtc_regs);
            uint32_t dx = px >= cap_last_x ? px - cap_last_x : cap_last_x - px;
            uint32_t dy = py >= cap_last_y ? py - cap_last_y : cap_last_y - py;
            int timed = now != 0u && cap_last_ns != 0u && now >= cap_last_ns &&
                        now - cap_last_ns <= GUI_DBLCLICK_NS;
            int untimed = now == 0u && cap_last_ns == 0u;
            if (cap_last_slot == slot && dx <= 4u && dy <= 4u && (timed || untimed))
            {
                cap_last_slot = -1;
                (void)gui_window_toggle_maximize((uint32_t)slot);
                frame_dirty = 1;
                return;
            }
            cap_last_slot = slot;
            cap_last_x = px;
            cap_last_y = py;
            cap_last_ns = now;
        }
        if (wi.maximized)
        {
            wm_raise((uint32_t)slot);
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
    frame_dirty = 1;
}

/* Right press: forwarded to client windows (the Minesweeper app flags
 * on button 2); server-owned windows ignore it - there is no context
 * menu on this desktop. */
static void gui_mouse_press_right(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    int slot;

    /* Modals and menus own the input: a right press only dismisses an open
     * menu, and cannot reach a window under a dialog. */
    if (chrome_win_modal_open())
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

    /* Chrome-owned modals first (message box, then Run dialog, topmost
     * first): Enter answers OK and Esc answers Cancel (or OK when there
     * is no Cancel); the Run dialog owns every key while it is open, so a
     * half-typed command can never reach the TTY. Releases are dropped by
     * both — there is nothing for the console to un-press. */
    if (chrome_win_key(code, pressed))
        return;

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

    /* Paste into the console: with no client window focused, Ctrl+V types
     * the clipboard at the prompt through the same key path as the
     * keyboard (gui_send_key_event per character). A focused client gets
     * the chord itself and pastes (or not) on its own. */
    if (pressed && kbd_mods.ctrl && code == KEY_V && clip_len > 0u)
    {
        uint32_t i;
        for (i = 0; i < clip_len; i++) /* bound: GUI_CLIP_MAX */
            gui_send_key_event(0, (uint32_t)(uint8_t)clip_buf[i], 0u, 1u);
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
                /* The final size must reach the owner even when a fast drag
                 * filled its event queue with per-step GUI_EV_SIZE events:
                 * a slow app would otherwise keep painting the old client.
                 * The duplicate is harmless (app_resize_window ignores an
                 * unchanged size). */
                if (resize_slot >= 0)
                {
                    gui_resize_notify((uint32_t)resize_slot);
                    resize_slot = -1;
                }
                drag_slot = -1;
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
        /* Tray clock: the kernel's tick hands out CLOCK_IRQ_BIT once a second
         * even while the desktop is idle. Only a changed minute marks the
         * frame dirty, so an idle desktop costs one RTC read per second and
         * no composite. */
        if ((unsigned long)notify & CLOCK_IRQ_BIT)
        {
            if (tray_clock_sync())
                frame_dirty = 1;
            frd_tick();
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
