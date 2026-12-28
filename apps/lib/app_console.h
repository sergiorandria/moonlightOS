/*
 * app_console.h - console type-ahead helpers.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_CONSOLE_H
#define APP_CONSOLE_H

/* ---- console ----------------------------------------------------------- *
 * The console service takes the same key events the desktop's own key
 * handler sends, and forwards their ASCII to the TTY: that is this
 * desktop's paste path (there is no clipboard service). Character Map
 * copies through it and the Editor's Save types the shell command that
 * writes the page. It is an ordinary message to another service, so an app
 * needs no extra privilege - but it must pace itself, because the console
 * drains one message per slice and drops a forward when the TTY queue is
 * full. */
#define APP_CONSOLE_TID 3u

typedef union {
    msg_key_event_t ev;
    uint64_t w[3]; /* the struct's six 32-bit fields, word-aligned */
} app_key_event_t;

static inline int app_type_char(char c)
{
    app_key_event_t k;
    k.ev.msg_type = MSG_GUI_KEY_EVENT;
    k.ev.msg_id = 0u;
    k.ev.keycode = 0u;
    k.ev.ascii = (uint32_t)(uint8_t)c;
    k.ev.modifiers = 0u;
    k.ev.pressed = 1u;
    return (int)APP_ASEND(APP_CONSOLE_TID, k.w, 3u);
}

/* Type a whole string at the console prompt, one character per slice: the
 * console and TTY each take one message per scheduling round, so yielding
 * between keys is what keeps a long command from being dropped halfway. A
 * full queue is retried, never skipped - a half-typed command would run as
 * a broken one. */
static inline void app_type(const char *s)
{
    while (*s != '\0') /* bound: NUL-terminated */
    {
        while (app_type_char(*s) < 0)
            (void)u_yield();
        s++;
        (void)u_yield();
    }
}

#endif /* APP_CONSOLE_H */
