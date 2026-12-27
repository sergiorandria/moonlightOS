/*
 * gui_hw_consolewin.h - console window geometry and creation.
 *
 * Verbatim split from gui_hw_desktop.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_CONSOLEWIN_H
#define GUI_HW_CONSOLEWIN_H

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

#endif /* GUI_HW_CONSOLEWIN_H */
