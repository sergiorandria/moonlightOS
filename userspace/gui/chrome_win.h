/* userspace/gui/chrome_win.h - chrome-owned modal window registry (model).
 *
 * Server-owned dialogs (message box, Run dialog, future file dialogs) are
 * not WM windows: they have no surface, no z-order slot and no owner app.
 * What they share is a lifecycle the input paths must respect — while one
 * is open it paints last, swallows presses and keys, and blocks input to
 * everything below it. That lifecycle is a descriptor table, so adding a
 * modal is one row (open test + paint + press + key), not another branch
 * scattered through the server's press/key routing. The table itself lives
 * in gui_hw.c (its painters touch the frame); this header owns the
 * descriptor shape and the pure selection logic over it.
 *
 * Order is paint order (bottom first); selection scans topmost-first, so
 * the LAST open entry wins. `over_taskbar` marks entries that also swallow
 * taskbar presses (the message box): press dispatch asks for them before
 * the taskbar hit test and for the rest after it (the Run dialog still
 * lets the taskbar work). Non-modal overlays (Start panel, menu popups)
 * are deliberately not registry entries.
 *
 * Portable C99, stdint.h only, no host calls: tests/test_gui.c drives the
 * selection against a fake table.
 */
#ifndef GUI_CHROME_WIN_H
#define GUI_CHROME_WIN_H

#include <stdint.h>

typedef struct
{
    const char *name;
    int (*is_open)(void);
    void (*paint)(void);
    int (*press)(uint32_t px, uint32_t py); /* 1 = consumed */
    int (*key)(uint16_t code, int pressed); /* 1 = consumed */
    int over_taskbar;
} chrome_win_t;

/* Selection modes for chrome_win_pick(). */
#define CHROME_WIN_ANY 0    /* topmost open entry, flag ignored (keys) */
#define CHROME_WIN_UNDER 1  /* topmost open entry not over the taskbar */
#define CHROME_WIN_OVER 2   /* topmost open entry over the taskbar */

/* Index of the topmost open entry for `mode`, or -1 when none is open.
 * Pure: reads only the table and each entry's is_open(). */
static inline int chrome_win_pick(const chrome_win_t *t, uint32_t n, int mode)
{
    int i;
    if (!t)
        return -1;
    for (i = (int)n - 1; i >= 0; i--) /* bound: registry size */
    {
        if (mode == CHROME_WIN_OVER && !t[i].over_taskbar)
            continue;
        if (mode == CHROME_WIN_UNDER && t[i].over_taskbar)
            continue;
        if (t[i].is_open())
            return i;
    }
    return -1;
}

#endif /* GUI_CHROME_WIN_H */
