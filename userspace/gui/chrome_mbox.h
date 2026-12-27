/*
 * chrome_mbox.h - message box metrics and hit tests.
 *
 * Verbatim split from chrome.h; included only by that header. Not
 * standalone: shares palette and layout constants defined in earlier
 * unity headers.
 */
#ifndef GUI_CHROME_MBOX_H
#define GUI_CHROME_MBOX_H

/* ---- common message box ------------------------------------------------ *
 * The second server-owned modal, built from the same dialog metrics as the
 * Run box: the standard 75x23 push button, 9 px from the frame and 6 px
 * apart. A message box is a caption, an icon-less text block of up to three
 * 18 px lines, and a right-aligned button row - exactly the MB_OK layout
 * comctl32/MessageBox composes from a dialog template. */
#define CHROME_MBOX_W 360
#define CHROME_MBOX_H 150
#define CHROME_MBOX_MARGIN 12 /* frame to text and to the button column */
#define CHROME_MBOX_TEXT_Y 14 /* first line, below the caption band */
#define CHROME_MBOX_LINE_H 18 /* three lines fit above the button row */
#define CHROME_MBOX_LINES 3
#define CHROME_MBOX_TEXT_MAX 96 /* characters, excluding the NUL */
#define CHROME_MBOX_BTN_COUNT 2 /* MB_OK / MB_OKCANCEL */
#define CHROME_MBOX_BTN_OK 0
#define CHROME_MBOX_BTN_CANCEL 1

static inline uint32_t chrome_mbox_x(void)
{
    return ((uint32_t)GUI_W - (uint32_t)CHROME_MBOX_W) / 2u;
}

static inline uint32_t chrome_mbox_y(void)
{
    return ((uint32_t)CHROME_WORK_H - (uint32_t)CHROME_MBOX_H) / 2u;
}

static inline uint32_t chrome_mbox_text_x(void)
{
    return chrome_mbox_x() + (uint32_t)CHROME_MBOX_MARGIN;
}

static inline uint32_t chrome_mbox_text_y(void)
{
    return chrome_mbox_y() + (uint32_t)CHROME_H + (uint32_t)CHROME_MBOX_TEXT_Y;
}

static inline uint32_t chrome_mbox_btn_y(void)
{
    return chrome_mbox_y() + (uint32_t)CHROME_MBOX_H - (uint32_t)CHROME_MBOX_MARGIN -
           (uint32_t)CHROME_RUN_BTN_H;
}

/* Buttons right-aligned in the declared order (OK left of Cancel for two). */
static inline uint32_t chrome_mbox_btn_x(uint32_t count, uint32_t i)
{
    uint32_t right = chrome_mbox_x() + (uint32_t)CHROME_MBOX_W - (uint32_t)CHROME_MBOX_MARGIN;
    if (count == 0u)
        count = 1u;
    if (count > (uint32_t)CHROME_MBOX_BTN_COUNT)
        count = (uint32_t)CHROME_MBOX_BTN_COUNT;
    if (i >= count)
        i = count - 1u;
    return right - (count - i) * (uint32_t)CHROME_RUN_BTN_W -
           (count - 1u - i) * (uint32_t)CHROME_RUN_GAP;
}

static inline int chrome_mbox_btn_hit(uint32_t px, uint32_t py, uint32_t count)
{
    uint32_t y = chrome_mbox_btn_y();
    uint32_t i;
    if (py < y || py >= y + (uint32_t)CHROME_RUN_BTN_H)
        return -1;
    if (count == 0u)
        count = 1u;
    if (count > (uint32_t)CHROME_MBOX_BTN_COUNT)
        count = (uint32_t)CHROME_MBOX_BTN_COUNT;
    for (i = 0; i < count; i++) /* bound: 2 */
    {
        uint32_t x = chrome_mbox_btn_x(count, i);
        if (px >= x && px < x + (uint32_t)CHROME_RUN_BTN_W)
            return (int)i;
    }
    return -1;
}

static inline int chrome_mbox_in_dialog(uint32_t px, uint32_t py)
{
    return px >= chrome_mbox_x() && px < chrome_mbox_x() + (uint32_t)CHROME_MBOX_W &&
           py >= chrome_mbox_y() && py < chrome_mbox_y() + (uint32_t)CHROME_MBOX_H;
}

#endif /* GUI_CHROME_MBOX_H */
