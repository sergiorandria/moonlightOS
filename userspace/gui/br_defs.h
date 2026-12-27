/*
 * br_defs.h - browser limits, URLs and document state.
 *
 * Verbatim split from browser.h; included only by that header. Not
 * standalone: shares document state and text helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_BR_DEFS_H
#define GUI_BR_DEFS_H

#define BR_MAX_URL 120
#define BR_MAX_TEXT 12288
#define BR_MAX_LINES 256
#define BR_COLS 48
#define BR_ROWS 15
#define BR_HIST 4

/* The start page is also the default address: it exercises the tunnel on
 * the first Enter (the host proxy serves it locally, so the demo works
 * even when the machine has no internet route). */
#define BR_HOME_URL "http://10.0.2.2:8088/"

/* Where a bare word or phrase goes. The address bar is a browser's one input,
 * so typing `moonlight os` must not become http://moonlightos (a DNS failure):
 * it becomes a search. The proxy fetches the engine over HTTPS, and the
 * results page prints each result's URL as text, which is how the user gets
 * an address to type (this browser has no clickable links). */
#define BR_SEARCH_URL "https://lite.duckduckgo.com/lite/?q="

typedef struct
{
    char url[BR_MAX_URL + 1];
    uint16_t url_len;

    char text[BR_MAX_TEXT + 1];
    uint16_t text_len;

    uint16_t line_start[BR_MAX_LINES];
    uint16_t line_len[BR_MAX_LINES];
    uint16_t nlines;
    uint16_t scroll;

    char hist[BR_HIST][BR_MAX_URL + 1];
    uint8_t hist_n;

    /* Streaming parser state. */
    uint8_t in_tag;
    uint8_t tag_close;
    uint8_t tag_len;
    char tag[8];
    uint8_t in_ent;
    uint8_t ent_len;
    char ent[12];
    uint8_t skip;       /* 1 inside <script>, 2 inside <style> */
    uint8_t pending_sp; /* a whitespace run is waiting for its word */
    uint8_t truncated;

    /* Status line: 0 idle, 1 fetching, 2 ok, 3 error. */
    uint8_t status;
    uint16_t status_code; /* bytes fetched, or the transport stage that failed */
    /* On status 3 from a connect failure, the net service's reason in word 1:
     * 1 no route, 2 SYN send failed, 3 timeout, 4 refused. 0 when the failure
     * was not a connect (the stage alone says where it broke). */
    uint16_t err_rc;
} br_state;

#endif /* GUI_BR_DEFS_H */
