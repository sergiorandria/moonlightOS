/*
 * app_menu.h - menu bar, item and separator RPC helpers.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_MENU_H
#define APP_MENU_H

/* ---- menus ------------------------------------------------------------- *
 * One record per call, in the order the app wants them: a bar first, then
 * its items and separators. Indexes are the app's own; the server stores
 * them by index and paints/hit-tests what it was given. */
static inline int app_menu(app_t *a, uint32_t kind, uint32_t bar, uint32_t item,
                           uint32_t cmd, uint32_t flags, const char *label)
{
    uint64_t m[4];
    if (a->win == APP_NO_WIN)
        return -1;
    m[0] = GUI_RPC_W0(GUI_RPC_WM_MENU, a->win);
    m[1] = menu_w1(kind, bar, item, cmd, flags);
    m[2] = menu_label_word(label, 0);
    m[3] = menu_label_word(label, 1);
    return app_call(a, m) < 0 ? -1 : 0;
}

static inline int app_menu_bar(app_t *a, uint32_t bar, const char *label)
{
    return app_menu(a, MENU_KIND_BAR, bar, 0u, 0u, 0u, label);
}

static inline int app_menu_item(app_t *a, uint32_t bar, uint32_t item, uint32_t cmd,
                                uint32_t flags, const char *label)
{
    return app_menu(a, MENU_KIND_ITEM, bar, item, cmd, flags, label);
}

static inline int app_menu_sep(app_t *a, uint32_t bar, uint32_t item)
{
    return app_menu(a, MENU_KIND_SEP, bar, item, 0u, 0u, 0);
}

#endif /* APP_MENU_H */
