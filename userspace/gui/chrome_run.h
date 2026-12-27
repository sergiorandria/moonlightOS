/*
 * chrome_run.h - Run dialog metrics and hit tests.
 *
 * Verbatim split from chrome.h; included only by that header. Not
 * standalone: shares palette and layout constants defined in earlier
 * unity headers.
 */
#ifndef GUI_CHROME_RUN_H
#define GUI_CHROME_RUN_H

/* ---- Run dialog (Start > Run...) --------------------------------------- *
 * A modal, server-owned text box. While it is open the display server keeps
 * the keyboard, so nothing typed into it can reach the TTY mid-word, and
 * present() paints it after every window so no client can cover it. Its
 * rectangles live here for the same reason as the menu's: the painter and
 * the hit test must read one set of numbers. */
/* Dialog metrics, measured from the Win98 SE comdlg32.dll templates: the
 * standard push button is 50x14 dialog units, which is 75x23 px at 96 dpi
 * (1 DU = 1.5 px across, 1.625 px down for the 8 pt MS Shell Dlg template
 * font), buttons sit 6 DU (9 px) from the frame edge and 4 DU (6 px) apart.
 * The Run box uses those numbers rather than ad-hoc ones, so its hierarchy
 * matches the dialogs the reference image actually ships. */
#define CHROME_RUN_W 340
#define CHROME_RUN_H 128
#define CHROME_RUN_TEXT_MAX 38 /* typed characters, excluding the NUL */
#define CHROME_RUN_MARGIN 9    /* 6 DU: frame to field and to button column */
#define CHROME_RUN_GAP 6       /* 4 DU: between adjacent buttons */
#define CHROME_RUN_BTN_W 75    /* 50 DU */
#define CHROME_RUN_BTN_H 23    /* 14 DU */
#define CHROME_RUN_BTN_OK 0
#define CHROME_RUN_BTN_CANCEL 1
#define CHROME_RUN_BTN_COUNT 2

static inline uint32_t chrome_run_x(void)
{
    return ((uint32_t)GUI_W - (uint32_t)CHROME_RUN_W) / 2u;
}

static inline uint32_t chrome_run_y(void)
{
    return ((uint32_t)CHROME_WORK_H - (uint32_t)CHROME_RUN_H) / 2u;
}

/* One sunken edit field across the dialog body. */
static inline uint32_t chrome_run_field_x(void)
{
    return chrome_run_x() + (uint32_t)CHROME_RUN_MARGIN;
}

static inline uint32_t chrome_run_field_y(void)
{
    return chrome_run_y() + 50u;
}

static inline uint32_t chrome_run_field_w(void)
{
    return (uint32_t)CHROME_RUN_W - 2u * (uint32_t)CHROME_RUN_MARGIN;
}

static inline uint32_t chrome_run_field_h(void)
{
    return 22u;
}

static inline uint32_t chrome_run_btn_y(void)
{
    return chrome_run_y() + (uint32_t)CHROME_RUN_H - (uint32_t)CHROME_RUN_MARGIN -
           (uint32_t)CHROME_RUN_BTN_H;
}

/* Buttons right-aligned, OK left of Cancel (98's order). */
static inline uint32_t chrome_run_btn_x(uint32_t i)
{
    uint32_t right = chrome_run_x() + (uint32_t)CHROME_RUN_W - (uint32_t)CHROME_RUN_MARGIN;
    return right - ((uint32_t)CHROME_RUN_BTN_COUNT - i) * (uint32_t)CHROME_RUN_BTN_W -
           ((uint32_t)CHROME_RUN_BTN_COUNT - 1u - i) * (uint32_t)CHROME_RUN_GAP;
}

/* CHROME_RUN_BTN_OK / _CANCEL under the pointer, or -1. */
static inline int chrome_run_btn_hit(uint32_t px, uint32_t py)
{
    uint32_t y = chrome_run_btn_y();
    uint32_t i;
    if (py < y || py >= y + (uint32_t)CHROME_RUN_BTN_H)
        return -1;
    for (i = 0; i < (uint32_t)CHROME_RUN_BTN_COUNT; i++) /* bound: 2 */
    {
        uint32_t x = chrome_run_btn_x(i);
        if (px >= x && px < x + (uint32_t)CHROME_RUN_BTN_W)
            return (int)i;
    }
    return -1;
}

/* 1 when the pointer is anywhere on the dialog. A press outside cancels. */
static inline int chrome_run_in_dialog(uint32_t px, uint32_t py)
{
    return px >= chrome_run_x() && px < chrome_run_x() + (uint32_t)CHROME_RUN_W &&
           py >= chrome_run_y() && py < chrome_run_y() + (uint32_t)CHROME_RUN_H;
}

#endif /* GUI_CHROME_RUN_H */
