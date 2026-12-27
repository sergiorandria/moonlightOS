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

#include "chrome_metrics.h"
#include "chrome_palette.h"
#include "chrome_text.h"
#include "chrome_menu_model.h"
#include "chrome_frame.h"
#include "chrome_taskbar.h"
#include "chrome_run.h"
#include "chrome_mbox.h"
#include "chrome_fdlg.h"

#endif /* GUI_CHROME_H */
