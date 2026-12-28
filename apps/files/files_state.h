/*
 * files_state.h - window state and shared drawing helpers.
 *
 * Verbatim split from apps/files/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares window state,
 * explorer model and painting helpers defined in earlier headers.
 */
#ifndef APPS_FILES_STATE_H
#define APPS_FILES_STATE_H

static app_t app;
static ex_state_t ex;
/* Window per role: EX_ROLE_FILES and EX_ROLE_TRASH. APP_NO_WIN until the
 * role has been asked for (or after the server closed it). */
static uint32_t role_win[2] = {APP_NO_WIN, APP_NO_WIN};
/* One selection per window, like the hosted pair: a row highlighted in
 * File System is not a row highlighted in Trash. */
static int ex_sel = -1;
static int tr_sel = -1;

static void fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    app_fill(&app, x, y, w, h, rgb);
}

/* The node under the File System selection, or EX_NONE. */
static uint32_t ex_sel_id(void)
{
    return ex_sel >= 0 ? ex_child_nth(&ex, ex.folder, (uint32_t)ex_sel) : (uint32_t)EX_NONE;
}

/* "<n> <noun>" for a status bar; the caller owns the buffer. */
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

#endif /* APPS_FILES_STATE_H */
