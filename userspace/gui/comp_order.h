/*
 * comp_order.h - z-order paint list and visible-window count.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_ORDER_H
#define GUI_COMP_ORDER_H

/* Insertion sort by z (WM_N <= 4) over ids; bottom first so the caller
 * paints in order and the last write is the top window. Minimized windows
 * are absent from the paint list. Ids only: a wm_info_t copy would make
 * the compiler emit a memcpy into the freestanding link. */
int wm_order(uint32_t *out, int cap)
{
    uint32_t tmp[WM_N];
    int n = 0;
    if (!out || cap <= 0)
        return 0;
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        int j;
        if (!wm_win[i].used || wm_win[i].minimized)
            continue;
        for (j = n; j > 0; j--)
        { /* bound: WM_N - 1 */
            if (wm_win[tmp[j - 1]].z <= wm_win[i].z)
                break;
            tmp[j] = tmp[j - 1];
        }
        tmp[j] = (uint32_t)i;
        n++;
    }
    if (n > cap)
        n = cap;
    for (int i = 0; i < n; i++) /* bound: WM_N */
        out[i] = tmp[i];
    return n;
}

/* Number of windows that still contribute visible pixels. */
int wm_compose(void)
{
    int n = 0;
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        if (wm_win[i].used && wm_visible(i))
            n++;
    }
    return n;
}

#endif /* GUI_COMP_ORDER_H */
