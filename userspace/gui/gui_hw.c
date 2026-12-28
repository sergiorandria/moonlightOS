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

#include "gui_hw_config.h"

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
#include "gui_main_boot.h"

#include "gui_main_input.h"
#include "gui_main_render.h"

#include "gui_main_present.h"
    }
}
