/*
 * gui_hw_desktop.h - desktop chrome, icons, launch helpers and display bind.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_DESKTOP_H
#define GUI_HW_DESKTOP_H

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

#endif /* GUI_HW_DESKTOP_H */
