/*
 * gui_hw_taskbar_blit.h - pointer paint and desktop-layer row blit.
 *
 * Verbatim split from gui_hw_taskbar.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_TASKBAR_BLIT_H
#define GUI_HW_TASKBAR_BLIT_H

/* Draw the arrow into the back frame at the clamped pointer position. A
 * pure painter: it owns no pixels and restores nothing, because the frame
 * it draws on has just been composed from scratch. */
static void cursor_draw(void)
{
    int x = mouse.x, y = mouse.y;
    if (x > FB_WIDTH - CURSOR_PX)
        x = FB_WIDTH - CURSOR_PX;
    if (y > FB_HEIGHT - CURSOR_PX)
        y = FB_HEIGHT - CURSOR_PX;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    cursor_render(lfb, x, y);
}

/* Desktop-layer pixel for a fully composed frame. The console's pixels
 * live in its own surface now, so the desktop rectangle at its home rect
 * is plain wallpaper again — no substitution case remains. */
static uint32_t desktop_px(uint32_t x, uint32_t y)
{
    return fb[y * FB_WIDTH + x];
}

/* Desktop-layer copy for rows [y0, y1) of the back frame, leaving the
 * rectangles of the windows that will be painted on top untouched.
 *
 * The desktop surface is the bottom layer, so a plain full-frame copy paints
 * bare desktop over every window first and only then puts the windows back:
 * for as long as that walk takes, the screen shows the desktop with the
 * windows missing, which is the flash seen on a click. Skipping their rects
 * removes it - a window is drawn only by its own opaque painter, and the
 * pixels under it stay that window's until it moves or closes. */
static void lfb_blit_desktop(const wm_info_t *win, int n, uint32_t y0, uint32_t y1)
{
    uint32_t y;
    if (y0 > (uint32_t)FB_HEIGHT)
        y0 = (uint32_t)FB_HEIGHT;
    if (y1 > (uint32_t)FB_HEIGHT)
        y1 = (uint32_t)FB_HEIGHT;
    for (y = y0; y < y1; y++) /* bound: 600 */
    {
        uint32_t xs[WM_N], xe[WM_N];
        uint32_t cur = 0;
        int m = 0, k;
        /* Covered spans on this row, sorted by start. At most WM_N of them,
         * so insertion sort is the whole story. */
        for (k = 0; k < n; k++) /* bound: WM_N */
        {
            uint32_t s, e;
            int j;
            if (y < win[k].y || y >= win[k].y + win[k].h)
                continue;
            s = win[k].x;
            e = win[k].x + win[k].w;
            j = m;
            while (j > 0 && xs[j - 1] > s) /* bound: WM_N */
            {
                xs[j] = xs[j - 1];
                xe[j] = xe[j - 1];
                j--;
            }
            xs[j] = s;
            xe[j] = e;
            m++;
        }
        for (k = 0; k < m; k++) /* bound: WM_N */
        {
            uint32_t s = xs[k] > (uint32_t)FB_WIDTH ? (uint32_t)FB_WIDTH : xs[k];
            uint32_t e = xe[k] > (uint32_t)FB_WIDTH ? (uint32_t)FB_WIDTH : xe[k];
            for (; cur < s; cur++) /* bound: 800 */
                lfb[y * FB_WIDTH + cur] = desktop_px(cur, y);
            if (e > cur)
                cur = e; /* overlapping rects: the later end wins */
        }
        for (; cur < (uint32_t)FB_WIDTH; cur++) /* bound: 800 */
            lfb[y * FB_WIDTH + cur] = desktop_px(cur, y);
    }
}

#endif /* GUI_HW_TASKBAR_BLIT_H */
