/*
 * chrome_fdlg.h - common file dialog metrics and hit tests.
 *
 * Verbatim split from chrome.h; included only by that header. Not
 * standalone: shares palette and layout constants defined in earlier
 * unity headers.
 */
#ifndef GUI_CHROME_FDLG_H
#define GUI_CHROME_FDLG_H

/* ---- common file dialog (open/save) ------------------------------------- *
 * The third server-owned modal: the explorer folder list, a name field and
 * the Open/Save + Cancel pair, composed from the same 75x23 buttons and
 * centered-box layout as the Run/message boxes. The list holds at most
 * CHROME_FDLG_ROWS live children (the fixed tree never has more under one
 * folder), so no scrolling exists. */
#define CHROME_FDLG_W 360
#define CHROME_FDLG_H 232
#define CHROME_FDLG_MARGIN 12
#define CHROME_FDLG_ROWS 6
#define CHROME_FDLG_ROW_H 20u
#define CHROME_FDLG_NAME_MAX 63u /* characters, excluding the NUL */
#define CHROME_FDLG_BTN_ACCEPT 0
#define CHROME_FDLG_BTN_CANCEL 1
#define CHROME_FDLG_BTN_COUNT 2

static inline uint32_t chrome_fdlg_x(void)
{
    return ((uint32_t)GUI_W - (uint32_t)CHROME_FDLG_W) / 2u;
}

static inline uint32_t chrome_fdlg_y(void)
{
    return ((uint32_t)CHROME_WORK_H - (uint32_t)CHROME_FDLG_H) / 2u;
}

static inline uint32_t chrome_fdlg_list_x(void)
{
    return chrome_fdlg_x() + (uint32_t)CHROME_FDLG_MARGIN;
}

static inline uint32_t chrome_fdlg_list_y(void)
{
    return chrome_fdlg_y() + (uint32_t)CHROME_H + 8u;
}

static inline uint32_t chrome_fdlg_list_w(void)
{
    return (uint32_t)CHROME_FDLG_W - 2u * (uint32_t)CHROME_FDLG_MARGIN;
}

static inline uint32_t chrome_fdlg_list_h(void)
{
    return (uint32_t)CHROME_FDLG_ROWS * CHROME_FDLG_ROW_H;
}

/* Row index under py within the list, or -1 (above/below the list, or at
 * or past `nrows` live children). */
static inline int chrome_fdlg_row_at(uint32_t py, uint32_t nrows)
{
    uint32_t y = chrome_fdlg_list_y();
    uint32_t r;
    if (py < y)
        return -1;
    r = (py - y) / CHROME_FDLG_ROW_H;
    if (r >= (uint32_t)CHROME_FDLG_ROWS || r >= nrows)
        return -1;
    return (int)r;
}

/* The Up button, left of the name field (folder navigation). */
#define CHROME_FDLG_UP_W 40u
static inline uint32_t chrome_fdlg_field_y(void)
{
    return chrome_fdlg_list_y() + chrome_fdlg_list_h() + 12u;
}

static inline uint32_t chrome_fdlg_up_x(void)
{
    return chrome_fdlg_list_x();
}

static inline int chrome_fdlg_up_hit(uint32_t px, uint32_t py)
{
    uint32_t y = chrome_fdlg_field_y();
    return px >= chrome_fdlg_up_x() && px < chrome_fdlg_up_x() + CHROME_FDLG_UP_W &&
           py >= y && py < y + (uint32_t)CHROME_RUN_BTN_H;
}

static inline uint32_t chrome_fdlg_field_x(void)
{
    return chrome_fdlg_up_x() + CHROME_FDLG_UP_W + 6u + 42u; /* Up + gap + label */
}

static inline uint32_t chrome_fdlg_field_w(void)
{
    uint32_t right = chrome_fdlg_x() + (uint32_t)CHROME_FDLG_W - (uint32_t)CHROME_FDLG_MARGIN;
    uint32_t fx = chrome_fdlg_field_x();
    return right > fx ? right - fx : 0u;
}

static inline uint32_t chrome_fdlg_btn_y(void)
{
    return chrome_fdlg_y() + (uint32_t)CHROME_FDLG_H - (uint32_t)CHROME_FDLG_MARGIN -
           (uint32_t)CHROME_RUN_BTN_H;
}

/* Accept/Cancel right-aligned like the message box (Accept left of Cancel). */
static inline uint32_t chrome_fdlg_btn_x(uint32_t i)
{
    uint32_t right = chrome_fdlg_x() + (uint32_t)CHROME_FDLG_W - (uint32_t)CHROME_FDLG_MARGIN;
    if (i >= (uint32_t)CHROME_FDLG_BTN_COUNT)
        i = (uint32_t)CHROME_FDLG_BTN_COUNT - 1u;
    return right - ((uint32_t)CHROME_FDLG_BTN_COUNT - i) * (uint32_t)CHROME_RUN_BTN_W -
           ((uint32_t)CHROME_FDLG_BTN_COUNT - 1u - i) * (uint32_t)CHROME_RUN_GAP;
}

static inline int chrome_fdlg_btn_hit(uint32_t px, uint32_t py)
{
    uint32_t y = chrome_fdlg_btn_y();
    uint32_t i;
    if (py < y || py >= y + (uint32_t)CHROME_RUN_BTN_H)
        return -1;
    for (i = 0; i < (uint32_t)CHROME_FDLG_BTN_COUNT; i++) /* bound: 2 */
    {
        uint32_t x = chrome_fdlg_btn_x(i);
        if (px >= x && px < x + (uint32_t)CHROME_RUN_BTN_W)
            return (int)i;
    }
    return -1;
}

static inline int chrome_fdlg_in_dialog(uint32_t px, uint32_t py)
{
    return px >= chrome_fdlg_x() && px < chrome_fdlg_x() + (uint32_t)CHROME_FDLG_W &&
           py >= chrome_fdlg_y() && py < chrome_fdlg_y() + (uint32_t)CHROME_FDLG_H;
}

#endif /* GUI_CHROME_FDLG_H */
