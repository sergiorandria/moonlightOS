/* pure-model.h - template for host-testable desktop/kernel logic.
 *
 * Rules this template demonstrates:
 *   - no allocation, no globals, no MMIO, no OS headers;
 *   - fixed capacity with a compile-time bound;
 *   - every accepted rectangle is validated, every rejection leaves the model
 *     unchanged;
 *   - topmost-wins hit testing (reverse add order);
 *   - a focus ring that skips statics and disabled items.
 *
 * Copy it, rename MODEL_* to your domain, and delete what you do not need.
 */
#ifndef TEMPLATE_PURE_MODEL_H
#define TEMPLATE_PURE_MODEL_H

#include <stdint.h>

#define MODEL_MAX 16

/* Item classes: the names are examples, not a required taxonomy. */
#define MODEL_BUTTON 0
#define MODEL_STATIC 1

/* State bits. Keep them uint8_t-sized; a model is data, not a class tree. */
#define MODEL_F_FOCUS 1u
#define MODEL_F_DISABLED 2u
#define MODEL_F_DOWN 4u

typedef struct
{
    uint16_t id;      /* caller-chosen; reported on activation */
    int16_t x, y;     /* client coordinates */
    uint16_t w, h;
    uint8_t kind;     /* MODEL_BUTTON / MODEL_STATIC */
    uint8_t flags;    /* MODEL_F_* */
    const char *label; /* BORROWED: the caller keeps the bytes alive */
} model_item_t;

typedef struct
{
    uint8_t n;
    model_item_t item[MODEL_MAX];
} model_t;

_Static_assert(MODEL_MAX <= 0xFFu, "count must fit uint8_t");

static inline void model_init(model_t *m)
{
    m->n = 0u;
}

/* Add one item. Returns its index, or -1 for a bad class/rectangle or a full
 * model. The model is untouched on rejection. */
static inline int model_add(model_t *m, uint8_t kind, uint16_t id, int16_t x, int16_t y,
                            uint16_t w, uint16_t h, const char *label)
{
    model_item_t *it;
    if (kind != MODEL_BUTTON && kind != MODEL_STATIC)
        return -1;
    if (x < 0 || y < 0 || w == 0u || h == 0u)
        return -1;
    if (m->n >= MODEL_MAX)
        return -1;
    it = &m->item[m->n];
    it->kind = kind;
    it->id = id;
    it->x = x;
    it->y = y;
    it->w = w;
    it->h = h;
    it->flags = 0u;
    it->label = label;
    return (int)m->n++;
}

/* Topmost item containing the point, or -1. This model treats statics and
 * disabled items as pointer-transparent; Win98 would let a disabled control
 * consume the click. Keep the choice explicit. */
static inline int model_hit(const model_t *m, int32_t px, int32_t py)
{
    int i;
    for (i = (int)m->n - 1; i >= 0; i--)
    {
        const model_item_t *it = &m->item[i];
        if (it->kind == MODEL_STATIC)
            continue;
        if ((it->flags & MODEL_F_DISABLED) != 0u)
            continue;
        if (px >= it->x && px < (int32_t)it->x + it->w &&
            py >= it->y && py < (int32_t)it->y + it->h)
            return i;
    }
    return -1;
}

/* Focus one item, or -1 if it cannot take focus. Focus is exclusive. */
static inline int model_focus(model_t *m, int i)
{
    uint8_t k;
    if (i < 0 || i >= (int)m->n)
        return -1;
    if (m->item[i].kind == MODEL_STATIC || (m->item[i].flags & MODEL_F_DISABLED) != 0u)
        return -1;
    for (k = 0; k < m->n; k++)
        m->item[k].flags = (uint8_t)(m->item[k].flags & (uint8_t)~MODEL_F_FOCUS);
    m->item[i].flags = (uint8_t)(m->item[i].flags | MODEL_F_FOCUS);
    return i;
}

static inline int model_focused(const model_t *m)
{
    uint8_t k;
    for (k = 0; k < m->n; k++)
        if ((m->item[k].flags & MODEL_F_FOCUS) != 0u)
            return (int)k;
    return -1;
}

/* Move focus by dir (+1 / -1), skipping unfocusable items and wrapping.
 * With nothing focused, forward starts at the first focusable item and
 * backward at the last. */
static inline int model_focus_next(model_t *m, int dir)
{
    int start = model_focused(m);
    int i, step = (dir >= 0) ? 1 : -1;
    if (m->n == 0u)
        return -1;
    if (start < 0)
        start = (step > 0) ? -1 : (int)m->n;
    for (i = 1; i <= (int)m->n; i++)
    {
        int k = ((start + step * i) % (int)m->n + (int)m->n) % (int)m->n;
        if (m->item[k].kind != MODEL_STATIC &&
            (m->item[k].flags & MODEL_F_DISABLED) == 0u)
            return model_focus(m, k);
    }
    return -1;
}

/* Activation: report the id (the WM_COMMAND shape), or -1. */
static inline int model_activate(const model_t *m, int i)
{
    if (i < 0 || i >= (int)m->n)
        return -1;
    if (m->item[i].kind == MODEL_STATIC || (m->item[i].flags & MODEL_F_DISABLED) != 0u)
        return -1;
    return (int)m->item[i].id;
}

#endif /* TEMPLATE_PURE_MODEL_H */
