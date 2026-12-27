/*
 * gui_hw_launch.h - app launch helpers, failure message box and desktop open commands.
 *
 * Verbatim split from gui_hw_desktop.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_LAUNCH_H
#define GUI_HW_LAUNCH_H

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

#endif /* GUI_HW_LAUNCH_H */
