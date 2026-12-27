/*
 * chrome_metrics.h - caption, frame, taskbar and menu metrics.
 *
 * Verbatim split from chrome.h; included only by that header. Not
 * standalone: shares palette and layout constants defined in earlier
 * unity headers.
 */
#ifndef GUI_CHROME_METRICS_H
#define GUI_CHROME_METRICS_H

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

#endif /* GUI_CHROME_METRICS_H */
