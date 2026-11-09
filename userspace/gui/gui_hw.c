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
 *   1. PCI ECAM scan: use (dev*2048 + fn*256) byte offsets, not dword indices.
 *      Previously `ecam[dev * 512]` skipped the right device.
 *   2. Vendor/device byte order: PCI id word is vendor=low16, device=high16.
 *      0x1234 | (0x1111<<16) = 0x11111234 — the comparison was correct but
 *      the scan missed the device due to bug 1.
 *   3. Real 8×16 VGA bitmap font instead of solid-colour blocks.
 *   4. Input init is fail-soft: if kbd or mouse is absent the GUI continues
 *      rather than parking forever.
 */

#include "chrome.h"
#include "compositor.h"
#include "display.h"
#include "icons.h"
#include "panel.h"
#include "input.h"
#include "pci.h"
#include "rect.h"
#include "services/ipc_helpers.h"
#include "services/ipc_protocol.h"
#include "services/v2_uabi.h" /* syscall numbers + ecall stubs, shared */
#include "surf.h"
#include "virtio_input.h"
#include "wm.h"
#include <stdint.h>

#ifndef NULL
#define NULL ((void *)0)
#endif

/* ---- display geometry -------------------------------------------------- */
#define GUI_TID 10
#define GUI_LFB_UVA 0x80C00000UL  /* framebuffer (Bochs BAR0), MMIO */
#define GUI_ECAM_UVA 0x80E00000UL /* PCI config space (bus 0) */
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

/* ---- 8×16 VGA bitmap font (identical to kernel/fbconsole.h) ----------- *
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

/* ---- console window (S4e) ---------------------------------------------- *
 * The console service paints an 80x25 grid into a box the display server
 * owns (services/ipc_protocol.h); this server frames that box with Luna
 * chrome. Every console RPC below is translated from box coordinates into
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

static void surf_text_run(uint32_t sid, uint32_t x, uint32_t y, const char *chars,
                          uint32_t len, uint32_t fg, uint32_t bg)
{
    uint32_t *base = surf_base(sid);
    uint32_t i;
    for (i = 0; i < len; i++) /* bound: 4 */
        glyph_at(base, SURF_STRIDE, x + i * (uint32_t)FONT_W, y, chars[i], fg, bg);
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
        if (x + len * (uint32_t)FONT_W > wm_client_w(wi.w) || y + (uint32_t)FONT_H > wm_client_h(wi.h))
        {
            gui_reply(sender, GUI_R_DENY);
            return;
        }
        for (i = 0; i < len; i++) /* bound: 4 */
            buf[i] = (char)(chars >> (8u * i));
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

/* Ink-only glyph: set bits are painted, clear bits keep whatever the caller
 * painted underneath. That transparent background is what makes a gradient
 * title bar possible, and `bold` double-strikes one pixel to the right —
 * the only weight an 8x16 bitmap font has. The caller guarantees the run
 * plus that one bold column stays inside the rect. */
static void ink_glyph(uint32_t *base, uint32_t stride, uint32_t x, uint32_t y, char c, uint32_t fg, int bold)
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
        {
            if ((bits & (0x80u >> gx)) == 0u)
                continue;
            dst[gx] = 0xFF000000u | fg;
            if (bold)
                dst[gx + 1u] = 0xFF000000u | fg;
        }
    }
}

/* Run of chrome text on an arbitrary surface. max_chars is the caller's
 * guarantee that the run (plus the bold column) fits the rect. */
static void ink_text(uint32_t *base, uint32_t stride, uint32_t x, uint32_t y, const char *s,
                     uint32_t max_chars, uint32_t fg, int bold)
{
    uint32_t i;
    for (i = 0; i < max_chars && s[i] != '\0'; i++) /* bound: max_chars */
        ink_glyph(base, stride, x + i * (uint32_t)FONT_W, y, s[i], fg, bold);
}

/* ---- desktop wallpaper ------------------------------------------------- */

static uint16_t desk_hill[FB_WIDTH];
/* Wallpaper skin (chrome.h ramps): 0 Bliss horizon, 1 Azul, 2 Noche. Owned
 * by this server, so a swatch in My Computer changes it for real. */
static uint32_t wall_mode = 0;

/* Bliss's hill: one broad crest just left of centre that falls away to
 * both sides, so the horizon rolls across the whole screen instead of
 * forming a straight wedge. A parabola divided by a constant is cheap and
 * smooth; the crest's flat top is where the real wallpaper's meadow lies.
 * Precomputed per column, so painting costs one compare per pixel. */
#define WALL_HILL_CREST_X 430
#define WALL_HILL_TOP 296
#define WALL_HILL_CURVE 1500

static void desktop_hill_init(void)
{
    uint32_t x;
    for (x = 0; x < (uint32_t)FB_WIDTH; x++) /* bound: 800 */
    {
        int32_t dx = (int32_t)x - WALL_HILL_CREST_X;
        int32_t y = WALL_HILL_TOP + (dx * dx) / WALL_HILL_CURVE;
        if (y > FB_HEIGHT)
            y = FB_HEIGHT;
        if (y < 0)
            y = 0;
        desk_hill[x] = (uint16_t)y;
    }
}

/* Rows the meadow takes to shade from sunlit to full shade, measured BELOW
 * the crest at each column rather than from the top of the frame: shading by
 * depth is what makes one crest read as a rounded hill. */
#define WALL_GROUND_SPAN 240u

/* Probe the wallpaper ramps at an absolute screen row. The swatch in My
 * Computer samples these at proportionally scaled rows, so the miniature
 * is a true preview rather than a second, hand-tuned gradient. */
static uint32_t wall_sky_at(uint32_t mode, uint32_t py)
{
    uint32_t horizon = chrome_wall_horizon(mode);
    if (horizon == 0u)
        horizon = 1u;
    if (py >= horizon)
        py = horizon - 1u;
    return chrome_wall_sky(mode, py, horizon);
}

/* Meadow colour at `depth` rows below the crest of that column. */
static uint32_t wall_ground_at(uint32_t mode, uint32_t depth)
{
    if (depth > WALL_GROUND_SPAN)
        depth = WALL_GROUND_SPAN;
    return chrome_wall_ground(mode, depth, WALL_GROUND_SPAN);
}

/* ---- Bliss clouds ----------------------------------------------------- *
 * Four soft white masses over the sky band. Each puff is separable, so it
 * reduces to two 1-D kernels: alpha = sum(kx[dx] * ky[dy]) >> 8. That keeps
 * the per-pixel cost at four table reads with no division, which matters
 * because a skin change repaints the whole 800x600 sky.
 *
 * Only the Bliss skin has clouds (the flat blue and the night sky do not),
 * and only rows inside the puffs' vertical extent are ever sampled.
 */
#define WALL_CLOUD_N 4
typedef struct
{
    uint16_t cx, cy, rx, ry;
} wall_cloud_t;

static const wall_cloud_t wall_clouds[WALL_CLOUD_N] = {
    {150u, 150u, 210u, 54u},
    {430u, 108u, 170u, 44u},
    {650u, 178u, 215u, 60u},
    {300u, 214u, 130u, 26u},
};
static uint16_t cloud_kx[WALL_CLOUD_N][FB_WIDTH];
static uint16_t cloud_ky[WALL_CLOUD_N][FB_HEIGHT];
/* Bottom row any puff reaches, so the sky loop can skip the lookup. */
static uint32_t wall_cloud_bot;

static uint16_t cloud_kernel(uint32_t d, uint32_t r)
{
    uint32_t v;
    if (r == 0u || d >= r)
        return 0u;
    v = 256u - (d * d * 256u) / (r * r);
    return (uint16_t)v;
}

static void wall_cloud_init(void)
{
    uint32_t k, i;
    wall_cloud_bot = 0u;
    for (k = 0; k < (uint32_t)WALL_CLOUD_N; k++) /* bound: 4 */
    {
        int32_t cx = wall_clouds[k].cx, cy = wall_clouds[k].cy;
        for (i = 0; i < (uint32_t)FB_WIDTH; i++) /* bound: 800 */
            cloud_kx[k][i] = cloud_kernel((uint32_t)((int32_t)i > cx ? (int32_t)i - cx : cx - (int32_t)i),
                                          wall_clouds[k].rx);
        for (i = 0; i < (uint32_t)FB_HEIGHT; i++) /* bound: 600 */
            cloud_ky[k][i] = cloud_kernel((uint32_t)((int32_t)i > cy ? (int32_t)i - cy : cy - (int32_t)i),
                                          wall_clouds[k].ry);
        if (wall_clouds[k].cy + wall_clouds[k].ry > wall_cloud_bot)
            wall_cloud_bot = (uint32_t)wall_clouds[k].cy + wall_clouds[k].ry;
    }
}

/* Cloud opacity (0..256) at a desktop pixel. */
static uint32_t wall_cloud_at(uint32_t px, uint32_t py)
{
    uint32_t a = 0u, k;
    if (py >= wall_cloud_bot)
        return 0u;
    for (k = 0; k < (uint32_t)WALL_CLOUD_N; k++) /* bound: 4 */
        a += ((uint32_t)cloud_kx[k][px] * (uint32_t)cloud_ky[k][py]) >> 8;
    return a > 256u ? 256u : a;
}

/* Sky colour at a desktop pixel, clouds mixed in. */
static uint32_t wall_sky_px(uint32_t mode, uint32_t px, uint32_t py)
{
    uint32_t c = wall_sky_at(mode, py);
    if (chrome_wall_mode(mode) == 0u)
    {
        uint32_t a = wall_cloud_at(px, py);
        if (a != 0u)
            c = chrome_mix(c, 0xFFFFFFu, (a * 176u) >> 8);
    }
    return c;
}

/* Meadow colour at a desktop pixel: a 1px sunlit rim on the crest, a short
 * falloff into the ramp, then the depth-shaded ground. */
static uint32_t wall_hill_px(uint32_t px, uint32_t py)
{
    uint32_t d = py - (uint32_t)desk_hill[px];
    if (d == 0u)
        return chrome_wall_rim(wall_mode);
    if (d < 4u)
        return chrome_mix(chrome_wall_rim(wall_mode), wall_ground_at(wall_mode, d - 1u), d * 64u);
    return wall_ground_at(wall_mode, d - 1u);
}

/* Paint the wallpaper inside a rect: sky above the hill, shaded meadow
 * below. Desktop icons erase their cell through this instead of recomputing
 * the whole frame, and desktop_paint() paints the same way once at boot. */
static void desktop_wall_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t r, c;
    int hill = chrome_wall_hill(wall_mode);
    for (r = 0; r < h; r++) /* bound: 600 */
    {
        uint32_t py = y + r;
        uint32_t *row;
        if (py >= (uint32_t)FB_HEIGHT)
            break;
        row = &fb[py * FB_WIDTH];
        for (c = 0; c < w; c++) /* bound: 800 */
        {
            uint32_t px = x + c;
            if (px >= (uint32_t)FB_WIDTH)
                break;
            row[px] = 0xFF000000u | ((hill && py >= (uint32_t)desk_hill[px]) ? wall_hill_px(px, py)
                                                                            : wall_sky_px(wall_mode, px, py));
        }
    }
}

/* Desktop brand, top-right on the sky. The colour follows the skin so it
 * stays readable on the dark wallpapers too. */
static void desktop_brand(void)
{
    uint32_t bx = (uint32_t)GUI_W - 12u - 12u * (uint32_t)FONT_W;
    ink_text(fb, FB_WIDTH, bx + 1u, 9u, "MoonlightOS", 12u, chrome_wall_shadow(wall_mode), 1);
    ink_text(fb, FB_WIDTH, bx, 8u, "MoonlightOS", 12u, chrome_wall_text(wall_mode), 1);
}

/* Paint the desktop once into the compositor surface: sky above the hill,
 * ground below. The console, the windows and the taskbar all composite on
 * top of it, so this runs at boot instead of every frame. */
static void desktop_paint(void)
{
    desktop_hill_init();
    wall_cloud_init();
    desktop_wall_rect(0, 0, (uint32_t)FB_WIDTH, (uint32_t)FB_HEIGHT);
    desktop_brand();
    fb_damage(0, (uint32_t)FB_HEIGHT);
}

/* Luna frame around the console's client box. Painted into the desktop
 * surface once: the console only ever repaints inside its box, so this
 * chrome survives every console clear and scroll. */
static void desktop_console_frame(void)
{
    uint32_t fx = (uint32_t)CONSOLE_PX_X - (uint32_t)CHROME_BORDER;
    uint32_t fy = (uint32_t)CONSOLE_PX_Y - (uint32_t)CHROME_H;
    uint32_t fw = (uint32_t)CONSOLE_PX_W + 2u * (uint32_t)CHROME_BORDER;
    uint32_t fh = (uint32_t)CONSOLE_PX_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER;
    uint32_t r;

    fb_fill(fx, fy, fw, fh, LUNA_FRAME);
    for (r = 0; r < (uint32_t)CHROME_H; r++) /* bound: 24 */
    {
        uint32_t inset = chrome_corner_inset(r);
        fb_fill(fx + inset, fy + r, fw - 2u * inset, 1, chrome_title_row(r, (uint32_t)CHROME_H, 1));
    }
    fb_fill(fx, fy + (uint32_t)CHROME_H - 1u, fw, 1u, LUNA_TITLE_SEP);
    ink_text(fb, FB_WIDTH, fx + (uint32_t)CHROME_TITLE_INSET + 1u,
             fy + chrome_text_y((uint32_t)CHROME_H, (uint32_t)FONT_H) + 1u, "moonsh console", 15u,
             LUNA_TITLE_SEP, 1);
    ink_text(fb, FB_WIDTH, fx + (uint32_t)CHROME_TITLE_INSET,
             fy + chrome_text_y((uint32_t)CHROME_H, (uint32_t)FONT_H), "moonsh console", 15u, LUNA_TITLE_FG, 1);
    fb_fill((uint32_t)CONSOLE_PX_X, (uint32_t)CONSOLE_PX_Y, (uint32_t)CONSOLE_PX_W, (uint32_t)CONSOLE_PX_H, con_bg);
    /* 1px bevel between the console's own pixels and its frame. */
    fb_fill((uint32_t)CONSOLE_PX_X - 1u, (uint32_t)CONSOLE_PX_Y, 1u, (uint32_t)CONSOLE_PX_H, LUNA_CLIENT_EDGE);
    fb_fill((uint32_t)CONSOLE_PX_X + (uint32_t)CONSOLE_PX_W, (uint32_t)CONSOLE_PX_Y, 1u,
            (uint32_t)CONSOLE_PX_H, LUNA_CLIENT_EDGE);
    fb_fill((uint32_t)CONSOLE_PX_X, (uint32_t)CONSOLE_PX_Y + (uint32_t)CONSOLE_PX_H,
            (uint32_t)CONSOLE_PX_W, 1u, LUNA_CLIENT_EDGE);
    /* Same 1px outline every other window gets, so the console's frame
     * separates from the wallpaper instead of bleeding into it. */
    fb_fill(fx + 2u, fy, 1u, 1u, LUNA_OUTLINE);
    fb_fill(fx + fw - 3u, fy, 1u, 1u, LUNA_OUTLINE);
    fb_fill(fx + 1u, fy + 1u, 1u, 1u, LUNA_OUTLINE);
    fb_fill(fx + fw - 2u, fy + 1u, 1u, 1u, LUNA_OUTLINE);
    fb_fill(fx, fy + 2u, 1u, fh - 2u, LUNA_OUTLINE);
    fb_fill(fx + fw - 1u, fy + 2u, 1u, fh - 2u, LUNA_OUTLINE);
    fb_fill(fx + 1u, fy + fh - 1u, fw - 2u, 1u, LUNA_OUTLINE);
}

/* ---- desktop icons ---------------------------------------------------- *
 * The icon column lives on the wallpaper (fb), right of the console frame,
 * so a click on it must be routed before the window hit-test. Selection is
 * a painted caption box; a second click on the SAME icon activates it, which
 * is the whole of "double-click" without needing a clock. */

/* Server-owned panels: window ids 2 and 3 are never created by a client,
 * so their 400x300 surfaces are painted here and they composite like any
 * other window (title bar, Close, task button, drag all come from the WM).
 * "My Computer" reports facts this server owns; "Help" documents the
 * interactions this desktop actually implements. */
#define SYSTEM_WIN_ID 2u
#define SYSTEM_WIN_X 392u
#define SYSTEM_WIN_Y 120u
#define SYSTEM_WIN_W 260u
#define SYSTEM_WIN_H 262u

_Static_assert(PANEL_MIN_CLIENT_W <= SYSTEM_WIN_W - 2u * (uint32_t)CHROME_BORDER,
               "My Computer client must hold the wallpaper swatch row");
_Static_assert(PANEL_MIN_CLIENT_H <= SYSTEM_WIN_H - (uint32_t)CHROME_H - (uint32_t)CHROME_BORDER,
               "My Computer client must hold the swatch label");
_Static_assert(PANEL_MIN_CLIENT_H <= SURF_MAX_H && PANEL_MIN_CLIENT_W <= SURF_MAX_W,
               "panel content must fit a surface");

#define HELP_WIN_ID 3u
#define HELP_WIN_X 292u
#define HELP_WIN_Y 96u
#define HELP_WIN_W 288u
#define HELP_WIN_H 244u

static int icon_selected = -1;

/* One run of panel text, four glyphs per SURF RPC-shaped write. */
static void win_text(uint32_t sid, uint32_t x, uint32_t y, const char *s, uint32_t fg)
{
    uint32_t n = 0, o;
    char chunk[4];
    while (s[n] != '\0' && n < 64u) /* bound: 64 */
        n++;
    for (o = 0; o < n; o += 4u) /* bound: 64 */
    {
        uint32_t k, len = n - o;
        if (len > 4u)
            len = 4u;
        for (k = 0; k < 4u; k++) /* bound: 4 */
            chunk[k] = (k < len) ? s[o + k] : '\0';
        surf_text_run(sid, x + o * (uint32_t)FONT_W, y, chunk, len, fg, 0xF4F3EEu);
    }
}

/* Paint a server panel's client area: cream page, navy header rule, rows. */
static void win_page(uint32_t sid, uint32_t w, uint32_t h)
{
    uint32_t cw = wm_client_w(w);
    uint32_t ch = wm_client_h(h);
    surf_fill_rect(sid, 0, 0, cw, ch, 0xF4F3EEu);
    surf_fill_rect(sid, 0, 0, cw, 3u, 0x0A246Au);
}

/* Defined with the desktop painters below; a swatch press applies the skin. */
static void desktop_repaint_wall(void);

/* Wallpaper names, indexed like the chrome.h ramps. */
static const char *const wall_names[LUNA_WALL_N] = {"Bliss", "Azul", "Noche"};

/* One wallpaper swatch: a 1px frame (navy when selected) around a miniature
 * of the skin, painted from the same ramps the desktop uses. */
static void system_swatch_paint(uint32_t i)
{
    uint32_t x = panel_swatch_x(i);
    uint32_t y = PANEL_SWATCH_Y;
    uint32_t h = PANEL_SWATCH_H - 2u;
    uint32_t w = PANEL_SWATCH_W - 2u;
    uint32_t r, c;
    int sel = (wall_mode == i);
    int hill = chrome_wall_hill(i);

    surf_fill_rect(SYSTEM_WIN_ID, x, y, PANEL_SWATCH_W, PANEL_SWATCH_H, sel ? 0x0A246Au : 0x9AA8C0u);
    /* Each swatch row samples the desktop's own ramps at the proportional
     * screen row, and each column samples desk_hill() at the proportional
     * screen column: the tile shows the wallpaper it selects. A run ends
     * where the sampled COLOUR changes (a cloud edge, a crest), so a row
     * costs a few writes instead of 42 RPCs. */
    for (r = 0; r < h; r++) /* bound: 28 */
    {
        uint32_t py = (r * (uint32_t)FB_HEIGHT) / h;
        uint32_t run_x = 0, run_len = 0, run_col = 0;

        for (c = 0; c < w; c++) /* bound: 42 */
        {
            uint32_t px = (c * (uint32_t)FB_WIDTH) / w;
            uint32_t col = (hill && py >= (uint32_t)desk_hill[px]) ? wall_hill_px(px, py)
                                                                  : wall_sky_px(i, px, py);
            if (run_len > 0u && col == run_col)
            {
                run_len++;
                continue;
            }
            if (run_len > 0u)
                surf_fill_rect(SYSTEM_WIN_ID, x + 1u + run_x, y + 1u + r, run_len, 1u, run_col);
            run_x = c;
            run_len = 1u;
            run_col = col;
        }
        if (run_len > 0u)
            surf_fill_rect(SYSTEM_WIN_ID, x + 1u + run_x, y + 1u + r, run_len, 1u, run_col);
    }
}

/* Facts this server actually owns, so the panel never invents state. */
static void system_panel_fill(void)
{
    uint32_t i, n = 0;
    char wline[12] = {'W', 'i', 'n', 'd', 'o', 'w', 's', ':', ' ', '0', '\0', '\0'};

    for (i = 0; i < (uint32_t)WM_N; i++) /* bound: WM_N */
    {
        wm_info_t wi;
        if (wm_get(i, &wi) == 0)
            n++;
    }
    wline[9] = (char)('0' + (int)(n % 10u));

    win_page(SYSTEM_WIN_ID, SYSTEM_WIN_W, SYSTEM_WIN_H);
    win_text(SYSTEM_WIN_ID, 10u, 12u, "MoonlightOS", 0x0A246Au);
    win_text(SYSTEM_WIN_ID, 10u, 30u, "S-mode microkernel", 0x203050u);
    win_text(SYSTEM_WIN_ID, 10u, 46u, "RISC-V 64-bit", 0x203050u);
    win_text(SYSTEM_WIN_ID, 10u, 64u, "Display 800x600x32", 0x203050u);
    win_text(SYSTEM_WIN_ID, 10u, 80u, "Surfaces 4 x 400x300", 0x203050u);
    win_text(SYSTEM_WIN_ID, 10u, 96u, "Input kbd + mouse", 0x203050u);
    win_text(SYSTEM_WIN_ID, 10u, 112u, wline, 0x0A246Au);

    /* Display section: the swatches are this panel's controls. */
    surf_fill_rect(SYSTEM_WIN_ID, 10u, PANEL_RULE_Y, (uint32_t)SYSTEM_WIN_W - 26u, 1u, 0xC6D6F0u);
    win_text(SYSTEM_WIN_ID, 10u, PANEL_CAPTION_Y, "Wallpaper", 0x0A246Au);
    for (i = 0; i < (uint32_t)LUNA_WALL_N; i++) /* bound: LUNA_WALL_N */
        system_swatch_paint(i);
    win_text(SYSTEM_WIN_ID, 10u, PANEL_LABEL_Y, wall_names[wall_mode], 0x203050u);
}

/* A press inside the panel's client area: apply the swatch under the
 * pointer. The desktop repaint keeps the console's pixels untouched. */
static void system_panel_click(uint32_t lx, uint32_t ly)
{
    int i = panel_swatch_hit(lx, ly);
    if (i < 0 || (uint32_t)i == wall_mode)
        return;
    wall_mode = (uint32_t)i;
    system_panel_fill();
    desktop_repaint_wall();
}

/* The desktop's own help text: every line describes a behaviour this
 * server implements, so the page cannot drift into fiction. */
static void help_panel_fill(void)
{
    uint32_t rule_y = 170u;

    win_page(HELP_WIN_ID, HELP_WIN_W, HELP_WIN_H);
    win_text(HELP_WIN_ID, 10u, 12u, "MoonlightOS desktop", 0x0A246Au);
    win_text(HELP_WIN_ID, 10u, 36u, "drag a title bar to move", 0x203050u);
    win_text(HELP_WIN_ID, 10u, 54u, "close + minimize at top right", 0x203050u);
    win_text(HELP_WIN_ID, 10u, 72u, "start opens this menu", 0x203050u);
    win_text(HELP_WIN_ID, 10u, 90u, "task button minimizes", 0x203050u);
    win_text(HELP_WIN_ID, 10u, 108u, "click an icon, then again", 0x203050u);
    win_text(HELP_WIN_ID, 10u, 126u, "type help at the moonsh prompt", 0x203050u);
    win_text(HELP_WIN_ID, 10u, 144u, "swatches change the wallpaper", 0x203050u);
    surf_fill_rect(HELP_WIN_ID, 10u, rule_y, (uint32_t)HELP_WIN_W - 26u, 1u, 0xC6D6F0u);
    win_text(HELP_WIN_ID, 10u, rule_y + 10u, "surfaces cap at 400x300", 0x5A6C8Cu);
}

/* Name a fresh window: 4 bytes per WM_TITLE write, NUL-terminated by the
 * compositor after the last chunk. */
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

/* Open a server panel: raise it when it exists, recreate it after Close. */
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

static void desktop_open_system(void)
{
    desktop_open_panel(SYSTEM_WIN_ID, SYSTEM_WIN_X, SYSTEM_WIN_Y, SYSTEM_WIN_W, SYSTEM_WIN_H,
                       "My Computer", system_panel_fill);
}

static void desktop_open_help(void)
{
    desktop_open_panel(HELP_WIN_ID, HELP_WIN_X, HELP_WIN_Y, HELP_WIN_W, HELP_WIN_H,
                       "Help", help_panel_fill);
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

/* Silver monitor glyph, blue screen, stand, then the caption. */
static void desktop_icon_paint(uint32_t i)
{
    uint32_t gx = icon_glyph_x(i), gy = icon_glyph_y(i);
    uint32_t lx = icon_label_x(i), ly = icon_label_y(i);

    /* XP selects a shortcut by tinting the caption box, not the glyph. */
    if (icon_selected == (int)i)
        fb_fill(lx - 3u, ly - 2u, 9u * (uint32_t)FONT_W + 6u, 20u, 0x316AC5u);

    fb_fill(gx, gy, (uint32_t)ICON_GLYPH, 26u, 0xC8C8C8u);
    fb_fill(gx + 2u, gy + 2u, (uint32_t)ICON_GLYPH - 4u, 18u, 0x1E52B7u);
    fb_fill(gx + 4u, gy + 4u, (uint32_t)ICON_GLYPH - 8u, 3u, 0x5B8CE6u);
    fb_fill(gx + 12u, gy + 26u, 8u, 3u, 0x808080u);
    fb_fill(gx + 6u, gy + 29u, 20u, 2u, 0xC8C8C8u);
    /* White caption with a 1px drop shadow, the way XP keeps a label
     * legible on a bright wallpaper. */
    ink_text(fb, FB_WIDTH, lx + 1u, ly + 1u, "My Computer", 11u, 0x000000u, 0);
    ink_text(fb, FB_WIDTH, lx, ly, "My Computer", 11u, 0xFFFFFFu, 0);
}

/* Restore the cell's wallpaper first, so deselecting clears the caption
 * box without touching the console's pixels or any window. */
static void desktop_icon_redraw(uint32_t i)
{
    desktop_wall_rect(icon_x(i), icon_y(i), (uint32_t)ICON_CELL_W, (uint32_t)ICON_CELL_H);
    desktop_icon_paint(i);
    fb_damage(icon_y(i), icon_y(i) + (uint32_t)ICON_CELL_H);
}

/* Repaint the desktop for a new skin. The framed console owns its pixels
 * — the console service painted them and has no repaint RPC — so that
 * rectangle is skipped instead of reconstructed; each icon cell is redrawn
 * through desktop_icon_redraw(), which restores wallpaper AND glyph. */
static void desktop_repaint_wall(void)
{
    uint32_t fx = (uint32_t)CONSOLE_PX_X - (uint32_t)CHROME_BORDER;
    uint32_t fy = (uint32_t)CONSOLE_PX_Y - (uint32_t)CHROME_H;
    uint32_t fw = (uint32_t)CONSOLE_PX_W + 2u * (uint32_t)CHROME_BORDER;
    uint32_t fh = (uint32_t)CONSOLE_PX_H + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER;
    uint32_t r, c, i;
    int hill = chrome_wall_hill(wall_mode);

    for (r = 0; r < (uint32_t)FB_HEIGHT; r++) /* bound: 600 */
    {
        uint32_t *row = &fb[r * FB_WIDTH];
        for (c = 0; c < (uint32_t)FB_WIDTH; c++) /* bound: 800 */
        {
            if (rect_contains(fx, fy, fw, fh, c, r))
                continue;
            row[c] = 0xFF000000u | ((hill && r >= (uint32_t)desk_hill[c]) ? wall_hill_px(c, r)
                                                                         : wall_sky_px(wall_mode, c, r));
        }
    }
    desktop_brand();
    for (i = 0; i < (uint32_t)ICON_N; i++) /* bound: ICON_N */
        desktop_icon_redraw(i);
    fb_damage(0, (uint32_t)FB_HEIGHT);
    frame_dirty = 1;
}

/* ---- PCI Bochs display bind ------------------------------------------- *
 * Correct ECAM scan: each PCI function occupies 256 bytes, each device    *
 * 8 functions = 2048 bytes.  The 32-bit ID register is at offset 0.       *
 * Bochs VGA: vendor = 0x1234, device = 0x1111.                            *
 * BAR0 (LFB) is already programmed by the kernel; we just verify.         */
static int gui_bind_display(void)
{
    volatile uint32_t *ecam = (volatile uint32_t *)GUI_ECAM_UVA;
    for (uint32_t dev = 0; dev < 32; dev++)
    {
        for (uint32_t fn = 0; fn < 8; fn++)
        {
            /* Byte offset into ECAM, then divide by 4 for dword index */
            uint32_t dword_off = (dev * 2048u + fn * 256u) / 4u;
            uint32_t id = ecam[dword_off]; /* vendor | (device << 16) */
            if (id == 0xFFFFFFFFu)
                continue;
            /* vendor=0x1234 at bits[15:0], device=0x1111 at bits[31:16] */
            if ((id & 0xFFFFu) != 0x1234u)
                continue;
            if ((id >> 16) != 0x1111u)
                continue;
            u_puts("GUI: Bochs VGA found (dev=");
            u_putc('0' + (char)dev);
            u_puts(")\n");
            return 1;
        }
    }
    /* No Bochs device — framebuffer is still mapped by the kernel at
     * GUI_LFB_UVA.  The kernel already programmed the BAR.  We return
     * success so the console still works (the buffer was cleared to black
     * by the kernel's fbcon_clear()).  Writes to GUI_LFB_UVA are safe. */
    u_puts("GUI: Bochs VGA not found via ECAM, using pre-mapped LFB\n");
    return 1; /* non-fatal: LFB leaf is pre-wired by kernel */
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

/* Fill a rect with 1px chamfered corners. The four corner pixels keep the
 * pixel underneath, which is what a 1px radius looks like at this size and
 * costs three runs instead of a mask. The caller must have painted what is
 * below, so the corner reveals the desktop (or the window under it). */
static void lfb_round_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    if (w < 3u || h < 3u)
    {
        lfb_fill(x, y, w, h, rgb);
        return;
    }
    lfb_fill(x + 1u, y, w - 2u, 1u, rgb);
    lfb_fill(x, y + 1u, w, h - 2u, rgb);
    lfb_fill(x + 1u, y + h - 1u, w - 2u, 1u, rgb);
}

/* One control button: rounded shell, gradient face, glyph. XP's caption
 * buttons sit 2px inside the frame; 16px here is the same proportion as
 * 21px in a 25px bar. `which` is the index chrome_btn_hit() returns, so
 * what is painted is what is clickable. */
static void lfb_button(uint32_t bx, uint32_t by, int which, int active)
{
    uint32_t r;
    uint32_t face = (uint32_t)CHROME_BTN - 2u;

    lfb_round_fill(bx, by, (uint32_t)CHROME_BTN, (uint32_t)CHROME_BTN,
                   active ? LUNA_BTN_EDGE : LUNA_FRAME_IN);
    for (r = 0; r < face; r++) /* bound: 16 */
        lfb_fill(bx + 1u, by + 1u + r, face, 1,
                 chrome_btn_row(r, face, which == CHROME_BTN_CLOSE, active));
    /* 1px gel highlight along the top of the face: XP's caption buttons
     * catch the light on their upper edge, which is what stops them from
     * reading as flat coloured squares. */
    lfb_fill(bx + 1u, by + 1u, face, 1u,
             chrome_mix(chrome_btn_row(0u, face, which == CHROME_BTN_CLOSE, active), 0xFFFFFFu, 128u));
    if (which == CHROME_BTN_CLOSE)
    {
        /* XP's X: two 8px diagonals, centred in the face. */
        for (r = 0; r < 8u; r++) /* bound: 8 */
        {
            lfb_fill(bx + 5u + r, by + 5u + r, 1, 1, 0xFFFFFFu);
            lfb_fill(bx + 12u - r, by + 5u + r, 1, 1, 0xFFFFFFu);
        }
    }
    else
    {
        /* Minimize: a short, low underscore sitting on the baseline. */
        lfb_fill(bx + 5u, by + 11u, 8u, 2u, 0xFFFFFFu);
    }
}

/* XP's 1px outline around a window, drawn after the frame so the rounded
 * top corners keep their reveal. Without it a blue frame on a blue
 * wallpaper has no edge at all. */
static void lfb_window_outline(uint32_t x, uint32_t y, uint32_t w, uint32_t h, int active)
{
    uint32_t c = active ? LUNA_OUTLINE : LUNA_OUTLINE_IN;
    uint32_t r;
    if (w < 3u || h < 3u)
        return;
    for (r = 0; r < (uint32_t)CHROME_CORNER && r < h; r++) /* bound: 3 */
    {
        uint32_t inset = chrome_corner_inset(r) - 1u;
        lfb_fill(x + inset, y + r, 1u, 1u, c);
        lfb_fill(x + w - 1u - inset, y + r, 1u, 1u, c);
    }
    if (h > (uint32_t)CHROME_CORNER)
    {
        lfb_fill(x, y + (uint32_t)CHROME_CORNER, 1u, h - (uint32_t)CHROME_CORNER, c);
        lfb_fill(x + w - 1u, y + (uint32_t)CHROME_CORNER, 1u, h - (uint32_t)CHROME_CORNER, c);
    }
    lfb_fill(x + 1u, y + h - 1u, w - 2u, 1u, c);
}

/* One window, in XP's paint order: rounded caption, 1px separation line,
 * 3px frame with a light inner bevel, then the client surface. Only the
 * topmost window gets the active (brighter) caption; the others keep the
 * same shape in a muted blue, which is how Luna distinguishes them. */
static void lfb_window(const wm_info_t *wi, int active)
{
    uint32_t cw = wm_client_w(wi->w);
    uint32_t ch = wm_client_h(wi->h);
    uint32_t cx = wm_client_x(wi->x);
    uint32_t cy = wm_client_y(wi->y);
    const uint32_t *src = surf_base(wi->id);
    uint32_t r, c, inset, edge = active ? LUNA_CLIENT_EDGE : LUNA_FRAME_IN;

    /* Body in the frame colour first; the caption and client overwrite it. */
    lfb_fill(wi->x, wi->y, wi->w, wi->h, active ? LUNA_FRAME : LUNA_FRAME_IN);
    for (r = 0; r < (uint32_t)CHROME_H; r++) /* bound: 24 */
    {
        inset = chrome_corner_inset(r);
        lfb_fill(wi->x + inset, wi->y + r, wi->w - 2u * inset, 1,
                 chrome_title_row(r, (uint32_t)CHROME_H, active));
    }
    /* Caption centred in the bar (4px above and below a 16px row), with a
     * 1px shadow like Luna's: white on white would otherwise float. */
    ink_text((uint32_t *)lfb, FB_WIDTH, wi->x + (uint32_t)CHROME_TITLE_INSET + 1u,
             wi->y + chrome_text_y((uint32_t)CHROME_H, (uint32_t)FONT_H) + 1u, wi->title,
             chrome_title_chars(wi->w), LUNA_TITLE_SEP, 1);
    ink_text((uint32_t *)lfb, FB_WIDTH, wi->x + (uint32_t)CHROME_TITLE_INSET,
             wi->y + chrome_text_y((uint32_t)CHROME_H, (uint32_t)FONT_H), wi->title,
             chrome_title_chars(wi->w), active ? LUNA_TITLE_FG : LUNA_TITLE_FG_IN, 1);
    /* Close the caption with the darker line XP puts above the client. */
    lfb_fill(wi->x, wi->y + (uint32_t)CHROME_H - 1u, wi->w, 1u,
             active ? LUNA_TITLE_SEP : LUNA_FRAME_IN);
    for (r = 0; r < (uint32_t)CHROME_BTN_COUNT; r++) /* bound: 2 */
        lfb_button(chrome_btn_x(wi->x, wi->w, r), chrome_btn_y(wi->y), (int)r, active);
    for (r = 0; r < ch; r++) /* bound: SURF_MAX_H */
        for (c = 0; c < cw; c++) /* bound: SURF_MAX_W */
            lfb[(cy + r) * FB_WIDTH + (cx + c)] = src[r * SURF_STRIDE + c];
    /* 1px light bevel inside the frame, around the client surface. */
    lfb_fill(cx - 1u, cy, 1u, ch, edge);
    lfb_fill(cx + cw, cy, 1u, ch, edge);
    lfb_fill(cx, cy + ch, cw, 1u, edge);
    lfb_window_outline(wi->x, wi->y, wi->w, wi->h, active);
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

/* Taskbar: gradient strip, Start button, one button per used window slot,
 * and the notification tray. Painted after the windows every frame, so it
 * is always the topmost chrome. */
static void lfb_taskbar(void)
{
    uint32_t ty = (uint32_t)CHROME_WORK_H;
    uint32_t r, i;
    int active_slot = wm_active();

    /* XP band: 1px highlight on top, gradient body, 1px shadow under it.
     * The terminal rows follow the same ramp so the strip reads as one
     * surface rather than a flat fill with a line drawn on it. */
    lfb_fill(0, ty, FB_WIDTH, 1u, LUNA_TASKBAR_EDGE);
    for (r = 1; r + 1u < (uint32_t)CHROME_TASKBAR_H; r++) /* bound: 28 */
        lfb_fill(0, ty + r, FB_WIDTH, 1,
                 chrome_taskbar_row(r - 1u, (uint32_t)CHROME_TASKBAR_H - 2u));
    lfb_fill(0, ty + (uint32_t)CHROME_TASKBAR_H - 1u, FB_WIDTH, 1u, LUNA_TASKBAR_SHADOW);

    /* Start button: rounded green gel, four-colour flag, label. While the
     * menu is open the button reads pressed: XP keeps it latched. */
    {
        uint32_t sx = 2u, sy = ty + 4u, sh = (uint32_t)CHROME_TASKBAR_H - 8u;
        int down = start_open;
        lfb_round_fill(sx, sy, (uint32_t)CHROME_START_W, sh, down ? LUNA_MENU_HOT_EDGE : LUNA_START_EDGE);
        for (r = 1; r + 1u < sh; r++) /* bound: 22 */
            lfb_fill(sx + 1u, sy + r, (uint32_t)CHROME_START_W - 2u, 1,
                     down ? chrome_mix(chrome_start_row(r, sh), 0x000000u, 64u) : chrome_start_row(r, sh));
        /* 1px gel highlight under the top edge, so the button reads as a
         * rounded green bar rather than a flat rectangle. */
        lfb_fill(sx + 2u, sy + 1u, (uint32_t)CHROME_START_W - 4u, 1u,
                 down ? LUNA_START_EDGE : chrome_mix(LUNA_START_EDGE, 0xFFFFFFu, 128u));
        lfb_fill(chrome_flag_x(sx), sy + 5u, 6u, 6u, LUNA_FLAG_RED);
        lfb_fill(chrome_flag_x(sx) + 7u, sy + 5u, 6u, 6u, LUNA_FLAG_GREEN);
        lfb_fill(chrome_flag_x(sx), sy + 12u, 6u, 6u, LUNA_FLAG_BLUE);
        lfb_fill(chrome_flag_x(sx) + 7u, sy + 12u, 6u, 6u, LUNA_FLAG_YELLOW);
        /* XP's label is bold white with a 1px dark-green shadow: on the gel
         * a plain white run loses its left stem. */
        ink_text((uint32_t *)lfb, FB_WIDTH, chrome_start_text_x(sx) + 1u,
                 sy + chrome_text_y(sh, (uint32_t)FONT_H) + 1u, "start", 5u, LUNA_START_SHADOW, 1);
        ink_text((uint32_t *)lfb, FB_WIDTH, chrome_start_text_x(sx),
                 sy + chrome_text_y(sh, (uint32_t)FONT_H), "start", 5u, LUNA_TASKBAR_FG, 1);
    }

    /* One button per used slot; a minimized window keeps its button. The
     * active window's button is pressed into the bar, exactly like XP. */
    for (i = 0; i < (uint32_t)WM_N; i++) /* bound: 4 */
    {
        wm_info_t wi;
        uint32_t bx = chrome_taskbtn_x(i);
        uint32_t by = ty + 4u;
        uint32_t bh = (uint32_t)CHROME_TASKBAR_H - 8u;
        int down;
        if (wm_get(i, &wi) != 0)
            continue;
        /* XP presses only the ACTIVE window's button. A minimized window
         * keeps a raised button - that button is what brings it back, so
         * painting it pressed would claim a focus it does not have. */
        down = ((int)i == active_slot) && !wm_minimized(i);
        lfb_round_fill(bx, by, (uint32_t)CHROME_TASKBTN_W, bh,
                       down ? LUNA_TASKBAR_SHADOW : LUNA_TASKBTN_EDGE);
        if (down)
        {
            /* Pressed: a dark top line reads as inset into the bar, where a
             * flat fill at the bar's own mid-tone would disappear. */
            lfb_fill(bx + 1u, by + 1u, (uint32_t)CHROME_TASKBTN_W - 2u, 1u, LUNA_TASKBAR_SHADOW);
            lfb_fill(bx + 1u, by + 2u, (uint32_t)CHROME_TASKBTN_W - 2u, bh - 3u, LUNA_TASKBTN_ACTIVE);
            lfb_fill(bx + 1u, by + bh - 1u, (uint32_t)CHROME_TASKBTN_W - 2u, 1u, LUNA_TASKBTN_EDGE);
        }
        else
        {
            for (r = 1; r + 1u < bh; r++) /* bound: 22 */
                lfb_fill(bx + 1u, by + r, (uint32_t)CHROME_TASKBTN_W - 2u, 1,
                         chrome_vgrad(LUNA_TASKBTN_TOP, LUNA_TASKBTN_BOT, r, bh));
        }
        ink_text((uint32_t *)lfb, FB_WIDTH, bx + 5u, by + chrome_text_y(bh, (uint32_t)FONT_H), wi.title, 11u,
                 LUNA_TASKBAR_FG, 0);
    }

    /* Notification area: a 1px divider, then the lighter tray with the
     * display-mode badge. */
    {
        uint32_t tx = chrome_tray_x();
        lfb_fill(tx + 1u, ty + 1u, (uint32_t)CHROME_TRAY_W - 1u, (uint32_t)CHROME_TASKBAR_H - 1u,
                 LUNA_TRAY_BOT);
        for (r = 0; r + 1u < (uint32_t)CHROME_TASKBAR_H - 1u; r++) /* bound: 28 */
            lfb_fill(tx + 2u, ty + 1u + r, (uint32_t)CHROME_TRAY_W - 2u, 1,
                     chrome_tray_row(r, (uint32_t)CHROME_TASKBAR_H - 2u));
        lfb_fill(tx, ty + 3u, 1u, (uint32_t)CHROME_TASKBAR_H - 6u, LUNA_TASKBAR_SHADOW);
        ink_text((uint32_t *)lfb, FB_WIDTH, tx + 8u,
                 ty + chrome_text_y((uint32_t)CHROME_TASKBAR_H, (uint32_t)FONT_H), "800x600", 7u,
                 LUNA_TASKBAR_FG, 0);
    }
}

/* Menu entry glyphs: a monitor for My Computer, a blue help tile for
 * Help and Support. Both are painted inside a CHROME_MENU_GLYPH box, so
 * the label column never shifts between rows. */
static void menu_glyph(uint32_t gx, uint32_t gy, int which)
{
    uint32_t g = (uint32_t)CHROME_MENU_GLYPH;
    if (which == 0)
    {
        lfb_fill(gx, gy, g, g - 4u, 0xC8C8C8u);
        lfb_fill(gx + 2u, gy + 2u, g - 4u, g - 10u, 0x1E52B7u);
        lfb_fill(gx + 4u, gy + 4u, g - 8u, 2u, 0x5B8CE6u);
        lfb_fill(gx + 7u, gy + g - 2u, 6u, 2u, 0x808080u);
        return;
    }
    lfb_fill(gx, gy, g, g, 0x0A4FBFu);
    lfb_fill(gx + 1u, gy + 1u, g - 2u, g - 2u, 0x2A6FE0u);
    ink_glyph((uint32_t *)lfb, FB_WIDTH, gx + 6u, gy + 2u, '?', 0xFFFFFFu, 0);
}

/* Start menu: XP's shape with this server's own entries. The header is a
 * gradient strip, each row is a full-width band whose hover fill comes
 * from chrome_menu_hit() (the same geometry a click uses), and the footer
 * is the blue strip with the dismissal hint. */
static void lfb_start_panel(int hover)
{
    uint32_t px = 2u, py = chrome_panel_y();
    uint32_t r;
    static const char *const labels[CHROME_MENU_N] = {"My Computer", "Help and Support", "Restart",
                                                      "Turn Off Computer"};

    /* XP separates the shutdown block from the program list with a hairline
     * above it, and gives those rows no icon box. */
    lfb_fill(px + 8u, chrome_menu_row_y(2u) - 3u, (uint32_t)CHROME_PANEL_W - 16u, 1u, LUNA_PANEL_RULE);

    lfb_fill(px, py, (uint32_t)CHROME_PANEL_W, (uint32_t)CHROME_PANEL_H, LUNA_PANEL_BODY);
    for (r = 0; r < (uint32_t)CHROME_PANEL_HEAD; r++) /* bound: 24 */
        lfb_fill(px, py + r, (uint32_t)CHROME_PANEL_W, 1,
                 chrome_vgrad(LUNA_PANEL_TOP, LUNA_PANEL_BOT, r, (uint32_t)CHROME_PANEL_HEAD));
    ink_text((uint32_t *)lfb, FB_WIDTH, px + 8u, py + chrome_text_y((uint32_t)CHROME_PANEL_HEAD, (uint32_t)FONT_H), "MoonlightOS v2", 14u, LUNA_TITLE_FG, 1);
    lfb_fill(px + 1u, py + (uint32_t)CHROME_PANEL_HEAD, (uint32_t)CHROME_PANEL_W - 2u, 1u, LUNA_PANEL_RULE);

    for (r = 0; r < (uint32_t)CHROME_MENU_N; r++) /* bound: 2 */
    {
        uint32_t ry = chrome_menu_row_y(r);
        uint32_t ty = ry + chrome_text_y((uint32_t)CHROME_MENU_ROW_H, (uint32_t)FONT_H);
        int hot = ((int)r == hover);
        if (hot)
        {
            lfb_fill(px + 2u, ry, (uint32_t)CHROME_PANEL_W - 4u, (uint32_t)CHROME_MENU_ROW_H, LUNA_MENU_HOT);
            lfb_fill(px + 2u, ry, (uint32_t)CHROME_PANEL_W - 4u, 1u, LUNA_MENU_HOT_EDGE);
            lfb_fill(px + 2u, ry + (uint32_t)CHROME_MENU_ROW_H - 1u, (uint32_t)CHROME_PANEL_W - 4u, 1u, LUNA_MENU_HOT_EDGE);
        }
        if (chrome_menu_action(r) == CHROME_MENU_ACT_COMPUTER || chrome_menu_action(r) == CHROME_MENU_ACT_HELP)
            menu_glyph(px + (uint32_t)CHROME_MENU_GLYPH_X,
                       ry + ((uint32_t)CHROME_MENU_ROW_H - (uint32_t)CHROME_MENU_GLYPH) / 2u, (int)r);
        ink_text((uint32_t *)lfb, FB_WIDTH, px + (uint32_t)CHROME_MENU_TEXT_X, ty, labels[r], 19u,
                 hot ? LUNA_TITLE_FG : LUNA_PANEL_TEXT, 0);
    }

    lfb_fill(px + 8u, chrome_menu_foot_y() - 8u, (uint32_t)CHROME_PANEL_W - 16u, 1u, LUNA_PANEL_RULE);
    for (r = 0; r < (uint32_t)CHROME_MENU_FOOT_H; r++) /* bound: 22 */
        lfb_fill(px, chrome_menu_foot_y() + r, (uint32_t)CHROME_PANEL_W, 1,
                 chrome_vgrad(LUNA_PANEL_TOP, LUNA_PANEL_BOT, r, (uint32_t)CHROME_MENU_FOOT_H));
    ink_text((uint32_t *)lfb, FB_WIDTH, px + 8u, chrome_menu_foot_y() + chrome_text_y((uint32_t)CHROME_MENU_FOOT_H, (uint32_t)FONT_H), "Click outside to close", 22u, LUNA_TITLE_FG, 0);

    /* 1px blue edge: without it the panel's white body bleeds into a white
     * window behind it, which XP's menus never do. */
    lfb_fill(px, py, (uint32_t)CHROME_PANEL_W, 1u, LUNA_MENU_HOT_EDGE);
    lfb_fill(px, py + (uint32_t)CHROME_PANEL_H - 1u, (uint32_t)CHROME_PANEL_W, 1u, LUNA_MENU_HOT_EDGE);
    lfb_fill(px, py, 1u, (uint32_t)CHROME_PANEL_H, LUNA_MENU_HOT_EDGE);
    lfb_fill(px + (uint32_t)CHROME_PANEL_W - 1u, py, 1u, (uint32_t)CHROME_PANEL_H, LUNA_MENU_HOT_EDGE);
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

/* Compose the frame: terminal surface, then windows bottom-to-top, then
 * the pointer. Only paint-order matters; the terminal surface keeps the
 * pixels windows cover, so raising/destroying one always recomposes
 * correctly.
 *
 * A window operation needs the full frame (chrome and z-order changed).
 * Console paint only changed terminal rows, so present copies those rows
 * and re-blits the windows that intersect them: one glyph run costs 800
 * x 16 pixels instead of the whole 1.9 MB frame. */
/* Paint window `id` when its outer rect intersects rows [y0, y1). The
 * caller either passes the whole frame or repaints every window, so a
 * window's own rect is never clipped: the chrome is opaque by design. */
static void lfb_paint_window(uint32_t id, uint32_t y0, uint32_t y1, int active)
{
    wm_info_t wi;
    if (wm_get(id, &wi) != 0)
        return;
    if (wi.y >= y1 || wi.y + wi.h <= y0)
        return;
    lfb_window(&wi, (int)id == active);
}

static void gui_present(void)
{
    uint32_t ids[WM_N];
    int n = wm_order(ids, WM_N);
    int active = wm_active();

    if (frame_dirty)
    {
        uint32_t i;
        for (i = 0; i < (uint32_t)FB_PIXELS; i++) /* bound: 480000 */
            lfb[i] = fb[i];
        for (int k = 0; k < n; k++) /* bound: WM_N */
            lfb_paint_window(ids[k], 0u, (uint32_t)FB_HEIGHT, active);
    }
    else if (dirty_y0 < dirty_y1)
    {
        uint32_t y;
        int overlapped = 0;
        for (y = dirty_y0; y < dirty_y1; y++) /* bound: 600 */
        {
            uint32_t i;
            for (i = 0; i < (uint32_t)FB_WIDTH; i++) /* bound: 800 */
                lfb[y * FB_WIDTH + i] = fb[y * FB_WIDTH + i];
        }
        /* A window paints its WHOLE rect, so repainting only the ones that
         * intersect the damaged rows would let a lower window overdraw a
         * higher one that sits just outside the band. When any window is
         * touched, repaint them all in z-order: that restores the correct
         * stacking everywhere, while the frame copy above stays incremental. */
        for (int k = 0; k < n; k++) /* bound: WM_N */
        {
            wm_info_t wi;
            if (wm_get(ids[k], &wi) != 0)
                continue;
            if (wi.y < dirty_y1 && wi.y + wi.h > dirty_y0)
                overlapped = 1;
        }
        if (overlapped)
            for (int k = 0; k < n; k++) /* bound: WM_N */
                lfb_paint_window(ids[k], 0u, (uint32_t)FB_HEIGHT, active);
    }
    lfb_taskbar();
    if (start_open)
        lfb_start_panel(menu_hover);
    cursor_saved = 0;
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
            desktop_open_system();
            break;
        case CHROME_MENU_ACT_HELP:
            desktop_open_help();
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
                desktop_open_system();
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
    /* The server owns window 2's content, so a press inside its client area
     * is routed to the panel's own controls (the wallpaper swatches). */
    if ((uint32_t)slot == SYSTEM_WIN_ID && px >= wm_client_x(wi.x) && py >= wm_client_y(wi.y) &&
        px < wm_client_x(wi.x) + wm_client_w(wi.w) && py < wm_client_y(wi.y) + wm_client_h(wi.h))
        system_panel_click(px - wm_client_x(wi.x), py - wm_client_y(wi.y));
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

    /* 1. Bind the Bochs display (fail-soft) */
    gui_bind_display();

    /* 2. Paint the desktop: wallpaper, then the console's Luna frame. The
     * console service fills its own client box when it starts. */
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
