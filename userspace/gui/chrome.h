/* userspace/gui/chrome.h - Trusted chrome band. Server-only paint math.
 * The compositor draws the title bar and frame; clients can only paint
 * their client-area surface (surf.h), never the chrome. */
#ifndef GUI_CHROME_H
#define GUI_CHROME_H

#include <stdint.h>
#include "rect.h"

#define CHROME_H 20
#define CHROME_BG 0x00202830u
#define CHROME_FG 0x00E8EEF4u
#define CHROME_FRAME 0x00000000u

/* Screen-space y is chrome-only above CHROME_H; a client surface starts
 * below it, so client-local y=0 is legal there. */
static inline int chrome_y_ok(uint32_t y)
{
    return y < (uint32_t)CHROME_H;
}

#endif /* GUI_CHROME_H */
