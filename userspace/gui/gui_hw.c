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
 *   present(): terminal surface copy + z-ordered window blits + mouse pointer
 *              -> LFB MMIO
 *
 * The console and windows never touch the LFB: they paint into the RAM
 * compositor arena the kernel maps only into this thread (S4d), and
 * present() is the one place that writes the 800x600x32 frame. A window is
 * an opaque chrome frame plus a client surface; it can be raised by
 * clicking it, and the terminal pixels under it stay intact, so a raise or
 * destroy always recomposes correctly.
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

#include "chrome.h"
#include "compositor.h"
#include "display.h"
#include "explorer.h"
#include "icons.h"
#include "input.h"
#include "pci.h"
#include "rect.h"
#include "services/ipc_helpers.h"
#include "services/ipc_protocol.h"
#include "services/v2_uabi.h" /* syscall numbers + ecall stubs, shared */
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
#define GUI_ECAM_UVA 0x80E00000UL /* display function's config page only */
#define GUI_VBE_UVA 0x80E01000UL  /* Bochs VBE register file (BAR2 page) */
/* KBD_MMIO_UVA / MOUSE_MMIO_UVA from virtio_input.h */

/* S4d compositor arena (mirror of kernel/kinternal.h + surf.h). The display
 * server owns this RAM; the kernel maps it with two megapage leaves. */
#define GUI_TERM_VA 0x81800000UL /* terminal/desktop surface, 800x600x4 */
#define GUI_WIN_VA SURF_ARENA_VA /* per-window client surfaces */

#define FB_WIDTH 800
#define FB_HEIGHT 600
#define FB_PIXELS (FB_WIDTH * FB_HEIGHT)

/* ---- IRQ notify bits --------------------------------------------------- */
#define KBD_IRQ_BIT 0x4UL
#define MOUSE_IRQ_BIT 0x8UL
#define SERIAL_IRQ_BIT 0x100UL /* UART0 RX (kernel/platform.h) */

/* ---- UART0 (16550) serial input ---------------------------------------- */
#define UART_RBR 0u  /* receive buffer (read) */
#define UART_IER 1u  /* interrupt enable (write) */
#define UART_LSR 5u  /* line status (read) */
#define UART_LSR_DR 0x01u
#define UART_IER_RX 0x01u

static volatile uint8_t *const serial_regs = (volatile uint8_t *)SERIAL_MMIO_UVA;
static int serial_kbd_ready;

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
static const uint8_t gui_font8x16[128][16] = {
    /* 0x00-0x1F: control characters, rendered as blank */
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    {0},
    /* 0x20 SPC */ {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x21 !   */ {0x00, 0x00, 0x18, 0x3C, 0x3C, 0x3C, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x22 "   */ {0x00, 0x00, 0x66, 0x66, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x23 #   */ {0x00, 0x00, 0x36, 0x36, 0x7F, 0x36, 0x36, 0x36, 0x7F, 0x36, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x24 $   */ {0x00, 0x18, 0x18, 0x3E, 0x63, 0x61, 0x60, 0x3E, 0x03, 0x43, 0x63, 0x3E, 0x18, 0x18, 0x00, 0x00},
    /* 0x25 %   */ {0x00, 0x00, 0x00, 0x00, 0x61, 0x63, 0x06, 0x0C, 0x18, 0x33, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x26 &   */ {0x00, 0x00, 0x1C, 0x36, 0x36, 0x1C, 0x3B, 0x6E, 0x66, 0x66, 0x3B, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x27 '   */ {0x00, 0x00, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x28 (   */ {0x00, 0x00, 0x0C, 0x18, 0x18, 0x30, 0x30, 0x30, 0x30, 0x18, 0x18, 0x0C, 0x00, 0x00, 0x00, 0x00},
    /* 0x29 )   */ {0x00, 0x00, 0x30, 0x18, 0x18, 0x0C, 0x0C, 0x0C, 0x0C, 0x18, 0x18, 0x30, 0x00, 0x00, 0x00, 0x00},
    /* 0x2A *   */ {0x00, 0x00, 0x00, 0x00, 0x99, 0x5A, 0x3C, 0xFF, 0x3C, 0x5A, 0x99, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x2B +   */ {0x00, 0x00, 0x00, 0x18, 0x18, 0x18, 0x7E, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x2C ,   */ {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x30, 0x00, 0x00, 0x00, 0x00},
    /* 0x2D -   */ {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x2E .   */ {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x2F /   */ {0x00, 0x00, 0x00, 0x00, 0x03, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x30 0   */ {0x00, 0x00, 0x3C, 0x66, 0x6E, 0x76, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x31 1   */ {0x00, 0x00, 0x18, 0x38, 0x58, 0x18, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x32 2   */ {0x00, 0x00, 0x3C, 0x66, 0x06, 0x06, 0x0C, 0x18, 0x30, 0x66, 0x7E, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x33 3   */ {0x00, 0x00, 0x3C, 0x66, 0x06, 0x06, 0x1C, 0x06, 0x06, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x34 4   */ {0x00, 0x00, 0x06, 0x0E, 0x1E, 0x36, 0x66, 0x7F, 0x06, 0x06, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x35 5   */ {0x00, 0x00, 0x7E, 0x60, 0x60, 0x60, 0x7C, 0x06, 0x06, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x36 6   */ {0x00, 0x00, 0x1C, 0x30, 0x60, 0x60, 0x7C, 0x66, 0x66, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x37 7   */ {0x00, 0x00, 0x7F, 0x63, 0x03, 0x06, 0x0C, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x38 8   */ {0x00, 0x00, 0x3C, 0x66, 0x66, 0x66, 0x3C, 0x66, 0x66, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x39 9   */ {0x00, 0x00, 0x3C, 0x66, 0x66, 0x66, 0x3E, 0x06, 0x06, 0x0C, 0x38, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x3A :   */ {0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x3B ;   */ {0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x18, 0x18, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x3C <   */ {0x00, 0x00, 0x00, 0x06, 0x0C, 0x18, 0x30, 0x18, 0x0C, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x3D =   */ {0x00, 0x00, 0x00, 0x00, 0x00, 0x7E, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x3E >   */ {0x00, 0x00, 0x00, 0x60, 0x30, 0x18, 0x0C, 0x18, 0x30, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x3F ?   */ {0x00, 0x00, 0x3C, 0x66, 0x06, 0x0C, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x40 @   */ {0x00, 0x00, 0x3E, 0x63, 0x6F, 0x69, 0x6F, 0x60, 0x60, 0x62, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x41 A   */ {0x00, 0x00, 0x08, 0x1C, 0x36, 0x63, 0x63, 0x7F, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x42 B   */ {0x00, 0x00, 0x7C, 0x66, 0x66, 0x66, 0x7C, 0x66, 0x66, 0x66, 0x7C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x43 C   */ {0x00, 0x00, 0x1E, 0x33, 0x61, 0x60, 0x60, 0x60, 0x61, 0x33, 0x1E, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x44 D   */ {0x00, 0x00, 0x78, 0x6C, 0x66, 0x63, 0x63, 0x63, 0x66, 0x6C, 0x78, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x45 E   */ {0x00, 0x00, 0x7F, 0x60, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x60, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x46 F   */ {0x00, 0x00, 0x7F, 0x60, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x60, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x47 G   */ {0x00, 0x00, 0x1E, 0x33, 0x61, 0x60, 0x60, 0x6F, 0x63, 0x37, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x48 H   */ {0x00, 0x00, 0x63, 0x63, 0x63, 0x63, 0x7F, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x49 I   */ {0x00, 0x00, 0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x4A J   */ {0x00, 0x00, 0x1F, 0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x4B K   */ {0x00, 0x00, 0x63, 0x66, 0x6C, 0x78, 0x70, 0x78, 0x6C, 0x66, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x4C L   */ {0x00, 0x00, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x4D M   */ {0x00, 0x00, 0x63, 0x77, 0x7F, 0x6B, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x4E N   */ {0x00, 0x00, 0x63, 0x73, 0x7B, 0x7F, 0x6F, 0x67, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x4F O   */ {0x00, 0x00, 0x1C, 0x36, 0x63, 0x63, 0x63, 0x63, 0x63, 0x36, 0x1C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x50 P   */ {0x00, 0x00, 0x7C, 0x66, 0x66, 0x66, 0x7C, 0x60, 0x60, 0x60, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x51 Q   */ {0x00, 0x00, 0x1C, 0x36, 0x63, 0x63, 0x63, 0x6B, 0x6F, 0x36, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x52 R   */ {0x00, 0x00, 0x7C, 0x66, 0x66, 0x66, 0x7C, 0x6C, 0x66, 0x66, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x53 S   */ {0x00, 0x00, 0x3C, 0x66, 0x66, 0x60, 0x3C, 0x06, 0x66, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x54 T   */ {0x00, 0x00, 0x7E, 0x5A, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x55 U   */ {0x00, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3E, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x56 V   */ {0x00, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x36, 0x1C, 0x1C, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x57 W   */ {0x00, 0x00, 0x63, 0x63, 0x63, 0x63, 0x6B, 0x6B, 0x7F, 0x36, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x58 X   */ {0x00, 0x00, 0x63, 0x63, 0x36, 0x1C, 0x1C, 0x1C, 0x36, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x59 Y   */ {0x00, 0x00, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x5A Z   */ {0x00, 0x00, 0x7F, 0x63, 0x06, 0x0C, 0x18, 0x30, 0x63, 0x63, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x5B [   */ {0x00, 0x00, 0x3C, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x5C \   */ {0x00, 0x00, 0x00, 0x00, 0x60, 0x30, 0x18, 0x0C, 0x06, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x5D ]   */ {0x00, 0x00, 0x3C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x5E ^   */ {0x00, 0x08, 0x1C, 0x36, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x5F _   */ {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x60 `   */ {0x00, 0x30, 0x18, 0x0C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x61 a   */ {0x00, 0x00, 0x00, 0x00, 0x3C, 0x06, 0x3E, 0x66, 0x66, 0x66, 0x3B, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x62 b   */ {0x00, 0x00, 0x60, 0x60, 0x7C, 0x66, 0x66, 0x66, 0x66, 0x66, 0x7C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x63 c   */ {0x00, 0x00, 0x00, 0x00, 0x3C, 0x66, 0x60, 0x60, 0x60, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x64 d   */ {0x00, 0x00, 0x06, 0x06, 0x3E, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3B, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x65 e   */ {0x00, 0x00, 0x00, 0x00, 0x3C, 0x66, 0x66, 0x7E, 0x60, 0x60, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x66 f   */ {0x00, 0x00, 0x0E, 0x18, 0x18, 0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x67 g   */ {0x00, 0x00, 0x00, 0x00, 0x3B, 0x66, 0x66, 0x66, 0x3E, 0x06, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x68 h   */ {0x00, 0x00, 0x60, 0x60, 0x7C, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x69 i   */ {0x00, 0x00, 0x18, 0x00, 0x38, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x6A j   */ {0x00, 0x00, 0x06, 0x00, 0x0E, 0x06, 0x06, 0x06, 0x06, 0x06, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00},
    /* 0x6B k   */ {0x00, 0x00, 0x60, 0x60, 0x66, 0x6C, 0x78, 0x78, 0x6C, 0x66, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x6C l   */ {0x00, 0x00, 0x38, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x6D m   */ {0x00, 0x00, 0x00, 0x00, 0x66, 0x7F, 0x6B, 0x6B, 0x6B, 0x6B, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x6E n   */ {0x00, 0x00, 0x00, 0x00, 0x7C, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x6F o   */ {0x00, 0x00, 0x00, 0x00, 0x3C, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x70 p   */ {0x00, 0x00, 0x00, 0x00, 0x7C, 0x66, 0x66, 0x66, 0x7C, 0x60, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x71 q   */ {0x00, 0x00, 0x00, 0x00, 0x3E, 0x66, 0x66, 0x66, 0x3E, 0x06, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x72 r   */ {0x00, 0x00, 0x00, 0x00, 0x7C, 0x66, 0x60, 0x60, 0x60, 0x60, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x73 s   */ {0x00, 0x00, 0x00, 0x00, 0x3C, 0x66, 0x60, 0x3C, 0x06, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x74 t   */ {0x00, 0x00, 0x18, 0x18, 0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x75 u   */ {0x00, 0x00, 0x00, 0x00, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3B, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x76 v   */ {0x00, 0x00, 0x00, 0x00, 0x63, 0x63, 0x36, 0x36, 0x1C, 0x1C, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x77 w   */ {0x00, 0x00, 0x00, 0x00, 0x63, 0x63, 0x6B, 0x6B, 0x7F, 0x36, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x78 x   */ {0x00, 0x00, 0x00, 0x00, 0x63, 0x36, 0x1C, 0x1C, 0x1C, 0x36, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x79 y   */ {0x00, 0x00, 0x00, 0x00, 0x66, 0x66, 0x66, 0x3E, 0x06, 0x0C, 0x78, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x7A z   */ {0x00, 0x00, 0x00, 0x00, 0x7E, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x7E, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x7B {   */ {0x00, 0x00, 0x0E, 0x18, 0x18, 0x18, 0x70, 0x18, 0x18, 0x18, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x7C |   */ {0x00, 0x00, 0x18, 0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x7D }   */ {0x00, 0x00, 0x70, 0x18, 0x18, 0x18, 0x0E, 0x18, 0x18, 0x18, 0x70, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x7E ~   */ {0x00, 0x00, 0x3B, 0x6E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    /* 0x7F DEL */ {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
};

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

static inline uint32_t *surf_base(uint32_t sid)
{
    return (uint32_t *)(GUI_WIN_VA + (unsigned long)sid * SURF_BYTES);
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
 * Every client surface lives in the compositor arena (surf.h). Stride is
 * SURF_MAX_W; callers validate the rectangle against the window's real
 * client size first, so these loops stay unchecked. */
static void surf_fill_rect(uint32_t sid, uint32_t x, uint32_t y,
                           uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t *base = surf_base(sid);
    uint32_t v = 0xFF000000u | (rgb & 0x00FFFFFFu);
    uint32_t r, c;
    for (r = 0; r < h; r++) /* bound: SURF_MAX_H */
        for (c = 0; c < w; c++) /* bound: SURF_MAX_W */
            base[(y + r) * SURF_STRIDE + (x + c)] = v;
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
        glyph_span(base, SURF_STRIDE, cx, y, chars[i], adv, fg, 0);
        cx += adv;
    }
}

/* Client calls get exactly one status word back on the sender's endpoint;
 * console render tags never wait for a reply. */
static void gui_reply(unsigned long sender, long status)
{
    u_reply(sender, status);
}

/* Paint one console render RPC or one window-manager call. Tag shapes:
 * display.h (client calls) and ipc_protocol.h (console, 0x200x). Unknown
 * tags drop without a reply, which only a misbehaving sender can trigger. */
static void gui_rpc_dispatch(const uint64_t *m, unsigned long sender)
{
    uint32_t tag = gui_rw(m, 0);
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
    else if (tag == GUI_RPC_FILL) /* [6, xy, wh, color]: desktop fill */
    {
        fb_fill(gui_rw(m, 8) >> 16, gui_rw(m, 8) & 0xFFFFu,
                gui_rw(m, 16) >> 16, gui_rw(m, 16) & 0xFFFFu, gui_rw(m, 24));
        gui_reply(sender, GUI_R_OK);
    }
    else if (tag == GUI_RPC_WM_CREATE) /* [7, id, xy, wh] */
    {
        uint32_t id = gui_rw(m, 8);
        uint32_t xy = gui_rw(m, 16), wh = gui_rw(m, 24);
        wm_info_t wi;
        if (wm_create(id, xy >> 16, xy & 0xFFFFu, wh >> 16, wh & 0xFFFFu) != 0 ||
            wm_get(id, &wi) != 0)
        {
            gui_reply(sender, GUI_R_DENY);
            return;
        }
        /* Paint the client area with a neutral default (the RAM is not
         * guaranteed zero once a slot is reused). */
        surf_fill_rect(id, 0, 0, wm_client_w(wi.w), wm_client_h(wi.h), 0x00303030u);
        frame_dirty = 1;
        gui_reply(sender, GUI_R_OK);
    }
    else if (tag == GUI_RPC_WM_DESTROY) /* [8, id] */
    {
        int okay = wm_destroy(gui_rw(m, 8)) == 0;
        if (okay)
            frame_dirty = 1;
        gui_reply(sender, okay ? GUI_R_OK : GUI_R_DENY);
    }
    else if (tag == GUI_RPC_COMPOSE) /* [9] */
    {
        int visible = wm_compose();
        static int announced;
        frame_dirty = 1;
        if (visible > 0 && !announced)
        {
            /* One line, once: proves the client created a window, the
             * server stored it and the compositor counted it. */
            u_puts("GUI: composed ok\n");
            announced = 1;
        }
        gui_reply(sender, GUI_R_OK);
    }
    else if (tag == GUI_RPC_WM_FILL) /* [10, id, xy, geom] */
    {
        uint32_t id = gui_rw(m, 8);
        uint32_t xy = gui_rw(m, 16), geom = gui_rw(m, 24);
        uint32_t x = xy >> 16, y = xy & 0xFFFFu;
        uint32_t w = (geom >> 10) & 0x3FFu, h = geom & 0x3FFu;
        wm_info_t wi;
        if (wm_get(id, &wi) != 0 ||
            !surf_fill_ok(id, wm_client_w(wi.w), wm_client_h(wi.h), x, y, w, h))
        {
            gui_reply(sender, GUI_R_DENY);
            return;
        }
        surf_fill_rect(id, x, y, w, h, GUI_RGB12_EXPAND(geom >> 20));
        frame_dirty = 1;
        gui_reply(sender, GUI_R_OK);
    }
    else if (tag == GUI_RPC_WM_TEXT) /* [11, id<<30|x<<20|y<<10, len<<16|bg<<8|fg, chars] */
    {
        uint32_t w1 = gui_rw(m, 8), w2 = gui_rw(m, 16), chars = gui_rw(m, 24);
        uint32_t id = w1 >> 30, x = (w1 >> 20) & 0x3FFu, y = (w1 >> 10) & 0x3FFu;
        uint32_t len = (w2 >> 16) & 0xFFu, bg = (w2 >> 8) & 0xFu, fg = w2 & 0xFu;
        wm_info_t wi;
        char buf[4];
        uint32_t i;
        if (len > 4u)
            len = 4u;
        if (wm_get(id, &wi) != 0)
        {
            gui_reply(sender, GUI_R_DENY);
            return;
        }
        for (i = 0; i < len; i++) /* bound: 4 */
            buf[i] = (char)(chars >> (8u * i));
        if (x + ui_text_n_w(buf, len) > wm_client_w(wi.w) || y + (uint32_t)FONT_H > wm_client_h(wi.h))
        {
            gui_reply(sender, GUI_R_DENY);
            return;
        }
        surf_text_run(id, x, y, buf, len, gui_palette[fg], gui_palette[bg]);
        frame_dirty = 1;
        gui_reply(sender, GUI_R_OK);
    }
    else if (tag == GUI_RPC_WM_RAISE) /* [12, id] */
    {
        int okay = wm_raise(gui_rw(m, 8)) == 0;
        if (okay)
            frame_dirty = 1;
        gui_reply(sender, okay ? GUI_R_OK : GUI_R_DENY);
    }
    else if (tag == GUI_RPC_WM_TITLE) /* [13, id, offset, 4 chars] */
    {
        int okay = wm_set_title(gui_rw(m, 8), gui_rw(m, 16), gui_rw(m, 24)) == 0;
        if (okay)
            frame_dirty = 1;
        gui_reply(sender, okay ? GUI_R_OK : GUI_R_DENY);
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
 * One flat colour. XP's own desktop is a photograph, and a hand-painted
 * imitation of one reads as a blurry smear at 800x600; the classic solid
 * desktop colour stays crisp under every window edge and icon outline, and
 * an icon erase is one fill instead of a per-pixel gradient lookup. Change
 * WIN98_DESK_BG in chrome.h to repaint the whole desktop. */
static void desktop_clear_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    fb_fill(x, y, w, h, WIN98_DESK_BG);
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

/* 98 frame around the console's client box. Painted into the desktop
 * surface once: the console only ever repaints inside its box, so this
 * chrome survives every console clear and scroll. */
static void desktop_console_frame(void)
{
    uint32_t fx = (uint32_t)CONSOLE_PX_X - (uint32_t)CHROME_BORDER;
    uint32_t fy = (uint32_t)CONSOLE_PX_Y - (uint32_t)CHROME_H;
    uint32_t fw = (uint32_t)CONSOLE_PX_W + 2u * (uint32_t)CHROME_BORDER;
    uint32_t fh = (uint32_t)CONSOLE_PX_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER;
    uint32_t cx = (uint32_t)CONSOLE_PX_X;
    uint32_t cy = (uint32_t)CONSOLE_PX_Y;

    fb_fill(fx, fy, fw, fh, WIN98_FACE);
    /* The same 2px relief every window has: white then #DFDFDF on the top
     * and left, #808080 then black on the bottom and right. */
    fb_fill(fx, fy, fw, 1u, WIN98_HI);
    fb_fill(fx, fy, 1u, fh, WIN98_HI);
    fb_fill(fx, fy + fh - 1u, fw, 1u, WIN98_DARK);
    fb_fill(fx + fw - 1u, fy, 1u, fh, WIN98_DARK);
    fb_fill(fx + 1u, fy + 1u, fw - 3u, 1u, WIN98_LT);
    fb_fill(fx + 1u, fy + 1u, 1u, fh - 3u, WIN98_LT);
    fb_fill(fx + 1u, fy + fh - 2u, fw - 2u, 1u, WIN98_SHADOW);
    fb_fill(fx + fw - 2u, fy + 1u, 1u, fh - 2u, WIN98_SHADOW);
    /* Flat navy caption between the side borders, text 2px from the top. */
    fb_fill(fx + (uint32_t)CHROME_BORDER, fy + 1u, fw - 2u * (uint32_t)CHROME_BORDER,
            (uint32_t)CHROME_H - 1u, WIN98_TITLE);
    ink_text(fb, FB_WIDTH, fx + (uint32_t)CHROME_BORDER + (uint32_t)CHROME_TITLE_INSET, fy + 3u,
             "moonsh console", 15u, WIN98_TITLE_FG, 1);
    fb_fill(cx, cy, (uint32_t)CONSOLE_PX_W, (uint32_t)CONSOLE_PX_H, con_bg);
    /* Sunken 1px line around the console's own pixels. */
    fb_fill(cx - 1u, cy - 1u, (uint32_t)CONSOLE_PX_W + 2u, 1u, WIN98_SHADOW);
    fb_fill(cx - 1u, cy - 1u, 1u, (uint32_t)CONSOLE_PX_H + 2u, WIN98_SHADOW);
    fb_fill(cx - 1u, cy + (uint32_t)CONSOLE_PX_H, (uint32_t)CONSOLE_PX_W + 2u, 1u, WIN98_HI);
    fb_fill(cx + (uint32_t)CONSOLE_PX_W, cy - 1u, 1u, (uint32_t)CONSOLE_PX_H + 2u, WIN98_HI);
}

/* ---- desktop icons ---------------------------------------------------- *
 * Two shortcuts, one column to the right of the console frame. The glyph is
 * the 32x32 art from icons.h; a click selects (XP paints a box behind the
 * caption, not a tinted glyph) and a second click activates, which is the
 * whole of "double-click" without needing a clock. */
static int icon_selected = -1;
static const char *const icon_labels[ICON_N] = {"My Computer", "Recycle Bin"};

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

/* Decimal digits of n into buf (no libc here). Returns the length. */
static uint32_t num_str(uint32_t n, char *buf)
{
    char tmp[10];
    uint32_t i = 0, j;
    if (n == 0u)
    {
        buf[0] = '0';
        return 1u;
    }
    while (n != 0u && i < (uint32_t)sizeof(tmp)) /* bound: 10 */
    {
        tmp[i++] = (char)('0' + (int)(n % 10u));
        n /= 10u;
    }
    for (j = 0; j < i; j++) /* bound: 10 */
        buf[j] = tmp[i - 1u - j];
    return i;
}

/* Build "<n> <noun>" for a status bar. Returns nothing: the caller already
 * owns the buffer, and a status line is never longer than 24 bytes. */
static void status_line(uint32_t n, const char *noun, char *buf, uint32_t cap)
{
    uint32_t len = num_str(n, buf);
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

/* Explorer type column, derived from the node name so the node table stays
 * the single source of truth for what an entry is. */
static const char *ex_type_name(uint32_t id)
{
    const char *s = ex_name(id);
    uint32_t n = 0;
    if (ex_kind(id) == (uint8_t)EX_KIND_DRIVE)
        return "Local Disk";
    if (ex_kind(id) == (uint8_t)EX_KIND_FOLDER)
        return "File Folder";
    while (s[n] != '\0' && n < 64u) /* bound: 64 */
        n++;
    if (n >= 4u && s[n - 4u] == '.' && s[n - 1u] == 't')
        return "Text Document";
    if (n >= 4u && s[n - 4u] == '.' && s[n - 1u] == 'g')
        return "Log File";
    return "File";
}

static const char *const *ex_icon_art(uint32_t id)
{
    if (ex_kind(id) == (uint8_t)EX_KIND_DRIVE)
        return icon_drive;
    if (ex_kind(id) == (uint8_t)EX_KIND_FOLDER)
        return icon_folder;
    return icon_file;
}

/* ---- My Computer (window id 2) --------------------------------------- */
#define EXPLORER_WIN_ID 2u
#define EXPLORER_WIN_X 296u
#define EXPLORER_WIN_Y 132u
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
        icon_blit(surf_base(sid), SURF_STRIDE, 6u, ry + 2u, ex_icon_art(id), 1);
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

/* ---- Recycle Bin (window id 3) --------------------------------------- */
#define TRASH_WIN_ID 3u
#define TRASH_WIN_X 88u
#define TRASH_WIN_Y 156u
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

    /* Same command band and header as My Computer: the two windows are one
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
        icon_blit(surf_base(sid), SURF_STRIDE, 6u, ry + 2u, icon_bin_full, 1);
        surf_text(sid, 24u, ry + 2u, ex_name(id), sel ? WIN98_SELECT_FG : WIN98_TEXT,
                  sel ? WIN98_SELECT : WIN98_CLIENT_BG);
    }

    surf_fill_rect(sid, 0, TR_STATUS_Y, TR_CLIENT_W, 1u, WIN98_SHADOW);
    surf_fill_rect(sid, 0, TR_STATUS_Y + 1u, TR_CLIENT_W, EX_STATUS_H - 1u, WIN98_FACE);
    if (n == 0u)
        surf_text(sid, 6u, TR_STATUS_Y + 3u, "The Recycle Bin is empty", WIN98_TEXT_DIS, WIN98_FACE);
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
        frame_dirty = 1;
        return;
    }
    if (wm_create(id, x, y, w, h) != 0)
        return;
    win_title(id, title);
    fill();
    wm_raise(id);
    frame_dirty = 1;
}

static void desktop_open_explorer(void)
{
    desktop_open_panel(EXPLORER_WIN_ID, EXPLORER_WIN_X, EXPLORER_WIN_Y, EXPLORER_WIN_W, EXPLORER_WIN_H,
                       "My Computer", explorer_fill);
}

static void desktop_open_trash(void)
{
    desktop_open_panel(TRASH_WIN_ID, TRASH_WIN_X, TRASH_WIN_Y, TRASH_WIN_W, TRASH_WIN_H,
                       "Recycle Bin", trash_fill);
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
    for (i = 0; cmd[i] != '\0' && i < 16u; i++) /* bound: 16 */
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

/* 0x + eight lowercase hex digits, for one-line bring-up diagnostics. */
static void gui_puthex(uint32_t v)
{
    static const char hex[16] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};
    char b[11];
    int i;
    b[0] = '0';
    b[1] = 'x';
    for (i = 0; i < 8; i++) /* bound: 8 */
        b[2 + i] = hex[(v >> (28 - 4 * i)) & 0xFu];
    b[10] = '\0';
    u_puts(b);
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
    u_puts("GUI: bar0 mask=");
    gui_puthex(mask);
    u_puts(" size=");
    gui_puthex(size);
    u_puts("\n");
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
    u_puts("GUI: bar2 mask=");
    gui_puthex(mask);
    u_puts(" size=");
    gui_puthex(size);
    u_puts("\n");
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
    vbe[4] = 0; /* VBE_DISPI_INDEX_ENABLE */
    vbe[1] = 800;
    vbe[2] = 600;
    vbe[3] = 32;
    vbe[4] = (uint16_t)PCI_VBE_ENABLE_LFB;
    __asm__ volatile("fence iorw,iorw" ::: "memory");
    if (!pci_vbe_mode_ok(vbe[0], vbe[1], vbe[2], vbe[3], vbe[4]))
        return gui_bind_fail();

    u_puts("GUI: bochs 800x600x32\n");
    return 1;
}

/* ---- VirtIO input ------------------------------------------------------ */
static virtio_input_ring_t kbd_ring __attribute__((aligned(4096)));
static virtio_input_ring_t mouse_ring __attribute__((aligned(4096)));
static kbd_modifiers_t kbd_mods;
static mouse_state_t mouse;

/* ---- compositor: terminal surface + windows -> LFB (S4d) --------------- *
 * The terminal surface (fb) is the bottom layer and the cursor save-under
 * buffer keeps mouse-only motion from recompositing the whole frame. A
 * full present is one 480k-word RAM read + MMIO write plus at most WM_N
 * window blits; at 800x600x32 that is the same pixel volume as the old
 * direct-MMIO console, just moved behind one extra copy. */
#define CURSOR_PX 16
static uint32_t cursor_save[CURSOR_PX * CURSOR_PX];
static int cursor_saved;
static uint32_t cursor_x, cursor_y;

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

/* One window, in 98's paint order: face-grey body, 2px raised relief, a
 * flat caption between the side borders (navy when focused, grey when not),
 * the caption buttons, then the client surface inside a 1px sunken line. */
static void lfb_window(const wm_info_t *wi, int active)
{
    uint32_t cw = wm_client_w(wi->w);
    uint32_t ch = wm_client_h(wi->h);
    uint32_t cx = wm_client_x(wi->x);
    uint32_t cy = wm_client_y(wi->y);
    const uint32_t *src = surf_base(wi->id);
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
    for (r = 0; r < ch; r++) /* bound: SURF_MAX_H */
        for (c = 0; c < cw; c++) /* bound: SURF_MAX_W */
            lfb[(cy + r) * FB_WIDTH + (cx + c)] = src[r * SURF_STRIDE + c];
    /* Client edge: the inverse of the frame's relief, so a page reads as
     * inset into the window. */
    lfb_fill(cx - 1u, cy - 1u, cw + 2u, 1u, WIN98_SHADOW);
    lfb_fill(cx - 1u, cy - 1u, 1u, ch + 2u, WIN98_SHADOW);
    lfb_fill(cx - 1u, cy + ch, cw + 2u, 1u, WIN98_HI);
    lfb_fill(cx + cw, cy - 1u, 1u, ch + 2u, WIN98_HI);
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

/* Taskbar: a flat grey bar under a 1px white edge, the Start button on the
 * left, one button per window, and the tray. Painted after the windows every
 * frame, so it is always the topmost chrome. */
static void lfb_taskbar(void)
{
    uint32_t ty = (uint32_t)CHROME_WORK_H;
    uint32_t i;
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

    /* One button per used slot. The active window's button is pressed in; a
     * minimized window keeps a raised one, because that button is what
     * brings it back. */
    for (i = 0; i < (uint32_t)WM_N; i++) /* bound: 4 */
    {
        wm_info_t wi;
        uint32_t bx = chrome_taskbtn_x(i);
        uint32_t by = ty + 4u;
        uint32_t bh = (uint32_t)CHROME_TASKBAR_H - 8u;
        int down;
        if (wm_get(i, &wi) != 0)
            continue;
        down = ((int)i == active_slot) && !wm_minimized(i);
        lfb_fill(bx, by, (uint32_t)CHROME_TASKBTN_W, bh, WIN98_FACE);
        lfb_bevel(bx, by, (uint32_t)CHROME_TASKBTN_W, bh, !down);
        ink_text((uint32_t *)lfb, FB_WIDTH, bx + 5u, by + chrome_text_y(bh, (uint32_t)FONT_H), wi.title,
                 11u, WIN98_TEXT, 0);
    }

    /* Notification area: a sunken box on the right with the display mode. */
    {
        uint32_t tx = chrome_tray_x();
        lfb_bevel(tx + 1u, ty + 3u, (uint32_t)CHROME_TRAY_W - 2u,
                  (uint32_t)CHROME_TASKBAR_H - 6u, 0);
        ink_text((uint32_t *)lfb, FB_WIDTH, tx + 8u,
                 ty + chrome_text_y((uint32_t)CHROME_TASKBAR_H, (uint32_t)FONT_H), "800x600", 7u,
                 WIN98_TEXT, 0);
    }
}

/* Menu entry glyphs: a monitor for My Computer, a blue help tile for
 * Help and Support. Both are painted inside a CHROME_MENU_GLYPH box, so
 * the label column never shifts between rows. */
static void menu_glyph(uint32_t gx, uint32_t gy, int which)
{
    /* The 16x16 copy of the app's own icon, centred in the 20px row box, so
     * a menu entry can never show a different picture than the desktop
     * shortcut it opens. */
    icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, which == 0 ? icon_mycomputer : icon_bin, 1);
}

/* Start menu: a grey panel under a navy title band, one band per row, and a
 * grey footer with the dismissal hint. The hover fill comes from
 * chrome_menu_hit() - the same geometry a click uses. */
static void lfb_start_panel(int hover)
{
    uint32_t px = 2u, py = chrome_panel_y();
    uint32_t r;
    static const char *const labels[CHROME_MENU_N] = {"My Computer", "Recycle Bin", "Restart",
                                                      "Turn Off Computer"};

    lfb_fill(px, py, (uint32_t)CHROME_PANEL_W, (uint32_t)CHROME_PANEL_H, WIN98_FACE);
    lfb_fill(px + 1u, py + 1u, (uint32_t)CHROME_PANEL_W - 2u,
             (uint32_t)CHROME_PANEL_HEAD - 2u, WIN98_TITLE);
    ink_text((uint32_t *)lfb, FB_WIDTH, px + 6u, py + 3u, "MoonlightOS v2", 14u, WIN98_TITLE_FG, 1);
    /* 98 puts a hairline above the shutdown block; it has no icon column. */
    lfb_fill(px + 3u, chrome_menu_row_y(2u) - 3u, (uint32_t)CHROME_PANEL_W - 6u, 1u, WIN98_SHADOW);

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

static void cursor_restore(void)
{
    uint32_t r, c;
    if (!cursor_saved)
        return;
    for (r = 0; r < CURSOR_PX; r++) /* bound: 16 */
        for (c = 0; c < CURSOR_PX; c++) /* bound: 16 */
            lfb[(cursor_y + r) * FB_WIDTH + cursor_x + c] = cursor_save[r * CURSOR_PX + c];
    cursor_saved = 0;
}

/* Save the 16x16 pixels under the pointer, then draw the arrow. The
 * position is clamped so the whole sprite is on-screen (save/restore
 * never needs a partial-row case). */
static void cursor_draw(void)
{
    int x = mouse.x, y = mouse.y;
    uint32_t r, c;
    if (x > FB_WIDTH - CURSOR_PX)
        x = FB_WIDTH - CURSOR_PX;
    if (y > FB_HEIGHT - CURSOR_PX)
        y = FB_HEIGHT - CURSOR_PX;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    cursor_x = (uint32_t)x;
    cursor_y = (uint32_t)y;
    for (r = 0; r < CURSOR_PX; r++) /* bound: 16 */
        for (c = 0; c < CURSOR_PX; c++) /* bound: 16 */
            cursor_save[r * CURSOR_PX + c] = lfb[(cursor_y + r) * FB_WIDTH + cursor_x + c];
    cursor_saved = 1;
    cursor_render(lfb, x, y);
}

/* Desktop-layer copy for rows [y0, y1), leaving the rectangles of the windows
 * that will be painted on top untouched.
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
                lfb[y * FB_WIDTH + cur] = fb[y * FB_WIDTH + cur];
            if (e > cur)
                cur = e; /* overlapping rects: the later end wins */
        }
        for (; cur < (uint32_t)FB_WIDTH; cur++) /* bound: 800 */
            lfb[y * FB_WIDTH + cur] = fb[y * FB_WIDTH + cur];
    }
}

/* Compose the frame: terminal surface, then windows bottom-to-top, then
 * the pointer. Only paint-order matters; the terminal surface keeps the
 * pixels windows cover, so raising/destroying one always recomposes
 * correctly.
 *
 * A window operation needs the full frame (chrome and z-order changed).
 * Console paint only changed terminal rows, so present copies those rows
 * around the windows: one glyph run costs 800 x 16 pixels instead of the
 * whole 1.9 MB frame, and no window is ever painted over by the layer it
 * sits on. */
static void gui_present(void)
{
    uint32_t ids[WM_N];
    wm_info_t win[WM_N];
    int n = wm_order(ids, WM_N);
    int m = 0;
    int active = wm_active();

    /* Take the pointer off the frame before repainting it: the save-under
     * buffer then always holds clean pixels, so restoring it on a later move
     * cannot leave a stale arrow behind. */
    cursor_restore();

    /* Paint list in z-order, bottom first. A record that will not read is a
     * window that is gone, and a window that is gone occupies no pixels. */
    for (int k = 0; k < n; k++) /* bound: WM_N */
    {
        if (wm_get(ids[k], &win[m]) == 0)
            m++;
    }

    if (frame_dirty)
    {
        lfb_blit_desktop(win, m, 0u, (uint32_t)FB_HEIGHT);
        for (int k = 0; k < m; k++) /* bound: WM_N */
            lfb_window(&win[k], (int)win[k].id == active);
    }
    else if (dirty_y0 < dirty_y1)
    {
        /* Only the desktop layer changed, and the pixels under a window
         * belong to that window: the band is copied around them, so no
         * window has to be repainted here. */
        lfb_blit_desktop(win, m, dirty_y0, dirty_y1);
    }
    lfb_taskbar();
    if (start_open)
        lfb_start_panel(menu_hover);
    cursor_draw();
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
static void gui_mouse_press(uint32_t px, uint32_t py)
{
    int slot;
    wm_info_t wi;

    drag_slot = -1;

    if (chrome_in_taskbar(py))
    {
        if (chrome_in_start(px, py))
        {
            start_open = !start_open;
            menu_hover = -1;
            frame_dirty = 1;
            return;
        }
        slot = chrome_taskbtn_hit(px, py);
        if (slot >= 0 && wm_get((uint32_t)slot, &wi) == 0)
        {
            /* XP: a minimized window restores, the active one minimizes,
             * anything else comes forward. */
            switch (wm_taskbtn_action(slot == wm_active(), wm_minimized((uint32_t)slot)))
            {
            case WM_TASK_RESTORE:
                wm_restore((uint32_t)slot);
                break;
            case WM_TASK_MIN:
                wm_minimize((uint32_t)slot);
                break;
            default:
                wm_raise((uint32_t)slot);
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
        switch (chrome_menu_action((uint32_t)item))
        {
        case CHROME_MENU_ACT_COMPUTER:
            desktop_open_explorer();
            break;
        case CHROME_MENU_ACT_TRASH:
            desktop_open_trash();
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
        return;
    if (py >= wi.y && py < wi.y + (uint32_t)CHROME_H)
    {
        int btn = chrome_btn_hit(wi.x, wi.y, wi.w, px, py);
        if (btn == CHROME_BTN_CLOSE)
        {
            wm_destroy((uint32_t)slot);
            frame_dirty = 1;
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
    /* Windows 2 and 3 are server-hosted, so a press inside their client area
     * belongs to that app's own controls: translate to client-local pixels
     * (exactly the space their painters use) and hand it over. */
    if (((uint32_t)slot == EXPLORER_WIN_ID || (uint32_t)slot == TRASH_WIN_ID) &&
        px >= wm_client_x(wi.x) && py >= wm_client_y(wi.y) &&
        px < wm_client_x(wi.x) + wm_client_w(wi.w) && py < wm_client_y(wi.y) + wm_client_h(wi.h))
    {
        uint32_t lx = px - wm_client_x(wi.x), ly = py - wm_client_y(wi.y);
        if ((uint32_t)slot == EXPLORER_WIN_ID)
            explorer_click(lx, ly);
        else
            trash_click(lx, ly);
    }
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
static void gui_handle_key(uint16_t code, uint32_t value)
{
    int pressed = (value != 0); /* 2 is the Linux input repeat value */
    /* Live-key marker: one line per key EVENT the device delivered. This is
     * the only UART proof that the input path (virtio-input -> gui -> console
     * -> tty -> shell) reached userspace; it stays silent until a key
     * arrives, so a headless boot is unaffected (tools/verify.sh pins it). */
    u_puts("GUI: KEY\n");
    update_modifiers(&kbd_mods, code, pressed);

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
            mouse_button(&mouse, ev->code, ev->value != 0);
            /* A fresh left press drives the chrome: taskbar, control
             * buttons, title-bar raise/drag. Releasing drops whatever the
             * press picked up. */
            if (mouse.left && !was_down)
                gui_mouse_press((uint32_t)mouse.x, (uint32_t)mouse.y);
            if (!mouse.left)
                drag_slot = -1;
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
    u_puts("GUI: thread 10 starting\n");

    /* 1. Bind the Bochs display (fail closed: assign BARs + VBE mode).
     * Without a programmed display there is no desktop to claim, so park
     * before painting and before the "desktop ready" marker. */
    if (!gui_bind_display())
        u_park();

    /* 2. Paint the desktop: flat background, console frame, shortcuts. The
     * console service fills its own client box when it starts. */
    ex_init(&ex);
    desktop_paint();
    desktop_console_frame();
    for (uint32_t i = 0; i < (uint32_t)ICON_N; i++) /* bound: ICON_N */
        desktop_icon_paint(i);
    frame_dirty = 1;

    u_puts("GUI: framebuffer initialised\n");

    /* 3. Discover VirtIO input devices */
    volatile uint32_t *kbd_mmio_ptr;
    volatile uint32_t *mouse_mmio_ptr;
    gui_find_input(&mouse_mmio_ptr, &kbd_mmio_ptr);

    int kbd_ok = 0;
    int mouse_ok = 0;

    if (kbd_mmio_ptr)
    {
        kbd_ok = virtio_input_init(&kbd_ring, kbd_mmio_ptr, KBD_L1_INDEX);
        if (kbd_ok)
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
        mouse_ok = virtio_input_init(&mouse_ring, mouse_mmio_ptr, MOUSE_L1_INDEX);
        if (mouse_ok)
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
    u_puts("GUI: serial input ready\n");

    kbd_modifiers_init(&kbd_mods);
    mouse_init(&mouse);

    /* First frame: client windows from the boot demo may already be queued,
     * but the desktop is visible now even before they arrive. */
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

        if (notify & KBD_IRQ_BIT && kbd_ok)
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
                kbd_ok = 0;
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

        if (notify & MOUSE_IRQ_BIT && mouse_ok)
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
                mouse_ok = 0;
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

        /* One composite per wake: console paint dirtied terminal rows, or a
         * window call/raise asked for a full frame. Mouse-only motion updates
         * just the 16x16 save-under sprite, never the frame. */
        if (frame_dirty || dirty_y0 < dirty_y1)
            gui_present();
        else if (mouse_moved)
        {
            cursor_restore();
            cursor_draw();
        }
    }
}
