/*
 * editor_state.h - editor state, command ids and hex alphabet.
 *
 * Verbatim split from apps/editor/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares editor state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_EDITOR_STATE_H
#define APPS_EDITOR_STATE_H

static app_t app;
static ed_t ed;

#define ED_PATH "/note.txt"
static char ed_name[64] = ED_PATH; /* the path Save writes; Save As repoints it */
static int ed_save_as_pending;     /* a Save As dialog is open for us */
static int ed_open_pending;        /* an Open dialog is open for us */
static int ed_read_pending;        /* a FILE_READ capture is running for us */
static char ed_read_path[64];      /* path the running read will name the doc */
#define ED_SAVE_CHUNK 40u /* document bytes per write command */
#define ED_CMD_MAX 128u

/* Menu command ids. The bar/item split mirrors Notepad's template (File,
 * Edit, Search, Help); only the ids are ours. A command the app cannot
 * honour is still listed and grayed, the way Notepad shows Undo/Cut with
 * nothing to act on. */
#define ED_CMD_NEW 1u
#define ED_CMD_SAVE 2u
#define ED_CMD_SAVE_AS 3u /* server file dialog */
#define ED_CMD_OPEN 4u    /* server file dialog + readback */
#define ED_CMD_EXIT 5u
#define ED_CMD_UNDO 10u /* grayed */
#define ED_CMD_CUT 11u  /* grayed */
#define ED_CMD_COPY 12u /* grayed */
#define ED_CMD_PASTE 13u
#define ED_CMD_DELETE 14u
#define ED_CMD_SELECT_ALL 15u /* grayed */
#define ED_CMD_FIND 20u       /* grayed: no find dialog yet */
#define ED_CMD_FIND_NEXT 21u  /* grayed */
#define ED_CMD_WORD_WRAP 22u  /* checked + grayed: this page never wraps */
#define ED_CMD_HELP_TOPICS 30u
#define ED_CMD_ABOUT 31u

static const char ed_hexdig[16] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};

#endif /* APPS_EDITOR_STATE_H */
