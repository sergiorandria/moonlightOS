/* userspace/gui/display.h - Display-server RPC tags (userspace only).
 * Kernel IPC is untyped words (V2_MSG_MAX = 4 words = 32 bytes), so every
 * request below is four 64-bit words. Console render tags (0x2000..0x2005,
 * services/ipc_protocol.h) are fire-and-forget; tags 6..18 and 22..24 are
 * client calls and get one reply word on the sender's endpoint.
 *
 * Word 0 carries the 32-bit tag in its low half and, for window calls, the
 * window id in its high half: GUI_RPC_W0(tag, id). The id used to take bits
 * away from the coordinates (two bits for text, so ids 5..8 could not draw
 * text at all); a full 32-bit field names every window and every app the
 * desktop can launch, and the remaining words stay aligned as 32-bit pairs.
 * WM_CREATE with GUI_WM_ANY_ID asks the server to pick the first free
 * window and replies with that id.
 *
 * Word layouts (w0 = tag | id << 32, w1 = word 1, ...):
 *   FILL       [6,                          xy,       color]  32-bit XRGB
 *   WM_CREATE  [7,                          xy,       wh]     outer rect
 *   WM_DESTROY [8]
 *   COMPOSE    [9]
 *   WM_FILL    [10,                         xy,       geom]   geom = rgb12<<20|w<<10|h
 *   WM_TEXT    [11,                         xy,       lenpal, chars]
 *   WM_RAISE   [12]
 *   WM_TITLE   [13,                         offset,   chars]
 *   WM_COLOR   [14,                         rgb24]
 *   WM_RECT    [15,                         xy,       wh]     current colour
 *   WM_PAINT   [16,                         xy,       wh,     rgb24]
 *   WM_TEXT_RGB[17,                         xy,       len|fg, chars]
 *   WM_RESIZE  [18,                         wh]     requested client size
 *   DRAIN      [22]                                   no present
 *   WM_MENU    [23,                         packed,   label[0..7], label[8..15]]
 *   WM_MSG     [24,                         flags,    chars[0..7], chars[8..15]]
 *
 * DRAIN is the batch flush: the reply proves every earlier silent paint is
 * applied, so a client can keep sending after a full ASEND queue, but the
 * composite still waits for the COMPOSE that ends the frame. A full window
 * repaint is therefore one presented frame instead of one per eight calls.
 *
 * WM_PAINT is the app-friendly primitive: one call, one exact colour, no
 * WM_COLOR state to interleave. Geometry fields are 16 bits each, which is
 * every client surface (the largest is 400x300).
 *
 * WM_RESIZE asks the server to give the window a new CLIENT size. The
 * server clamps the request to what the frame, the work area and the
 * surface arena can hold, moves the outer rect back inside the frame when
 * the size would overflow it, and replies with the size it actually
 * granted, packed as cw<<16|ch (never zero; GUI_R_DENY when refused, which
 * is what the console and a corrupt request get). The client is told the
 * same size with GUI_EV_SIZE, so it can relayout whichever way the resize
 * started (its own request or a border drag).
 *
 * WM_TEXT_RGB is the app text primitive: w2 = len<<24 | fg (24-bit RGB) and
 * the glyphs are inked with no background (the client fills the cell first).
 * The 16-colour WM_TEXT cannot put black text on the 98 face 0xC0C0C0 -
 * no palette index is that colour - and a palette cell behind every glyph
 * would draw visible boxes on every button.
 * xy = x<<16|y in the low half of its word; lenpal = len<<16|bg<<8|fg with
 * len <= 4 and VGA palette indices. WM_FILL keeps its 12-bit RGB (4
 * bits/channel, expanded x17) because a rectangle and its geometry still
 * fit one word; a client that needs an exact colour sets it once with
 * WM_COLOR and paints WM_RECT (32-bit XRGB), so no per-call geometry limit
 * applies. The terminal FILL keeps raw 32-bit XRGB as well.
 *
 * WM_* coordinates are client-local; the server adds the frame origin from
 * chrome.h, so a client never needs to know where its window ended up.
 *
 * WM_MENU defines one menu record: a bar title, an item or a separator. The
 * packed word is menu_w1() from gui/menu.h (kind, bar, item index, command
 * id, checked/disabled flags) and the label travels as 16 NUL-padded bytes
 * in the last two words. A window asks for the band in WM_CREATE by setting
 * GUI_WM_MENUBAR in word 3; the server then subtracts CHROME_MENUBAR_H from
 * the declared outer height before it computes the client rect, so the app
 * keeps its fixed client surface. WM_MSG feeds the server-owned modal
 * message box: up to 16 bytes per call, GUI_MSG_MORE in word 1 while more
 * chunks follow, and the last call opens the box. GUI_MSG_QUESTION asks for
 * OK/Cancel instead of a single OK.
 *
 * Server -> client events are ASEND messages on the client's own endpoint
 * (its tid, which a spawned app learns with V2_INV_SELF). ASEND never
 * blocks: a busy or dead app drops an event instead of stalling the
 * desktop. The window id is filled in by the server, so a client can trust
 * it even with several windows open.
 *
 * The events are the Win98 message shapes this desktop has: GUI_EV_KEY is
 * WM_KEYDOWN (GUI_EV_KEYDOWN alias; wParam = code, lParam = value|mods,
 * presses are value 1), GUI_EV_SIZE is WM_SIZE (lParam = client size),
 * GUI_EV_PAINT is WM_PAINT (the server cleared the surface behind the
 * app's back, or restored the window: repaint the client), and
 * GUI_EV_COMMAND carries a menu command id in wParam exactly as WM_COMMAND
 * does. Controls inside an app notify the app by the same id-carrying
 * shape on the app's side of the wire.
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
#define GUI_RPC_WM_COLOR 14u
#define GUI_RPC_WM_RECT 15u
#define GUI_RPC_WM_PAINT 16u
#define GUI_RPC_WM_TEXT_RGB 17u
#define GUI_RPC_WM_RESIZE 18u
#define GUI_RPC_CLIP_SET 25u
#define GUI_RPC_CLIP_GET 26u
#define GUI_RPC_FILEDLG 27u
#define GUI_RPC_FILEDLG_GET 28u
#define GUI_RPC_FILE_READ 29u
#define GUI_RPC_FILE_READ_GET 30u
#define GUI_RPC_DRAIN 22u
#define GUI_RPC_WM_MENU 23u
#define GUI_RPC_WM_MSG 24u

#define GUI_R_OK 0
#define GUI_R_DENY (-1)

/* Tag-bit flag: the call paints but gets no reply. A client sends these with
 * ASEND (never blocks), drains the queue with DRAIN when it fills, and ends
 * the frame with a blocking COMPOSE, whose reply orders every earlier paint
 * because one endpoint's queue is FIFO.
 * Silent paint is a status-free fast path: the client already validated the
 * geometry against its own client size, and the server still bounds-checks
 * every rect. Only the paint subset (FILL..WM_PAINT) accepts the flag. */
#define GUI_RPC_SILENT 0x80000000u

/* WM_CREATE id sentinel: let the server choose the first free window. */
#define GUI_WM_ANY_ID 0xFFFFFFFFu
/* WM_CREATE word 3 bit: the window declares a menu bar band. */
#define GUI_WM_MENUBAR 0x1u

/* WM_MSG word 1 flags: more 16-byte chunks follow, and the box wants a
 * Cancel button beside OK (MB_OKCANCEL instead of MB_OK). */
#define GUI_MSG_MORE 0x80000000u
#define GUI_MSG_QUESTION 0x40000000u
/* GUI_EV_MBOX result values. */
#define GUI_MBOX_OK 1u
#define GUI_MBOX_CANCEL 2u

#define GUI_RPC_W0(tag, id) ((uint64_t)(uint32_t)(tag) | ((uint64_t)(uint32_t)(id) << 32))
#define GUI_RPC_TAG(w0) ((uint32_t)((w0) & 0xFFFFFFFFu))
#define GUI_RPC_ID(w0) ((uint32_t)((w0) >> 32))

/* ---- Server -> client events (word 0 = tag) ------------------------- */
#define GUI_EV_MOUSE_DOWN 0xE001u /* [tag, id, xy, button] 1=left 2=right */
#define GUI_EV_MOUSE_UP 0xE002u   /* [tag, id, xy, button] */
#define GUI_EV_MOUSE_MOVE 0xE003u /* [tag, id, xy, buttons] bitmask */
#define GUI_EV_KEY 0xE004u        /* [tag, id, code, value | mods << 16] */
#define GUI_EV_KEYDOWN GUI_EV_KEY /* WM_KEYDOWN-shaped alias: wParam = code,
                                   * lParam = value | mods << 16 (presses are
                                   * value 1, as WM_KEYDOWN keeps them) */
#define GUI_EV_CLOSE 0xE005u      /* [tag, id]: the server closed the window */
#define GUI_EV_OPEN 0xE006u       /* [tag, role]: create/raise that window */
#define GUI_EV_COMMAND 0xE007u    /* [tag, id, cmd, 0]: menu item chosen */
#define GUI_EV_MBOX 0xE008u       /* [tag, id, result, 0]: message box dismissed */
#define GUI_EV_SIZE 0xE009u       /* [tag, id, cw<<16|ch, 0]: client resized */
#define GUI_EV_PAINT 0xE00Au      /* [tag, id, 0, 0]: WM_PAINT-shaped repaint
                                   * request (surface content was cleared by
                                   * a resize the preserve could not keep,
                                   * or the window was restored) */
#define GUI_EV_CLIPBOARD 0xE00Bu  /* [tag, 0, 0, 0]: clipboard text changed */

/* The common file dialog (server modal): GUI_RPC_FILEDLG with word 1 =
 * GUI_FDLG_OPEN or GUI_FDLG_SAVE opens it for the calling window; the
 * answer arrives as GUI_EV_FILEDLG [tag, id, GUI_FDLG_OK/CANCEL, 0], and
 * on OK the chosen path is fetched with GUI_RPC_FILEDLG_GET (word 1 =
 * byte offset; reply packs total length over 6 bytes, exactly like
 * GUI_RPC_CLIP_GET). */
#define GUI_EV_FILEDLG 0xE00Cu
#define GUI_FDLG_OPEN 1u
#define GUI_FDLG_SAVE 2u
#define GUI_FDLG_OK 1u
#define GUI_FDLG_CANCEL 2u

/* File-contents readback (no read service exists; the shell owns the file
 * table, so the display server types `cat -x <path>` at the prompt and
 * captures the hex markers off its own console render stream — see
 * gui/readback.h). GUI_RPC_FILE_READ carries the path in 16-byte chunks
 * (GUI_CLIP_MORE shape); the commit starts the capture. The answer is
 * GUI_EV_FILEREAD [tag, id, GUI_READ_OK/GUI_READ_ERR, byte count], and the
 * bytes are fetched with GUI_RPC_FILE_READ_GET exactly like CLIP_GET. */
#define GUI_EV_FILEREAD 0xE00Du
#define GUI_READ_OK 1u
#define GUI_READ_ERR 2u
#define GUI_FRD_MAX 1024u /* capture cap (the shell table's own file cap) */

/* The display server's text clipboard: one NUL-terminated string, set and
 * gotten in 16-byte wire chunks (CLIP_SET, GUI_CLIP_MORE in word 1 while
 * more follow — the WM_MSG shape), read back 6 bytes at a time (CLIP_GET:
 * word 1 = byte offset, reply = total length in the top 16 bits over the
 * next bytes). Both calls name an owned window (the usual ownership rule);
 * a commit broadcasts GUI_EV_CLIPBOARD to every client window's owner. */
#define GUI_CLIP_MAX 512u
#define GUI_CLIP_MORE 0x80000000u

/* 12-bit RGB -> 8-bit components (0..15 -> 0..255, exact). */
#define GUI_RGB12(r, g, b) ((((uint32_t)(r) & 0xFu) << 8) | (((uint32_t)(g) & 0xFu) << 4) | ((uint32_t)(b) & 0xFu))
#define GUI_RGB12_EXPAND(c) ((((c) >> 8) & 0xFu) * 17u << 16 | (((c) >> 4) & 0xFu) * 17u << 8 | ((c) & 0xFu) * 17u)

#endif /* GUI_DISPLAY_H */
