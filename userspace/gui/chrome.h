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
 * 98 is one flat face grey, a hard 2px bevel (white top-left, dark
 * bottom-right) for anything raised and the inverse for anything sunken,
 * and a teal desktop. The one ramp in the skin is the focused caption:
 * navy on the left, #1084D0 on the right, computed per column by
 * chrome_title_rgb(). Everything else is a single fill.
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
#define CHROME_BTN_MAX 1
#define CHROME_BTN_MIN 2
#define CHROME_BTN_COUNT 3
#define CHROME_TITLE_INSET 3 /* caption starts inside the frame */

#define CHROME_START_W 70
#define CHROME_TASKBTN_W 110
#define CHROME_TASKBTN_GAP 2

/* Notification area: one sunken tray at the right end of the bar, holding
 * the status widgets, a 1px groove and the time of day - the way a Windows
 * taskbar ends. The tray is sized around the clock: "12:59 PM" is eight
 * proportional advances in the 8x16 face (~56 px), and it must fit without
 * dragging the separator over the widgets. The widgets are the device
 * indicators (keyboard, mouse), which is what this server actually knows:
 * it owns those two transports, so the icons can state a fact rather than
 * imply one (this board has no mixer and the server has no network client
 * to report on). */
#define CHROME_TRAY_W 120
#define CHROME_TRAY_PAD 7            /* inset of the first widget */
#define CHROME_TRAY_ICON_W 16
#define CHROME_TRAY_ICON_GAP 4
#define CHROME_TRAY_SEP_X 49         /* groove between widgets and the time */
#define CHROME_TRAY_CLOCK_RIGHT 8    /* clock's right edge, from the tray edge */

#define CHROME_PANEL_W 200
#define CHROME_PANEL_H 466 /* head + 12 rows + footer (the 98 menu for this build) */
#define CHROME_PANEL_HEAD 24
/* Start menu rows: a grey body under a navy title band. Row i is a
 * full-width band; paint and hit-test both go through chrome_menu_row_y().
 * The first two rows open a window, Run opens the modal command box and the
 * last two are the machine-lifecycle controls: a desktop user has no other
 * way to reach power, and the shell stays the only thread allowed to issue
 * it (chrome_menu_action() is what turns a row into a request). */
#define CHROME_MENU_N 12
#define CHROME_MENU_ACT_COMPUTER 1u   /* open File System (the explorer) */
#define CHROME_MENU_ACT_TRASH 2u      /* open Trash */
#define CHROME_MENU_ACT_RUN 3u        /* open the Run dialog (text entry) */
#define CHROME_MENU_ACT_RESTART 4u    /* reboot the machine */
#define CHROME_MENU_ACT_OFF 5u        /* power the machine off */
#define CHROME_MENU_ACT_EDITOR 6u     /* open the Text Editor (Notepad) */
#define CHROME_MENU_ACT_CALC 7u       /* open the Calculator */
#define CHROME_MENU_ACT_MINES 8u      /* open Minesweeper */
#define CHROME_MENU_ACT_PAINT 9u      /* open MS Paint */
#define CHROME_MENU_ACT_SOL 10u       /* open Solitaire */
#define CHROME_MENU_ACT_CHARMAP 11u   /* open Character Map */
#define CHROME_MENU_ACT_BROWSER 12u   /* open the Browser (tunnel client) */
/* Index of the first lifecycle row: the painter puts the 98 hairline just
 * above it, so the grouping and the actions cannot drift apart. Everything
 * above it is a program, which is also what draws an icon box in the row. */
#define CHROME_MENU_LIFE 10
#define CHROME_MENU_TOP (CHROME_PANEL_HEAD + 6)
#define CHROME_MENU_ROW_H 34
#define CHROME_MENU_GLYPH 20
#define CHROME_MENU_GLYPH_X 8
#define CHROME_MENU_TEXT_X 34
#define CHROME_MENU_FOOT_H 22

/* ---- Windows 98 palette (0xRRGGBB) ------------------------------------ *
 * Sixteen-plus-grey: one face colour for every control, a hard 2px bevel
 * for relief, a caption ramp and a teal desktop. Only the caption ramps;
 * every other surface is one value. */
#define WIN98_FACE 0xC0C0C0u     /* window frame, buttons, taskbar, menus */
#define WIN98_HI 0xFFFFFFu       /* raised: top and left */
#define WIN98_LT 0xDFDFDFu       /* raised: the inner highlight row */
#define WIN98_SHADOW 0x808080u   /* raised: bottom and right */
#define WIN98_DARK 0x000000u     /* sunken: top and left, and 1px outlines */

#define WIN98_TITLE 0x000080u    /* active caption: left end of the ramp */
#define WIN98_TITLE_END 0x1084D0u /* active caption: right end of the ramp */
#define WIN98_TITLE_IN 0x808080u /* inactive caption band */
#define WIN98_TITLE_FG 0xFFFFFFu
#define WIN98_TITLE_FG_IN 0xC0C0C0u /* grey-on-grey, exactly as 98 draws it */

#define WIN98_CLIENT_BG 0xFFFFFFu /* default client page */
#define WIN98_TEXT 0x000000u
#define WIN98_TEXT_DIS 0x808080u /* disabled label */
#define WIN98_SELECT 0x000080u   /* list selection and menu hot row */
#define WIN98_SELECT_FG 0xFFFFFFu

/* Focused caption: 98 ramps the band horizontally from navy to #1084D0.
 * x is the column inside the band and w its width, so the same call paints
 * a 640px window caption and a 196px panel header, and the last column
 * always lands exactly on WIN98_TITLE_END. An unfocused caption never
 * calls this: it stays the flat WIN98_TITLE_IN. Integer only, one divide
 * per column. */
static inline uint32_t chrome_title_rgb(uint32_t x, uint32_t w)
{
    uint32_t t, d, r, g, b;

    if (w < 2u)
        return WIN98_TITLE;
    t = (x < w) ? x : w - 1u;
    d = w - 1u;
    r = (0x10u * t) / d;
    g = (0x84u * t) / d;
    b = 0x80u + (0x50u * t) / d;
    return (r << 16) | (g << 8) | b;
}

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
        return CHROME_MENU_ACT_BROWSER;
    case 2u:
        return CHROME_MENU_ACT_EDITOR;
    case 3u:
        return CHROME_MENU_ACT_CALC;
    case 4u:
        return CHROME_MENU_ACT_MINES;
    case 5u:
        return CHROME_MENU_ACT_PAINT;
    case 6u:
        return CHROME_MENU_ACT_SOL;
    case 7u:
        return CHROME_MENU_ACT_CHARMAP;
    case 8u:
        return CHROME_MENU_ACT_TRASH;
    case 9u:
        return CHROME_MENU_ACT_RUN;
    case 10u:
        return CHROME_MENU_ACT_RESTART;
    case 11u:
        return CHROME_MENU_ACT_OFF;
    default:
        return 0u;
    }
}

/* 1 for the menu rows that open a window (icon box + label), 0 for the
 * Run row and the machine-lifecycle rows. Paint and hit-test read this, so a
 * row cannot be drawn as an app entry and behave like a power button. */
static inline int chrome_menu_is_app(uint32_t i)
{
    uint32_t a = chrome_menu_action(i);
    return a == CHROME_MENU_ACT_COMPUTER || a == CHROME_MENU_ACT_BROWSER ||
           a == CHROME_MENU_ACT_TRASH || a == CHROME_MENU_ACT_EDITOR ||
           a == CHROME_MENU_ACT_CALC || a == CHROME_MENU_ACT_MINES ||
           a == CHROME_MENU_ACT_PAINT || a == CHROME_MENU_ACT_SOL ||
           a == CHROME_MENU_ACT_CHARMAP;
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

/* ---- window menu bar --------------------------------------------------- *
 * Every window that carries a menu puts a face-grey band under the caption.
 * The band is non-client, like the caption: the server paints and hit-tests
 * it, the app only names its titles and items. Height: Windows 98 derives
 * MenuHeight from SPI_GETNONCLIENTMETRICS, whose documented default is -285
 * twips (19 px at 96 dpi). This skin's only font cell is 16 px, so 20 px
 * leaves the same one pixel above and below the ink the 24 px caption does;
 * shrinking the band would clip the glyphs. */
#define CHROME_MENUBAR_H 20
#define CHROME_MENUBAR_PAD 6        /* left inset of the first title */
#define CHROME_MENUBAR_TITLE_PAD 7  /* padding on each side of a title */

/* ---- control buttons --------------------------------------------------- */

/* index 0 is the rightmost button (close), then maximize, then minimize. */
static inline uint32_t chrome_btn_x(uint32_t wx, uint32_t ww, uint32_t index)
{
    return wx + ww - (uint32_t)CHROME_BORDER - (uint32_t)CHROME_BTN -
           index * ((uint32_t)CHROME_BTN + (uint32_t)CHROME_BTN_GAP);
}

static inline uint32_t chrome_btn_y(uint32_t wy)
{
    return wy + ((uint32_t)CHROME_H - (uint32_t)CHROME_BTN) / 2u;
}

/* Which control button (CHROME_BTN_CLOSE / CHROME_BTN_MAX / CHROME_BTN_MIN)
 * contains the pointer, or -1. Paint and input share this, so a button
 * cannot be drawn one place and clicked in another. */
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

#endif /* GUI_CHROME_H */
