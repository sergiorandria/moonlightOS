/* userspace/gui/browser.h - Browser document model and address bar.
 *
 * The Browser is a standalone app (apps/browser): its compartment owns the
 * pixels, the history and the page text, and the desktop keeps running while
 * it fetches. The model here is deliberately transport-free so the host
 * tests can drive every rule without QEMU: URL normalisation, the streaming
 * HTML-to-text stripper, greedy word wrap, scrolling and the Back stack.
 * The address bar doubles as the search box: a phrase with no dot in its
 * host part becomes a DuckDuckGo Lite query (BR_SEARCH_URL).
 *
 * The text page is a fixed buffer of BR_MAX_TEXT bytes. The stripper feeds
 * it one byte at a time (the transport decrypts a frame and calls br_feed
 * for each plaintext byte), collapses runs of whitespace, decodes the
 * handful of HTML entities a text page needs, and turns block tags into
 * line breaks. After the last byte br_wrap() builds the line table the
 * painter reads; nothing here allocates.
 *
 * Portable C99, stdint.h/stddef.h only. tests/test_browser.c covers the
 * parser, the wrapper, the history and every bound.
 */
#ifndef GUI_BROWSER_H
#define GUI_BROWSER_H

#include <stddef.h>
#include <stdint.h>

#include "br_defs.h"
#include "br_url.h"
#include "br_text.h"
#include "br_html.h"
#include "br_wrap.h"
#include "br_nav.h"
#include "br_pages.h"

#endif /* GUI_BROWSER_H */
