/* userspace/gui/menu.h - window menu bars (Win98 non-client menus).
 *
 * Windows 98 builds a menu from an app-owned template (notepad.exe's
 * RT_MENU resource is the reference this model follows) but the menu is
 * NON-CLIENT: USER owns the band, the popups, the highlight and the
 * WM_COMMAND it eventually posts. This header is the same split at the
 * scale this desktop can afford: an app sends compact records that name a
 * title, an item or a separator, and the display server stores, paints and
 * hit-tests them. The app only ever sees the chosen command id.
 *
 * Pure C99, stdint.h only, no allocation, no LFB: tests/test_menu.c pins the
 * wire packing, the geometry and the mnemonics on the host. The text advance
 * is the desktop's own table (text.h + font_ui.h), so a title's width is
 * exactly what the server inks.
 */
#ifndef GUI_MENU_H
#define GUI_MENU_H

#include <stdint.h>

#include "chrome.h"
#include "font_ui.h"
#include "text.h"

#include "menu_model.h"
#include "menu_wire.h"
#include "menu_bar_geom.h"
#include "menu_popup.h"
#include "menu_nav.h"

#endif /* GUI_MENU_H */
