/*
 * editor_io.h - save, key handling and clipboard operations.
 *
 * Verbatim split from apps/editor/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares editor state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_EDITOR_IO_H
#define APPS_EDITOR_IO_H

/* Serialise the page and type it at the shell prompt, one command per line:
 * the first truncates the file, the rest append. One character per console
 * slice (app_type) keeps the console/TTY path from dropping a burst. */
static void save_page(void)
{
    uint32_t off = 0, total = ed_bytes(&ed);
    char cmd[ED_CMD_MAX];

    app_type("\x03"); /* drop any half-typed prompt line first */
    for (;;)          /* bound: total / ED_SAVE_CHUNK + 1 commands */
    {
        const char *verb = off == 0u ? "write -x " : "write -a -x ";
        uint32_t c = 0, n = 0, k;
        for (k = 0; verb[k] != '\0' && c + 1u < (uint32_t)sizeof(cmd); k++) /* bound: 24 */
            cmd[c++] = verb[k];
        for (k = 0; ed_name[k] != '\0' && c + 1u < (uint32_t)sizeof(cmd); k++)
            cmd[c++] = ed_name[k]; /* bound: path length */
        if (c + 1u < (uint32_t)sizeof(cmd))
            cmd[c++] = ' ';
        while (n < ED_SAVE_CHUNK && off < total && c + 2u < (uint32_t)sizeof(cmd)) /* bound: 40 */
        {
            int b = ed_byte(&ed, off, 0);
            off++;
            cmd[c++] = ed_hexdig[(b >> 4) & 0xF];
            cmd[c++] = ed_hexdig[b & 0xF];
            n++;
        }
        cmd[c] = '\0';
        app_type(cmd);
        app_type("\n");
        if (off >= total)
            break;
    }
    ed.dirty = 0u;
    update_title();
    app_sync(&app);
}

/* One key press: 1 when it changed the page. */
static int key_press(uint32_t code, char ch)
{
    int structural = 0, row0 = (int)ed.row;
    uint8_t used = ed.used;

    switch (code)
    {
    case KEY_BACKSPACE:
        (void)ed_backspace(&ed);
        break;
    case KEY_DELETE:
        (void)ed_delete(&ed);
        break;
    case KEY_ENTER:
    case 96u: /* keypad Enter */
        (void)ed_newline(&ed);
        break;
    case KEY_UP:
        ed_up(&ed);
        break;
    case KEY_DOWN:
        ed_down(&ed);
        break;
    case KEY_LEFT:
        ed_left(&ed);
        break;
    case KEY_RIGHT:
        ed_right(&ed);
        break;
    case KEY_HOME:
        ed_home(&ed);
        break;
    case KEY_END:
        ed_end(&ed);
        break;
    default:
        if (ch == '\0')
            return 0;
        (void)ed_insert(&ed, ch);
        break;
    }
    structural = ed.used != used;
    /* A join/delete can change the rows below the caret; repaint from the
     * smaller of the old and new caret row to the last used line. */
    if (structural)
        repaint_after(0, 0, 1);
    else
        repaint_after(row0, (int)ed.row, 0);
    return 1;
}

/* Copy the whole page to the clipboard: lines joined by '\n', no trailing
 * newline, truncated only by the clipboard's own cap. */
static void copy_doc(void)
{
    char buf[GUI_CLIP_MAX + 1];
    uint32_t n = 0, r, c;
    for (r = 0; r < (uint32_t)ed.used && n < (uint32_t)GUI_CLIP_MAX; r++) /* bound: ED_LINES */
    {
        if (r > 0u)
            buf[n++] = '\n';
        for (c = 0; c < ed_len(&ed, r) && n < (uint32_t)GUI_CLIP_MAX; c++) /* bound: ED_LINE_MAX */
            buf[n++] = ed.line[r][c];
    }
    buf[n] = '\0';
    (void)app_clip_set(&app, buf);
}

/* Paste the clipboard at the caret: newlines split lines, printable ASCII
 * inserts, everything else is skipped. Refusals from the model (full page,
 * full line) just stop that character landing, as a fast typist's would. */
static void paste_clip(void)
{
    char buf[GUI_CLIP_MAX + 1];
    int n = app_clip_get(&app, buf, (uint32_t)sizeof(buf));
    int i;
    if (n <= 0)
        return;
    for (i = 0; i < n; i++) /* bound: GUI_CLIP_MAX */
    {
        char c = buf[i];
        if (c == '\n')
            (void)ed_newline(&ed);
        else if (c >= ' ' && c < 0x7F)
            (void)ed_insert(&ed, c);
    }
    repaint_after(0, 0, 1);
}

/* Load readback bytes as the new document: fresh page, lines split on
 * '\n', printable ASCII inserted at the caret (the model refuses what
 * does not fit, exactly as fast typing would). The path becomes the
 * document's name, so Save writes back where it came from. */
static void load_readback(const uint8_t *data, uint32_t len)
{
    uint32_t i, k = 0;
    ed_init(&ed);
    for (i = 0; i < len; i++) /* bound: GUI_FRD_MAX */
    {
        char c = (char)data[i];
        if (c == '\n')
        {
            if (!ed_newline(&ed))
                break;
        }
        else if (c >= ' ' && c < 0x7F)
            (void)ed_insert(&ed, c);
    }
    while (ed_read_path[k] != '\0' && k < (uint32_t)sizeof(ed_name) - 1u)
    {
        ed_name[k] = ed_read_path[k];
        k++;
    }
    ed_name[k] = '\0';
    ed.dirty = 0u;
    paint_all();
    update_title();
}

#endif /* APPS_EDITOR_IO_H */
