/* userspace/gui/display.h - Display-server RPC tags (userspace only).
 * Kernel IPC is untyped words (V2_MSG_MAX = 4 words = 32 bytes), so every
 * request below is at most four words. Console render tags (0x2000..0x2005,
 * services/ipc_protocol.h) are fire-and-forget; tags 6..13 are client calls
 * and get one reply word (GUI_R_OK / GUI_R_DENY) on the sender's endpoint.
 *
 * Word layouts (w0 = tag):
 *   FILL       [6,  xy, wh, color]                 desktop surface
 *   WM_CREATE  [7,  id, xy, wh]                    outer rect, id 0..3
 *   WM_DESTROY [8,  id]
 *   COMPOSE    [9]
 *   WM_FILL    [10, id, xy, geom]                  geom = rgb12<<20|w<<10|h
 *   WM_TEXT    [11, id<<30|x<<20|y<<10, len<<16|bg<<8|fg, 4 chars]
 *   WM_RAISE   [12, id]
 *   WM_TITLE   [13, id, offset, 4 chars]           up to 4 bytes per call
 * xy = x<<16|y everywhere. WM_FILL text uses 12-bit RGB (4 bits/channel,
 * expanded x17) and WM_TEXT uses the 16-colour VGA palette; the terminal
 * FILL keeps raw 32-bit XRGB for the console.
 *
 * WM_FILL/WM_TEXT coordinates are client-local; the server adds the frame
 * origin from chrome.h, so a client never needs to know where its window
 * ended up on screen.
 */
#ifndef GUI_DISPLAY_H
#define GUI_DISPLAY_H

#include <stdint.h>

#define GUI_RPC_FILL 6u
#define GUI_RPC_WM_CREATE 7u
#define GUI_RPC_WM_DESTROY 8u
#define GUI_RPC_COMPOSE 9u
#define GUI_RPC_WM_FILL 10u
#define GUI_RPC_WM_TEXT 11u
#define GUI_RPC_WM_RAISE 12u
#define GUI_RPC_WM_TITLE 13u

#define GUI_R_OK 0
#define GUI_R_DENY (-1)

/* 12-bit RGB -> 8-bit components (0..15 -> 0..255, exact). */
#define GUI_RGB12(r, g, b) ((((uint32_t)(r) & 0xFu) << 8) | (((uint32_t)(g) & 0xFu) << 4) | ((uint32_t)(b) & 0xFu))
#define GUI_RGB12_EXPAND(c) ((((c) >> 8) & 0xFu) * 17u << 16 | (((c) >> 4) & 0xFu) * 17u << 8 | ((c) & 0xFu) * 17u)

#endif /* GUI_DISPLAY_H */
