/* userspace/gui/explorer.h - File System + Trash: model, geometry and colour.
 *
 * File System and Trash are one application (apps/files): one compartment
 * that owns two windows. They share the delete bits - a file deleted in one
 * window is the entry the other lists - so splitting them into two
 * compartments would need a files service between them for no user-visible
 * gain. The client ABI's APP_WINS is two for exactly this app.
 *
 * The model here is deliberately tiny and pure so the interesting behaviour -
 * which entries a folder shows, what a delete does, what a restore re-shows -
 * is host-testable without a framebuffer (tests/test_explorer.c). The paint
 * helpers at the bottom (type column, row icon) are shared by the app and by
 * the display server's hosted fallback for an image without build/files.elf,
 * so an entry cannot look like one thing in the app and another in the
 * fallback.
 *
 * The tree is the Linux one, not a Windows drive letter: `/` is the root and
 * its children are the directories a Linux user actually looks at. It is
 * still a fixed table - this kernel has an initrd and a vault, not a general
 * VFS - so the display is a faithful *view* of a small namespace rather than
 * a drive enumeration that does not exist. Deletion marks a node; Trash
 * lists the marked nodes; restore clears the mark. Nothing is copied, so a
 * restored folder brings its children back with it.
 *
 * Portable C99, stdint.h only, no allocation, no host calls.
 */
#ifndef GUI_EXPLORER_H
#define GUI_EXPLORER_H

#include <stdint.h>

#include "icons.h"

/* ---- node kinds -------------------------------------------------------- */
#define EX_KIND_ROOT 0
#define EX_KIND_FOLDER 1
#define EX_KIND_FILE 2

#define EX_NODES 12
#define EX_NONE 0xFFu

typedef struct
{
    const char *name;
    uint8_t kind;
    uint8_t parent; /* EX_NONE at the root */
} ex_node_t;

/* Table order is display order inside a folder, and a node id is its index,
 * so the same entry always appears in the same row. The root is "/" and the
 * six directories under it are the ones this image actually uses: binaries,
 * configuration, homes, devices, scratch space and the read-only tree. A
 * drive letter (C:) would describe a namespace this machine does not have. */
static const ex_node_t ex_nodes[EX_NODES] = {
    {"/", EX_KIND_ROOT, EX_NONE},
    {"bin", EX_KIND_FOLDER, 0u},
    {"etc", EX_KIND_FOLDER, 0u},
    {"home", EX_KIND_FOLDER, 0u},
    {"dev", EX_KIND_FOLDER, 0u},
    {"tmp", EX_KIND_FOLDER, 0u},
    {"usr", EX_KIND_FOLDER, 0u},
    {"moonsh", EX_KIND_FILE, 1u},
    {"ls", EX_KIND_FILE, 1u},
    {"passwd", EX_KIND_FILE, 2u},
    {"motd", EX_KIND_FILE, 2u},
    {"null", EX_KIND_FILE, 4u},
};

/* Working state: one delete bit per node plus a LIFO of deleted nodes.
 * A node is listed by its folder only while its bit is clear. */
typedef struct
{
    uint8_t deleted[EX_NODES];
    uint8_t trash[EX_NODES];
    uint8_t trash_n;
    uint8_t folder; /* the directory File System is showing */
    uint8_t hist[EX_NODES]; /* Back stack: previous folders, most recent last */
    uint8_t hist_n;
} ex_state_t;

static inline void ex_init(ex_state_t *st)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)EX_NODES; i++) /* bound: EX_NODES */
    {
        st->deleted[i] = 0u;
        st->trash[i] = 0u;
    }
    st->trash_n = 0u;
    st->folder = 0u;
    st->hist_n = 0u;
}

static inline int ex_id_ok(uint32_t id)
{
    return id < (uint32_t)EX_NODES;
}

static inline const char *ex_name(uint32_t id)
{
    return ex_id_ok(id) ? ex_nodes[id].name : "";
}

static inline uint8_t ex_kind(uint32_t id)
{
    return ex_id_ok(id) ? ex_nodes[id].kind : (uint8_t)EX_KIND_FILE;
}

/* A node is live when it is not in the bin and no ancestor is: deleting a
 * folder must hide everything below it without walking the subtree, and a
 * restore must bring the whole folder back the same way. */
static inline int ex_live(const ex_state_t *st, uint32_t id)
{
    uint32_t guard = 0;
    if (!ex_id_ok(id))
        return 0;
    if (st->deleted[id])
        return 0;
    while (ex_id_ok(id) && ex_nodes[id].parent != (uint8_t)EX_NONE && guard++ < (uint32_t)EX_NODES)
    {
        id = ex_nodes[id].parent;
        if (st->deleted[id])
            return 0;
    }
    return 1;
}

static inline int ex_is_folder(uint32_t id)
{
    uint8_t k = ex_kind(id);
    return k != (uint8_t)EX_KIND_FILE;
}

/* Number of live children, and the n-th live child (row order). */
static inline uint32_t ex_child_count(const ex_state_t *st, uint32_t folder)
{
    uint32_t i, n = 0;
    for (i = 0; i < (uint32_t)EX_NODES; i++) /* bound: EX_NODES */
        if (ex_nodes[i].parent == (uint8_t)folder && ex_live(st, i))
            n++;
    return n;
}

static inline uint32_t ex_child_nth(const ex_state_t *st, uint32_t folder, uint32_t n)
{
    uint32_t i, seen = 0;
    for (i = 0; i < (uint32_t)EX_NODES; i++) /* bound: EX_NODES */
    {
        if (ex_nodes[i].parent != (uint8_t)folder || !ex_live(st, i))
            continue;
        if (seen == n)
            return i;
        seen++;
    }
    return (uint32_t)EX_NONE;
}

/* Path shown in the address bar: "/" at the root, "/bin", "/etc/..." below
 * it. Built into a caller buffer so the painter never allocates. Returns the
 * length written (excluding the NUL), truncated to cap-1. */
static inline uint32_t ex_path(const ex_state_t *st, char *buf, uint32_t cap)
{
    uint32_t chain[8], depth = 0, id = st->folder, len = 0, i;
    if (!ex_id_ok(id) || cap == 0u)
        return 0u;
    buf[len++] = '/';
    if (id == 0u /* the root */)
    {
        if (len < cap)
            buf[len] = '\0';
        return (len < cap) ? len : cap - 1u;
    }
    /* Walk up to (but not including) the root: the root's own name is the
     * leading slash already written above. */
    while (id != 0u && ex_nodes[id].parent != (uint8_t)EX_NONE && depth < 8u)
    {
        chain[depth++] = id;
        id = ex_nodes[id].parent;
    }
    while (depth-- > 0u)
    {
        const char *s = ex_nodes[chain[depth]].name;
        if (depth != 0u || len != 1u)
        {
            if (len + 1u < cap)
                buf[len++] = '/';
        }
        for (i = 0; s[i] != '\0' && len + 1u < cap; i++) /* bound: cap */
            buf[len++] = s[i];
    }
    buf[len] = '\0';
    return len;
}

/* Navigation. `ex_goto` remembers the folder it left, so Back is a pop and
 * Up is a goto of the parent; the root has no parent and never moves. */
static inline void ex_goto(ex_state_t *st, uint32_t id)
{
    if (!ex_id_ok(id) || !ex_live(st, id) || !ex_is_folder(id) || id == (uint32_t)st->folder)
        return;
    if (st->hist_n < (uint8_t)EX_NODES)
        st->hist[st->hist_n++] = st->folder;
    st->folder = (uint8_t)id;
}

static inline int ex_can_up(const ex_state_t *st)
{
    return ex_nodes[st->folder].parent != (uint8_t)EX_NONE;
}

static inline int ex_can_back(const ex_state_t *st)
{
    return st->hist_n != 0u;
}

static inline void ex_up(ex_state_t *st)
{
    if (ex_can_up(st))
        ex_goto(st, ex_nodes[st->folder].parent);
}

static inline void ex_back(ex_state_t *st)
{
    if (ex_can_back(st))
        st->folder = st->hist[--st->hist_n];
}

/* ---- keyboard navigation ------------------------------------------------ *
 * A focused window turns arrow/Enter/Backspace/Delete into these actions; the
 * selection arithmetic is pure so the host test pins the clamp/wrap rules
 * without a keyboard device. Deliberately NO wrap-around: walking off the
 * last row keeps the last row selected, which is what 98's list view does
 * and what stops a single Down press in a short list from jumping to the top. */
#define EX_NAV_UP 1
#define EX_NAV_DOWN 2
#define EX_NAV_HOME 3
#define EX_NAV_END 4

/* New selection for `action` over `count` rows, given the current one (-1 =
 * nothing selected). An empty list always yields -1. */
static inline int ex_nav_step(int sel, uint32_t count, uint32_t action)
{
    if (count == 0u)
        return -1;
    /* A selection outside the list (the folder changed under it) behaves like
     * no selection at all: nothing is pointing at a row any more. */
    if (sel < 0 || (uint32_t)sel >= count)
        sel = -1;
    switch (action)
    {
    case EX_NAV_HOME:
        return 0;
    case EX_NAV_END:
        return (int)(count - 1u);
    case EX_NAV_UP:
        return sel > 0 ? sel - 1 : 0; /* with nothing selected, start on row 0 */
    case EX_NAV_DOWN:
        if (sel < 0)
            return 0;
        return (uint32_t)(sel + 1) < count ? sel + 1 : (int)(count - 1u);
    default:
        return sel; /* unknown action: the selection is unchanged */
    }
}

/* ---- Trash ------------------------------------------------------------- */

/* Only files and folders can be deleted: the root would leave the explorer
 * nowhere to stand. The toolbar reads this to grey Delete out, so the button
 * and the model can never disagree about what is deletable. */
static inline int ex_deletable(uint32_t id)
{
    return ex_id_ok(id) && ex_kind(id) != (uint8_t)EX_KIND_ROOT;
}

/* Put a node in the bin. A node already in the bin is a no-op rather than a
 * duplicate. Returns 1 when it moved. */
static inline int ex_delete(ex_state_t *st, uint32_t id)
{
    if (!ex_id_ok(id) || st->trash_n >= (uint8_t)EX_NODES)
        return 0;
    if (!ex_deletable(id))
        return 0;
    if (st->deleted[id])
        return 0;
    st->deleted[id] = 1u;
    st->trash[st->trash_n++] = (uint8_t)id;
    return 1;
}

static inline uint32_t ex_trash_count(const ex_state_t *st)
{
    return st->trash_n;
}

/* Node in bin slot i, or EX_NONE. Slots are append-only until a restore or a
 * sweep closes the gap, so i is a stable handle for one paint pass. */
static inline uint32_t ex_trash_at(const ex_state_t *st, uint32_t i)
{
    return i < (uint32_t)st->trash_n ? (uint32_t)st->trash[i] : (uint32_t)EX_NONE;
}

/* Restore bin slot i: the node becomes live again (with its children).
 * Returns the restored node id, or EX_NONE. */
static inline uint32_t ex_restore(ex_state_t *st, uint32_t i)
{
    uint32_t id, k;
    if (i >= (uint32_t)st->trash_n)
        return (uint32_t)EX_NONE;
    id = (uint32_t)st->trash[i];
    st->deleted[id] = 0u;
    for (k = i; k + 1u < (uint32_t)st->trash_n; k++) /* bound: EX_NODES */
        st->trash[k] = st->trash[k + 1u];
    st->trash_n--;
    return id;
}

static inline void ex_empty_trash(ex_state_t *st)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)st->trash_n; i++) /* bound: EX_NODES */
        st->deleted[st->trash[i]] = 2u;         /* purged: never restorable */
    st->trash_n = 0u;
}

/* A purged node stays hidden forever; ex_delete() must not resurrect it. */
static inline int ex_purged(const ex_state_t *st, uint32_t id)
{
    return ex_id_ok(id) && st->deleted[id] == 2u;
}

/* ---- window geometry (client-local) ------------------------------------ *
 * One layout for both windows: toolbar, address strip, column header, rows,
 * status bar. Every hit-test below reads these, so paint and input can never
 * disagree about where a row is. */
#define EX_CLIENT_W 378u /* outer 384 - 2 x CHROME_BORDER */
#define EX_CLIENT_H 221u /* outer 248 - CHROME_H - CHROME_BORDER */

/* Default outer positions. One app owns both windows, so where they first
 * appear is part of the shared geometry: the app passes these to the server
 * and the hosted fallback uses them for its panels. */
#define EX_WIN_X 296u
#define EX_WIN_Y 132u
#define TR_WIN_X 88u
#define TR_WIN_Y 156u

#define EX_TOOLBAR_H 26u
#define EX_ADDRESS_H 20u
#define EX_HEADER_H 18u
#define EX_STATUS_H 18u
#define EX_ROW_H 20u

#define EX_ROWS_Y (EX_TOOLBAR_H + EX_ADDRESS_H + EX_HEADER_H) /* 64 */
#define EX_ROWS 6u                                            /* default client */
#define EX_ROWS_H (EX_ROWS * EX_ROW_H)                        /* 120 */
#define EX_STATUS_Y (EX_CLIENT_H - EX_STATUS_H)               /* 203 */

/* Dynamic geometry for a resized client. The band above the rows and the
 * status strip are fixed; the list itself grows or shrinks by whole rows,
 * exactly as a 98 list view does when its window is dragged. */
static inline uint32_t ex_status_y(uint32_t ch)
{
    return ch > EX_STATUS_H ? ch - EX_STATUS_H : 0u;
}

static inline uint32_t ex_rows(uint32_t ch)
{
    uint32_t sy = ex_status_y(ch);
    return sy > EX_ROWS_Y ? (sy - EX_ROWS_Y) / EX_ROW_H : 0u;
}

static inline int ex_row_at_client(uint32_t ly, uint32_t ch)
{
    if (ly < EX_ROWS_Y)
        return -1;
    if ((ly - EX_ROWS_Y) / EX_ROW_H >= ex_rows(ch))
        return -1;
    return (int)((ly - EX_ROWS_Y) / EX_ROW_H);
}

/* Toolbar buttons: 0 Back, 1 Up, 2 Delete. */
#define EX_BTN_BACK 0
#define EX_BTN_UP 1
#define EX_BTN_DEL 2
#define EX_BTN_N 3
#define EX_BTN_W 56u
#define EX_BTN_H 20u
#define EX_BTN_Y 3u
#define EX_BTN_GAP 4u
#define EX_BTN_X0 4u

static inline uint32_t ex_btn_x(uint32_t i)
{
    return EX_BTN_X0 + i * (EX_BTN_W + EX_BTN_GAP);
}

static inline int ex_btn_at(uint32_t lx, uint32_t ly)
{
    uint32_t i;
    if (ly < EX_BTN_Y || ly >= EX_BTN_Y + EX_BTN_H)
        return -1;
    for (i = 0; i < (uint32_t)EX_BTN_N; i++) /* bound: EX_BTN_N */
    {
        uint32_t x = ex_btn_x(i);
        if (lx >= x && lx < x + EX_BTN_W)
            return (int)i;
    }
    return -1;
}

/* Row under a client-local point, or -1 (address strip, header, status). */
static inline int ex_row_at(uint32_t ly)
{
    if (ly < EX_ROWS_Y || ly >= EX_ROWS_Y + EX_ROWS_H)
        return -1;
    return (int)((ly - EX_ROWS_Y) / EX_ROW_H);
}

/* ---- Trash geometry ---------------------------------------------------- *
 * Same top strip, but the toolbar holds Restore + Empty. */
#define TR_CLIENT_W 314u
#define TR_CLIENT_H 173u
#define TR_ROWS_Y (EX_TOOLBAR_H + EX_HEADER_H) /* 44: no address bar */
#define TR_ROWS 5u
#define TR_ROWS_H (TR_ROWS * EX_ROW_H)
#define TR_STATUS_Y (TR_CLIENT_H - EX_STATUS_H)

static inline uint32_t tr_status_y(uint32_t ch)
{
    return ch > EX_STATUS_H ? ch - EX_STATUS_H : 0u;
}

static inline uint32_t tr_rows(uint32_t ch)
{
    uint32_t sy = tr_status_y(ch);
    return sy > TR_ROWS_Y ? (sy - TR_ROWS_Y) / EX_ROW_H : 0u;
}

static inline int tr_row_at_client(uint32_t ly, uint32_t ch)
{
    if (ly < TR_ROWS_Y)
        return -1;
    if ((ly - TR_ROWS_Y) / EX_ROW_H >= tr_rows(ch))
        return -1;
    return (int)((ly - TR_ROWS_Y) / EX_ROW_H);
}

#define TR_BTN_N 2
#define TR_BTN_RESTORE 0
#define TR_BTN_EMPTY 1
#define TR_BTN_W 64u

static inline uint32_t tr_btn_x(uint32_t i)
{
    return EX_BTN_X0 + i * (TR_BTN_W + EX_BTN_GAP);
}

static inline int tr_btn_at(uint32_t lx, uint32_t ly)
{
    uint32_t i;
    if (ly < EX_BTN_Y || ly >= EX_BTN_Y + EX_BTN_H)
        return -1;
    for (i = 0; i < (uint32_t)TR_BTN_N; i++) /* bound: TR_BTN_N */
    {
        uint32_t x = tr_btn_x(i);
        if (lx >= x && lx < x + TR_BTN_W)
            return (int)i;
    }
    return -1;
}

static inline int tr_row_at(uint32_t ly)
{
    if (ly < TR_ROWS_Y || ly >= TR_ROWS_Y + TR_ROWS_H)
        return -1;
    return (int)((ly - TR_ROWS_Y) / EX_ROW_H);
}

/* ---- window roles ------------------------------------------------------ *
 * Roles a GUI_EV_OPEN says the user asked for: the desktop starts the app on
 * the first request and afterwards sends the role, so the app creates that
 * window or raises the one it already has. */
#define EX_ROLE_FILES 0u
#define EX_ROLE_TRASH 1u

/* ---- row text and art -------------------------------------------------- */

/* Explorer type column, derived from the node name so the node table stays
 * the single source of truth for what an entry is. "Directory" is the Linux
 * word for a folder; there is no drive type here because the tree starts at
 * the filesystem root rather than at a drive letter. */
static inline const char *ex_type_name(uint32_t id)
{
    const char *s = ex_name(id);
    uint32_t n = 0;
    if (ex_kind(id) == (uint8_t)EX_KIND_FOLDER || ex_kind(id) == (uint8_t)EX_KIND_ROOT)
        return "Directory";
    while (s[n] != '\0' && n < 64u) /* bound: 64 */
        n++;
    if (n >= 4u && s[n - 4u] == '.' && s[n - 1u] == 't')
        return "Text Document";
    if (n >= 4u && s[n - 4u] == '.' && s[n - 1u] == 'g')
        return "Log File";
    return "File";
}

/* A row icon: the folder or the document from icons.h, so a row and the
 * desktop shortcut use the same art. */
static inline const char *const *ex_icon_art(uint32_t id)
{
    return ex_is_folder(id) ? icon_folder : icon_file;
}

#endif /* GUI_EXPLORER_H */
