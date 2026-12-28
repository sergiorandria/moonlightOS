/*
 * paint_state.h - paint state and menu command ids.
 *
 * Verbatim split from apps/paint/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares paint state
 * and model helpers defined in earlier headers.
 */
#ifndef APPS_PAINT_STATE_H
#define APPS_PAINT_STATE_H

static app_t app;
static pa_t pa;
/* Client size at the last full paint. The server preserves the overlap
 * across a resize, so GUI_EV_SIZE only blanks the newly exposed canvas
 * strips instead of wiping the sheet the way paint_all() does. */
static uint32_t pa_prev_cw, pa_prev_ch;

/* Menu command ids (our own; the bar shape follows Paint's 98 template). */
#define PA_CMD_NEW 1u
#define PA_CMD_EXIT 3u
#define PA_CMD_CLEAR 10u
#define PA_CMD_TOOLBOX 20u  /* checked + grayed: always shown */
#define PA_CMD_COLORBOX 21u /* checked + grayed: always shown */
#define PA_CMD_ABOUT 30u

#endif /* APPS_PAINT_STATE_H */
