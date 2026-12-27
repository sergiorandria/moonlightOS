/*
 * user_a.h - display RPC helper and compositor client demo thread.
 *
 * Verbatim split from user.c; included only by user.c as the single
 * kernel translation unit. Not standalone: shares file-scope
 * helpers and stack symbols defined earlier in the TU.
 */
#ifndef USER_A_H
#define USER_A_H

/* S4d display RPC: one SEND to the display server (tid 10) and one reply
 * RECV on EP0. Every accepted call answers non-negative: a status for most,
 * the chosen window id for WM_CREATE. A negative reply (or a bad send) parks
 * the caller marker-free. */
__attribute__((section(".utext"), noinline)) static void gui_call(uint64_t *m, unsigned long n)
{
    uint64_t rep[4];
    unsigned long s = 0, q = 0, o = 0;
    if (usend(10, m, n) != 0)
        upark();
    if (urecv(0, rep, 4, &s, &q, &o) < 1 || (long)rep[0] < 0)
        upark();
}

/* Thread A: compositor client demo. This is the only in-kernel U-mode
 * client: it creates two overlapping windows in the display server, paints
 * their client areas and text, then asks for a compose. Every call is
 * SEND EP10 + reply RECV EP0, so the thread blocks on the gui service
 * instead of spinning, and any denial parks marker-free (the server prints
 * "GUI: composed ok" only after accepting the whole chain). */
__attribute__((section(".utext"), noinline)) void user_a_main(void)
{
    uint64_t m[4];

    /* Message layout (userspace/gui/display.h): word 0 is tag | id << 32,
     * then xy, then the call's payload words. The id left the payload when
     * it outgrew the two bits WM_TEXT used to steal from x/y. */

    /* Window 0 "Files": outer (330,150) 360x220, over the console's right
     * half like a real desktop window. */
    m[0] = 7; /* GUI_RPC_WM_CREATE, id 0 */
    m[1] = (330UL << 16) | 150UL;
    m[2] = (360UL << 16) | 220UL;
    gui_call(m, 3);
    /* Title, four bytes at a time: "File" then "s". */
    m[0] = 13; /* GUI_RPC_WM_TITLE, id 0 */
    m[1] = 0;
    m[2] = (uint64_t)'F' | ((uint64_t)'i' << 8) | ((uint64_t)'l' << 16) | ((uint64_t)'e' << 24);
    gui_call(m, 3);
    m[1] = 4;
    m[2] = (uint64_t)'s';
    gui_call(m, 3);
    /* Window 1 "Monitor": outer (390,250) 340x200, cascaded over 0. */
    m[0] = (1UL << 32) | 7;
    m[1] = (390UL << 16) | 250UL;
    m[2] = (340UL << 16) | 200UL;
    gui_call(m, 3);
    m[0] = (1UL << 32) | 13;
    m[1] = 0;
    m[2] = (uint64_t)'M' | ((uint64_t)'o' << 8) | ((uint64_t)'n' << 16) | ((uint64_t)'i' << 24);
    gui_call(m, 3);
    m[1] = 4;
    m[2] = (uint64_t)'t' | ((uint64_t)'o' << 8) | ((uint64_t)'r' << 16);
    gui_call(m, 3);
    /* Client area of window 0 (354x193): a file browser, painted entirely
     * by the client. The server never writes here - it only blits the
     * surface - so this is the same hierarchy a real app would use, just
     * exercised from the in-kernel demo. w2 packs (12-bit rgb, w, h) in
     * 10-bit fields, so every rect below stays under 1024 pixels wide. */
    m[0] = 10; /* GUI_RPC_WM_FILL, id 0 */
    m[1] = 0;                       /* white page */
    m[2] = (0xFFFUL << 20) | (354UL << 10) | 193UL;
    gui_call(m, 3);
    m[1] = 0;                       /* menu strip, XP's light chrome grey */
    m[2] = (0xAAAUL << 20) | (354UL << 10) | 21UL;
    gui_call(m, 3);
    m[1] = (0UL << 16) | 21UL;      /* 1px rule under the menu strip */
    m[2] = (0x888UL << 20) | (354UL << 10) | 1UL;
    gui_call(m, 3);
    m[1] = (0UL << 16) | 22UL;      /* task pane: XP's blue sidebar */
    m[2] = (0x7ADUL << 20) | (116UL << 10) | 171UL;
    gui_call(m, 3);
    m[1] = (116UL << 16) | 22UL;    /* divider beside the sidebar */
    m[2] = (0x48AUL << 20) | (1UL << 10) | 171UL;
    gui_call(m, 3);
    /* Sidebar rows, then the file rows in the list pane. */
    m[1] = (8UL << 16) | 36UL;
    m[2] = (0xDEFUL << 20) | (100UL << 10) | 1UL;
    gui_call(m, 3);
    m[1] = (8UL << 16) | 60UL;
    gui_call(m, 3);
    m[1] = (8UL << 16) | 84UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 40UL;
    m[2] = (0xEDCUL << 20) | (210UL << 10) | 1UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 66UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 92UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 118UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 144UL;
    gui_call(m, 3);
    /* Client area of window 1 (334x173): a dark instrument panel with a
     * five-bar chart. Same rule: every pixel is the client's own. */
    m[0] = (1UL << 32) | 10;
    m[1] = 0;
    m[2] = (0x013UL << 20) | (334UL << 10) | 173UL;
    gui_call(m, 3);
    m[1] = (10UL << 16) | 20UL;     /* plot frame: top, left, base */
    m[2] = (0x666UL << 20) | (300UL << 10) | 1UL;
    gui_call(m, 3);
    m[1] = (10UL << 16) | 20UL;
    m[2] = (0x666UL << 20) | (1UL << 10) | 131UL;
    gui_call(m, 3);
    m[1] = (10UL << 16) | 150UL;
    m[2] = (0x666UL << 20) | (300UL << 10) | 1UL;
    gui_call(m, 3);
    /* Five green bars, 30px wide on a 55px pitch, growing from the base. */
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 40UL;
    m[1] = (30UL << 16) | 110UL;
    gui_call(m, 3);
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 70UL;
    m[1] = (85UL << 16) | 80UL;
    gui_call(m, 3);
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 55UL;
    m[1] = (140UL << 16) | 95UL;
    gui_call(m, 3);
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 95UL;
    m[1] = (195UL << 16) | 55UL;
    gui_call(m, 3);
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 60UL;
    m[1] = (250UL << 16) | 90UL;
    gui_call(m, 3);
    /* Window 0's menu row: "File" "Edit" "View" in white on the blue band
     * at client y=3. The window's NAME belongs to the server's caption - a
     * client that paints its own title again would put two captions on one
     * window - so the client's top band is a menu bar, exactly as an XP app
     * uses that row. Each label is one 4-cell run at its own x. The band is
     * the palette's light grey (VGA 7) so the text background matches the
     * fill exactly: a glyph cell must never show a different shade. */
    m[0] = 11; /* GUI_RPC_WM_TEXT, id 0 */
    m[2] = (4UL << 16) | (7UL << 8) | 0UL; /* len, bg VGA 7 (== 0xAAA band), fg 0 */
    m[1] = (8UL << 16) | 3UL;
    m[3] = (uint64_t)'F' | ((uint64_t)'i' << 8) | ((uint64_t)'l' << 16) | ((uint64_t)'e' << 24);
    gui_call(m, 4);
    m[1] = (56UL << 16) | 3UL;
    m[3] = (uint64_t)'E' | ((uint64_t)'d' << 8) | ((uint64_t)'i' << 16) | ((uint64_t)'t' << 24);
    gui_call(m, 4);
    m[1] = (104UL << 16) | 3UL;
    m[3] = (uint64_t)'V' | ((uint64_t)'i' << 8) | ((uint64_t)'e' << 16) | ((uint64_t)'w' << 24);
    gui_call(m, 4);
    /* "MON" in window 1 at client (10,4), light green on the dark panel. */
    m[0] = (1UL << 32) | 11;
    m[1] = (10UL << 16) | 4UL;
    m[2] = (4UL << 16) | (0UL << 8) | 10UL;
    m[3] = (uint64_t)'M' | ((uint64_t)'O' << 8) | ((uint64_t)'N' << 16);
    gui_call(m, 4);
    /* Compose: proves the windows reached the server and paint in order. */
    m[0] = 9; /* GUI_RPC_COMPOSE */
    gui_call(m, 1);
    /* Both demo windows are scaffolding, not applications: the fake file
     * browser and the bar chart exist to drive WM_CREATE/FILL/TEXT/COMPOSE
     * through the real client path once. Leaving them on screen parks two
     * dead windows over the console for the rest of the session, so the demo
     * takes them down again - and the two WM_DESTROY calls prove teardown
     * the same way the paint calls above proved creation. */
    m[0] = 8; /* GUI_RPC_WM_DESTROY, id 0 */
    gui_call(m, 1);
    m[0] = (1UL << 32) | 8;
    gui_call(m, 1);
    upark();
}

#endif /* USER_A_H */
