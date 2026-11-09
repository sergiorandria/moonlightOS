/* userspace/gui/chrome.h - Windows 98 chrome: palette and geometry.
 *
 * Server-only paint math. The compositor draws every title bar, frame,
 * control button and taskbar element; clients can only paint their client
 * surface (surf.h), so the chrome band is trusted by construction.
 *
 * One home for the skin: the palette and the button rectangles all live
 * here, so the code that PAINTS a control and the code that hit-tests it
 * read the same numbers. A button that moves is a change to chrome_btn_x(),
 * not two edits that can disagree.
 *
 * This skin has no gradients: 98 is one flat face grey, a hard 2px bevel
 * (white top-left, dark bottom-right) for anything raised and the inverse
 * for anything sunken, a navy caption and a teal desktop. Painting a band
 * is one fill, which is why there is no ramp math left in this header.
 *
 * Portable C99, stdint.h only, no allocation, no LFB: tests/test_gui.c
 * checks the palette and the geometry on the host.
 */
#ifndef GUI_CHROME_H
#define GUI_CHROME_H

#include <stdint.h>
#include "rect.h"

/* ---- metrics ----------------------------------------------------------- *
 * Windows 98 at 96 dpi has an 18px caption over a 3px frame and a 28px
 * taskbar. The caption here is 24px because this skin's only font is a
 * 16px cell: 18px would leave a single pixel above and below the glyphs.
 * The bar keeps the 3px frame on every other side. */
#define CHROME_H 24          /* title bar height */
#define CHROME_BORDER 3      /* frame thickness (left, right, bottom) */
#define CHROME_TASKBAR_H 30  /* taskbar band at the bottom */
/* Work area: everything a window may occupy. The taskbar is server chrome,
 * so no window and no desktop icon can be placed under it. */
#define CHROME_WORK_H (GUI_H - CHROME_TASKBAR_H)

#define CHROME_BTN 18        /* control button side */
#define CHROME_BTN_GAP 2
#define CHROME_BTN_CLOSE 0   /* rightmost */
#define CHROME_BTN_MIN 1
#define CHROME_BTN_COUNT 2
#define CHROME_TITLE_INSET 3 /* caption starts inside the frame */

#define CHROME_START_W 70
#define CHROME_TASKBTN_W 110
#define CHROME_TASKBTN_GAP 2
#define CHROME_TASKBTN_MAX 4
#define CHROME_TRAY_W 76

#define CHROME_PANEL_W 200
#define CHROME_PANEL_H 192
#define CHROME_PANEL_HEAD 24
/* Start menu rows: a grey body under a navy title band. Row i is a
 * full-width band; paint and hit-test both go through chrome_menu_row_y().
 * The last two rows are the machine-lifecycle controls: a desktop user has
 * no other way to reach power, and the shell stays the only thread allowed
 * to issue it (chrome_menu_action() is what turns a row into a request). */
#define CHROME_MENU_N 4
#define CHROME_MENU_ACT_COMPUTER 1u /* open My Computer (the explorer) */
#define CHROME_MENU_ACT_TRASH 2u    /* open the Recycle Bin */
#define CHROME_MENU_ACT_RESTART 3u  /* reboot the machine */
#define CHROME_MENU_ACT_OFF 4u      /* power the machine off */
#define CHROME_MENU_TOP (CHROME_PANEL_HEAD + 6)
#define CHROME_MENU_ROW_H 34
#define CHROME_MENU_GLYPH 20
#define CHROME_MENU_GLYPH_X 8
#define CHROME_MENU_TEXT_X 34
#define CHROME_MENU_FOOT_H 22

/* ---- Windows 98 palette (0xRRGGBB) ------------------------------------ *
 * Sixteen-plus-grey: one face colour for every control, a hard 2px bevel
 * for relief, a navy caption and a teal desktop. Nothing here is a ramp. */
#define WIN98_FACE 0xC0C0C0u     /* window frame, buttons, taskbar, menus */
#define WIN98_HI 0xFFFFFFu       /* raised: top and left */
#define WIN98_LT 0xDFDFDFu       /* raised: the inner highlight row */
#define WIN98_SHADOW 0x808080u   /* raised: bottom and right */
#define WIN98_DARK 0x000000u     /* sunken: top and left, and 1px outlines */

#define WIN98_TITLE 0x000080u    /* active caption band */
#define WIN98_TITLE_IN 0x808080u /* inactive caption band */
#define WIN98_TITLE_FG 0xFFFFFFu
#define WIN98_TITLE_FG_IN 0xC0C0C0u /* grey-on-grey, exactly as 98 draws it */

#define WIN98_CLIENT_BG 0xFFFFFFu /* default client page */
#define WIN98_TEXT 0x000000u
#define WIN98_TEXT_DIS 0x808080u /* disabled label */
#define WIN98_SELECT 0x000080u   /* list selection and menu hot row */
#define WIN98_SELECT_FG 0xFFFFFFu

/* ---- desktop background ------------------------------------------------ *
 * 98's default teal. One flat colour: no wallpaper, no gradient, so every
 * window edge and icon outline stays crisp. Change this one constant to
 * repaint the desktop. */
#define WIN98_DESK_BG 0x008080u
/* Desktop icon captions: white with a 1px black shadow, and the navy box
 * behind a picked icon (the caption row only, not the glyph). */
#define WIN98_ICON_TEXT 0xFFFFFFu
#define WIN98_ICON_SHADOW 0x000000u
#define WIN98_ICON_SELECT 0x000080u

/* Start-button flag: four 6x6 tiles, the colours 98's logo uses. */
#define WIN98_FLAG_RED 0xFF0000u
#define WIN98_FLAG_GREEN 0x00A000u
#define WIN98_FLAG_BLUE 0x0000C0u
#define WIN98_FLAG_YELLOW 0xFFC800u

/* Optical centring of chrome text. The 8x16 cell carries its ink in rows
 * 2..10 (ascender to baseline) and leaves rows 11..15 empty, so a cell
 * that is merely centred in a band leaves the glyphs about 2px high. This
 * returns the cell origin that centres the INK, which is what the eye
 * reads: the caption, task buttons and menu rows all use it. */
static inline uint32_t chrome_text_y(uint32_t band_h, uint32_t font_h)
{
    uint32_t y = (band_h - font_h) / 2u;
    return y + 2u;
}

/* Start-menu row -> action. Paint, hit-test and the click handler all read
 * this one table, so a row can never be labelled "Restart" and do something
 * else. */
static inline uint32_t chrome_menu_action(uint32_t i)
{
    switch (i)
    {
    case 0u:
        return CHROME_MENU_ACT_COMPUTER;
    case 1u:
        return CHROME_MENU_ACT_TRASH;
    case 2u:
        return CHROME_MENU_ACT_RESTART;
    case 3u:
        return CHROME_MENU_ACT_OFF;
    default:
        return 0u;
    }
}

/* 1 for the two menu rows that open a window (icon box + label), 0 for the
 * machine-lifecycle rows. Paint and hit-test read this, so a row cannot be
 * drawn as an app entry and behave like a power button. */
static inline int chrome_menu_is_app(uint32_t i)
{
    uint32_t a = chrome_menu_action(i);
    return a == CHROME_MENU_ACT_COMPUTER || a == CHROME_MENU_ACT_TRASH;
}

/* ---- frame geometry ---------------------------------------------------- */

/* Outer rect = border + title + client. The title bar spans the full
 * width; the side and bottom borders sit below it. */
static inline uint32_t chrome_client_x(uint32_t x)
{
    return x + CHROME_BORDER;
}

static inline uint32_t chrome_client_y(uint32_t y)
{
    return y + (uint32_t)CHROME_H;
}

static inline uint32_t chrome_client_w(uint32_t w)
{
    return w - 2u * (uint32_t)CHROME_BORDER;
}

static inline uint32_t chrome_client_h(uint32_t h)
{
    return h - (uint32_t)CHROME_H - (uint32_t)CHROME_BORDER;
}

/* ---- control buttons --------------------------------------------------- */

/* index 0 is the rightmost button (close), 1 the one to its left. */
static inline uint32_t chrome_btn_x(uint32_t wx, uint32_t ww, uint32_t index)
{
    return wx + ww - (uint32_t)CHROME_BORDER - (uint32_t)CHROME_BTN -
           index * ((uint32_t)CHROME_BTN + (uint32_t)CHROME_BTN_GAP);
}

static inline uint32_t chrome_btn_y(uint32_t wy)
{
    return wy + ((uint32_t)CHROME_H - (uint32_t)CHROME_BTN) / 2u;
}

/* Which control button (CHROME_BTN_CLOSE / CHROME_BTN_MIN) contains the
 * pointer, or -1. Paint and input share this, so a button cannot be drawn
 * one place and clicked in another. */
static inline int chrome_btn_hit(uint32_t wx, uint32_t wy, uint32_t ww, uint32_t px, uint32_t py)
{
    uint32_t by = chrome_btn_y(wy);
    uint32_t i;
    if (ww < (uint32_t)CHROME_BORDER + (uint32_t)CHROME_BTN)
        return -1;
    if (py < by || py >= by + (uint32_t)CHROME_BTN)
        return -1;
    for (i = 0; i < (uint32_t)CHROME_BTN_COUNT; i++)
    {
        uint32_t bx = chrome_btn_x(wx, ww, i);
        if (px >= bx && px < bx + (uint32_t)CHROME_BTN)
            return (int)i;
    }
    return -1;
}

/* Title glyphs that fit beside the control buttons. */
static inline uint32_t chrome_title_chars(uint32_t ww)
{
    uint32_t used = (uint32_t)CHROME_BORDER;
    used += (uint32_t)CHROME_BTN_COUNT * ((uint32_t)CHROME_BTN + (uint32_t)CHROME_BTN_GAP);
    used += 12u; /* left padding, gap to the buttons, one bold column */
    if (ww <= used)
        return 0u;
    return (ww - used) / 8u;
}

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

/* Button i of the taskbar's window strip. */
static inline uint32_t chrome_taskbtn_x(uint32_t index)
{
    return 2u + (uint32_t)CHROME_START_W + 4u + index * ((uint32_t)CHROME_TASKBTN_W + (uint32_t)CHROME_TASKBTN_GAP);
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

/* Index of the task button containing px, or -1 (the caller bounds it by
 * the number of open windows). */
static inline int chrome_taskbtn_hit(uint32_t px, uint32_t py)
{
    uint32_t i;
    if (!chrome_in_taskbar(py))
        return -1;
    if (2u + (uint32_t)CHROME_START_W > px)
        return -1;
    for (i = 0; i < (uint32_t)CHROME_TASKBTN_MAX; i++)
    {
        uint32_t bx = chrome_taskbtn_x(i);
        if (px >= bx && px < bx + (uint32_t)CHROME_TASKBTN_W)
            return (int)i;
    }
    return -1;
}

static inline uint32_t chrome_tray_x(void)
{
    return (uint32_t)GUI_W - (uint32_t)CHROME_TRAY_W;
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

#endif /* GUI_CHROME_H */
