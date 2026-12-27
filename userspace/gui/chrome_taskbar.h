/*
 * chrome_taskbar.h - taskbar, tray, Start panel and menu hit tests.
 *
 * Verbatim split from chrome.h; included only by that header. Not
 * standalone: shares palette and layout constants defined in earlier
 * unity headers.
 */
#ifndef GUI_CHROME_TASKBAR_H
#define GUI_CHROME_TASKBAR_H

/* ---- taskbar geometry -------------------------------------------------- */

static inline int chrome_in_taskbar(uint32_t py)
{
    return py >= (uint32_t)CHROME_WORK_H;
}

static inline int chrome_in_start(uint32_t px, uint32_t py)
{
    if (!chrome_in_taskbar(py))
        return 0;
    return px >= 2u && px < 2u + (uint32_t)CHROME_START_W;
}

/* Button i of the taskbar's window strip. The strip has a FIXED left edge
 * and a right edge at the notification area, so the buttons share what is
 * left: `count` open windows each get `area/count`, capped at the classic
 * 110 px so a one- or two-window bar does not grow comically wide. Four
 * windows therefore keep the 98 geometry (110 px at x=76,188,300,412) and
 * eight still fit before the tray, which is what lets every open window own
 * a button instead of only the first few. */
#define CHROME_TASKBTN_MIN_W 40

static inline uint32_t chrome_taskbtn_strip_x(void)
{
    return 2u + (uint32_t)CHROME_START_W + 4u;
}

/* Mirrors chrome_tray_x(): the tray is a function of GUI_W, defined below
 * because its geometry lives with the notification area. */
static inline uint32_t chrome_taskbtn_area_w(void)
{
    return (uint32_t)GUI_W - (uint32_t)CHROME_TRAY_W - 4u - chrome_taskbtn_strip_x();
}

static inline uint32_t chrome_taskbtn_w(uint32_t count)
{
    uint32_t slot, w;
    if (count == 0u)
        return (uint32_t)CHROME_TASKBTN_W;
    slot = chrome_taskbtn_area_w() / count;
    w = (slot > (uint32_t)CHROME_TASKBTN_GAP) ? slot - (uint32_t)CHROME_TASKBTN_GAP
                                              : (uint32_t)CHROME_TASKBTN_MIN_W;
    if (w > (uint32_t)CHROME_TASKBTN_W)
        w = (uint32_t)CHROME_TASKBTN_W;
    return w;
}

static inline uint32_t chrome_taskbtn_x(uint32_t index, uint32_t count)
{
    return chrome_taskbtn_strip_x() +
           index * (chrome_taskbtn_w(count) + (uint32_t)CHROME_TASKBTN_GAP);
}

/* Start button contents: flag block then label, both derived from the
 * button so widening it moves them together. */
static inline uint32_t chrome_flag_x(uint32_t sx)
{
    return sx + 7u;
}

static inline uint32_t chrome_start_text_x(uint32_t sx)
{
    return sx + 24u;
}

/* Index of the task button containing px, or -1. `count` is the number of
 * open windows; the caller maps the index to a window id. */
static inline int chrome_taskbtn_hit(uint32_t px, uint32_t py, uint32_t count)
{
    uint32_t i, w;
    if (!chrome_in_taskbar(py))
        return -1;
    if (chrome_taskbtn_strip_x() > px)
        return -1;
    w = chrome_taskbtn_w(count);
    for (i = 0; i < count; i++) /* bound: WM_N */
    {
        uint32_t bx = chrome_taskbtn_x(i, count);
        if (px >= bx && px < bx + w)
            return (int)i;
    }
    return -1;
}

static inline uint32_t chrome_tray_x(void)
{
    return (uint32_t)GUI_W - (uint32_t)CHROME_TRAY_W;
}

/* Left edge of status widget i inside the tray. Paint-only geometry: no
 * press is routed to the notification area (Windows opens the clock's
 * calendar there; this build shows the time and nothing else). */
static inline uint32_t chrome_tray_icon_x(uint32_t i)
{
    return chrome_tray_x() + (uint32_t)CHROME_TRAY_PAD +
           i * ((uint32_t)CHROME_TRAY_ICON_W + (uint32_t)CHROME_TRAY_ICON_GAP);
}

/* Right edge of the time string: the clock is right-aligned so a change from
 * "9:05" to "10:05" grows to the left and the tray edge never moves. */
static inline uint32_t chrome_tray_clock_right(void)
{
    return chrome_tray_x() + (uint32_t)CHROME_TRAY_W - (uint32_t)CHROME_TRAY_CLOCK_RIGHT;
}

/* Start panel sits on the taskbar's left edge, flush with it: the menu and
 * the bar read as one piece, so a gap here would look like a floating panel. */
static inline uint32_t chrome_panel_y(void)
{
    return (uint32_t)CHROME_WORK_H - (uint32_t)CHROME_PANEL_H;
}

static inline int chrome_in_panel(uint32_t px, uint32_t py)
{
    return px >= 2u && px < 2u + (uint32_t)CHROME_PANEL_W && py >= chrome_panel_y() &&
           py < chrome_panel_y() + (uint32_t)CHROME_PANEL_H;
}

/* Top row of menu entry i in screen space. */
static inline uint32_t chrome_menu_row_y(uint32_t i)
{
    return chrome_panel_y() + (uint32_t)CHROME_MENU_TOP + i * (uint32_t)CHROME_MENU_ROW_H;
}

static inline uint32_t chrome_menu_foot_y(void)
{
    return chrome_panel_y() + (uint32_t)CHROME_PANEL_H - (uint32_t)CHROME_MENU_FOOT_H;
}

/* Menu entry under the pointer, 0..CHROME_MENU_N-1, or -1. A pointer in
 * the header, the gaps or the footer is over no entry, so a click there
 * only dismisses the menu. */
static inline int chrome_menu_hit(uint32_t px, uint32_t py)
{
    uint32_t i;
    if (!chrome_in_panel(px, py))
        return -1;
    if (px < 2u + 4u || px >= 2u + (uint32_t)CHROME_PANEL_W - 4u)
        return -1;
    for (i = 0; i < (uint32_t)CHROME_MENU_N; i++) /* bound: CHROME_MENU_N */
    {
        uint32_t y = chrome_menu_row_y(i);
        if (py >= y && py < y + (uint32_t)CHROME_MENU_ROW_H)
            return (int)i;
    }
    return -1;
}

#endif /* GUI_CHROME_TASKBAR_H */
