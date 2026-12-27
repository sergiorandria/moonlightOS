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

#include "gui_hw_io.h"
#include "gui_hw_fb.h"
#include "gui_hw_console.h"
#include "gui_hw_rpc.h"
#include "gui_hw_state.h"
#include "gui_hw_wm.h"
#include "gui_hw_wm_rpc.h"
#include "gui_hw_desktop.h"
#include "gui_hw_compositor.h"
#include "gui_hw_taskbar.h"
#include "gui_hw_modals.h"
#include "gui_hw_present.h"
#include "gui_hw_mouse.h"
#include "gui_hw_keyboard.h"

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
