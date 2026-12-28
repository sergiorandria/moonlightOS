/*
 * gui_hw_config.h - display geometry, IRQ bits, UART registers and input-ready state.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the GUI server single-TU build. Not standalone: shares the headers included before it in gui_hw.c.
 */
#ifndef GUI_HW_CONFIG_H
#define GUI_HW_CONFIG_H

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

#endif /* GUI_HW_CONFIG_H */
