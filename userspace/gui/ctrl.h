/* userspace/gui/ctrl.h - child controls, the Win98 USER window-tree model.
 *
 * Windows 98 has no widget toolkit: a button, a check box and a static label
 * are all CHILD windows created with CreateWindowEx("Button", ...) and the
 * parent is notified with WM_COMMAND. The common-control DLL is a library of
 * exactly that shape - comctl32 imports USER32!RegisterClassA,
 * USER32!CreateWindowExA, USER32!DefWindowProcA and GDI32!BeginPaint from the
 * real Windows 98 SE image, which is what this header mirrors at the scale
 * this desktop can afford.
 *
 * The model is deliberately pure geometry and state: no pixels, no fonts, no
 * arena. The display server paints a control with surf_button()/surf_bevel()
 * and asks this header what is under the pointer and which control owns the
 * keyboard. That split is what lets tests/test_ctrl.c pin the focus order and
 * the hit-testing on the host, exactly as tests/test_compositor.c pins the
 * window manager.
 *
 * Coordinate space: CLIENT-LOCAL pixels of the owning window, the same space
 * surf_button() paints in. Controls are added in paint order (later ones are
 * on top) and every rectangle must be non-negative and non-empty; a control
 * that would overlap another is legal and the topmost one wins the hit test.
 *
 * Portable C99, stdint.h only, no allocation, no host calls.
 */
#ifndef GUI_CTRL_H
#define GUI_CTRL_H

#include <stdint.h>

/* Room for the calculator's 23 key buttons plus a future dialog's field and
 * buttons. The list is a fixed array: the server never allocates. */
#define CTRL_MAX 32
/* Index sentinel (not a control id: ids are caller-chosen, 0 is valid). */
#define CTRL_NONE 0xFFu

/* Control classes. The names are the Win98 class names in spirit: BUTTON
 * covers push buttons, check boxes and radio buttons, which share the class
 * and differ by style (BS_PUSHBUTTON / BS_CHECKBOX / BS_RADIOBUTTON). */
#define CTRL_BUTTON 0
#define CTRL_CHECK 1
#define CTRL_RADIO 2
#define CTRL_STATIC 3 /* label: never focusable, never clicked */
#define CTRL_TYPE_MAX CTRL_STATIC

/* State bits. FOCUS is the Tab stop the dialog manager would give the
 * control; DOWN is a press in flight; CHECK is BS_CHECKED; DISABLED is
 * WS_DISABLED (greyed by the painter, skipped by focus and hit tests). */
#define CTRL_F_FOCUS 0x01u
#define CTRL_F_DOWN 0x02u
#define CTRL_F_CHECK 0x04u
#define CTRL_F_DISABLED 0x08u

typedef struct
{
    uint16_t id; /* WM_COMMAND id: the caller's key/command number */
    int16_t x, y;
    uint16_t w, h;
    uint8_t type;  /* CTRL_* */
    uint8_t flags; /* CTRL_F_* */
    const char *label;
} ctrl_t;

typedef struct
{
    ctrl_t c[CTRL_MAX];
    uint8_t n;     /* controls in paint order */
    uint8_t focus; /* index of the focus owner, or CTRL_NONE */
} ctrl_list_t;

_Static_assert(CTRL_MAX <= 255, "the control count is a uint8_t");

static inline void ctrl_init(ctrl_list_t *l)
{
    if (!l)
        return;
    l->n = 0;
    l->focus = CTRL_NONE;
}

/* Append one control. Returns its index, or -1 when the list is full, the
 * class is unknown, the rectangle is empty, or the rectangle cannot be
 * addressed (a negative origin would alias an unsigned hit test). */
static inline int ctrl_add(ctrl_list_t *l, uint8_t type, uint16_t id, int16_t x, int16_t y,
                           uint16_t w, uint16_t h, const char *label)
{
    ctrl_t *c;
    if (!l || l->n >= (uint8_t)CTRL_MAX || type > (uint8_t)CTRL_TYPE_MAX)
        return -1;
    if (w == 0u || h == 0u || x < 0 || y < 0)
        return -1;
    c = &l->c[l->n];
    c->id = id;
    c->x = x;
    c->y = y;
    c->w = w;
    c->h = h;
    c->type = type;
    c->flags = 0u;
    c->label = label;
    l->n++;
    return (int)l->n - 1;
}

static inline int ctrl_count(const ctrl_list_t *l)
{
    return l ? (int)l->n : 0;
}

static inline int ctrl_index_ok(const ctrl_list_t *l, int i)
{
    return l && i >= 0 && i < (int)l->n;
}

/* A control takes focus when it is not a label and not disabled: the same
 * rule USER applies when it builds a dialog's Tab order. */
static inline int ctrl_focusable(const ctrl_list_t *l, int i)
{
    const ctrl_t *c;
    if (!ctrl_index_ok(l, i))
        return 0;
    c = &l->c[i];
    if (c->type == (uint8_t)CTRL_STATIC)
        return 0;
    if (c->flags & (uint8_t)CTRL_F_DISABLED)
        return 0;
    return 1;
}

/* Control under a client-local point, or -1. Iteration is top-down, so a
 * control added later (painted later) wins an overlap, as a real child
 * window higher in z-order does. Labels are transparent to the pointer. */
static inline int ctrl_hit(const ctrl_list_t *l, uint32_t x, uint32_t y)
{
    int i;
    if (!l)
        return -1;
    for (i = (int)l->n - 1; i >= 0; i--)
    {
        const ctrl_t *c = &l->c[i];
        uint32_t cx, cy;
        if (c->type == (uint8_t)CTRL_STATIC)
            continue;
        if (c->flags & (uint8_t)CTRL_F_DISABLED)
            continue;
        /* ctrl_add() rejected negative origins, so the cast is exact. */
        cx = (uint32_t)c->x;
        cy = (uint32_t)c->y;
        if (x < cx || y < cy)
            continue;
        if (x >= cx + (uint32_t)c->w || y >= cy + (uint32_t)c->h)
            continue;
        return i;
    }
    return -1;
}

/* Move the focus ring to index i. Clears the bit on the previous owner so a
 * painter can read one flag from one control. -1 when i is not focusable. */
static inline int ctrl_focus(ctrl_list_t *l, int i)
{
    uint8_t k;
    if (!ctrl_focusable(l, i))
        return -1;
    for (k = 0; k < l->n; k++)
        l->c[k].flags = (uint8_t)(l->c[k].flags & ~(uint8_t)CTRL_F_FOCUS);
    l->c[i].flags = (uint8_t)(l->c[i].flags | (uint8_t)CTRL_F_FOCUS);
    l->focus = (uint8_t)i;
    return i;
}

/* Tab / Shift+Tab: the next focusable control in `dir` (+1 forward, any
 * other value backward), wrapping around the list the way a dialog does.
 * Starting from no focus lands on the first (forward) or last (backward)
 * focusable control. Returns the new index, or -1 when nothing is focusable. */
static inline int ctrl_focus_next(ctrl_list_t *l, int dir)
{
    int n, start, step, k;
    if (!l || l->n == 0u)
        return -1;
    n = (int)l->n;
    step = (dir > 0) ? 1 : -1;
    if (l->focus == (uint8_t)CTRL_NONE || !ctrl_index_ok(l, (int)l->focus))
        start = (step > 0) ? -1 : 0;
    else
        start = (int)l->focus;
    for (k = 1; k <= n; k++)
    {
        int i = start + k * step;
        i %= n;
        if (i < 0)
            i += n;
        if (ctrl_focusable(l, i))
            return ctrl_focus(l, i);
    }
    return -1;
}

/* Press the control: a push button reports its id, a check box toggles and
 * reports its id, a radio button turns itself on and every other radio in
 * the list off and reports its id. A label, a disabled control or a bad
 * index returns -1 (nothing to notify the parent about). */
static inline int ctrl_activate(ctrl_list_t *l, int i)
{
    ctrl_t *c;
    uint8_t k;
    if (!ctrl_focusable(l, i))
        return -1;
    c = &l->c[i];
    switch (c->type)
    {
    case (uint8_t)CTRL_CHECK:
        c->flags = (uint8_t)(c->flags ^ (uint8_t)CTRL_F_CHECK);
        break;
    case (uint8_t)CTRL_RADIO:
        for (k = 0; k < l->n; k++)
            if (l->c[k].type == (uint8_t)CTRL_RADIO)
                l->c[k].flags = (uint8_t)(l->c[k].flags & ~(uint8_t)CTRL_F_CHECK);
        c->flags = (uint8_t)(c->flags | (uint8_t)CTRL_F_CHECK);
        break;
    default:
        break; /* push button: the id alone is the notification */
    }
    return (int)c->id;
}

/* Apply the press/release relief a painter needs. A press on a push button
 * sets DOWN; the release clears it. A check/radio keeps its state. */
static inline void ctrl_set_down(ctrl_list_t *l, int i, int down)
{
    if (!ctrl_index_ok(l, i))
        return;
    if (down)
        l->c[i].flags = (uint8_t)(l->c[i].flags | (uint8_t)CTRL_F_DOWN);
    else
        l->c[i].flags = (uint8_t)(l->c[i].flags & ~(uint8_t)CTRL_F_DOWN);
}

static inline int ctrl_focused(const ctrl_list_t *l)
{
    if (!l || l->focus == (uint8_t)CTRL_NONE || !ctrl_index_ok(l, (int)l->focus))
        return -1;
    if (!ctrl_focusable(l, (int)l->focus))
        return -1;
    return (int)l->focus;
}

#endif /* GUI_CTRL_H */
