/* userspace/gui/mines.h - Minesweeper, the 98 beginner board (window id 4).
 *
 * Nine by nine with ten mines, the board 98 opens with: a counter, a smiley
 * reset button, and a 9x9 field of 16-pixel cells. Right-click plants a
 * flag, left-click clears a cell, and the smiley starts a new game - the
 * three controls a user already has in their hands.
 *
 * Two rules make it feel like the original rather than "a grid":
 *   - the FIRST left click never loses: mines are placed after it, and the
 *     clicked cell plus its eight neighbours are excluded while there is
 *     room to exclude them (exactly 9+10 <= 81 here, so there always is);
 *   - clearing a cell with no neighbouring mines floods its neighbours,
 *     which is what makes an opening click open a region instead of one
 *     square.
 *
 * The window is the smallest surface in the arena (240x200), so every
 * constant below is sized to that, and the layout is exposed as pure
 * functions: the painter and the hit test share one geometry, and
 * tests/test_apps.c checks they agree.
 *
 * Portable C99, stdint.h only. No allocation, no float, no host calls: mine
 * placement is a fixed xorshift over a caller-supplied seed, so a test can
 * pin the exact board.
 */
#ifndef GUI_MINES_H
#define GUI_MINES_H

#include <stdint.h>

#define MS_W 9
#define MS_H 9
#define MS_MINES 10
#define MS_CELL 16u
#define MS_PAD 4u
#define MS_HEADER_H 28u

#define MS_BOARD_W (MS_W * MS_CELL)  /* 144 */
#define MS_BOARD_H (MS_H * MS_CELL)  /* 144 */
#define MS_BOARD_X MS_PAD
#define MS_BOARD_Y (MS_PAD + MS_HEADER_H + MS_PAD) /* 36 */
#define MS_CLIENT_W (MS_PAD * 2u + MS_BOARD_W)     /* 152 */
#define MS_CLIENT_H (MS_BOARD_Y + MS_BOARD_H + MS_PAD) /* 184 */

/* The smiley button, centred: 16x16 is the face itself. */
#define MS_FACE_W 20u
#define MS_FACE_H 20u
#define MS_FACE_X ((MS_CLIENT_W - MS_FACE_W) / 2u)
#define MS_FACE_Y (MS_PAD + (MS_HEADER_H - MS_FACE_H) / 2u)

#define MS_COUNTER_X (MS_PAD + 2u)
#define MS_COUNTER_Y (MS_PAD + 8u)
#define MS_TIMER_X (MS_CLIENT_W - MS_PAD - 2u - 3u * 8u)
#define MS_TIMER_Y (MS_PAD + 8u)

#define MS_FACE_SMILE 0
#define MS_FACE_WIN 1
#define MS_FACE_LOSE 2

typedef struct
{
    uint8_t mine[MS_H][MS_W];
    uint8_t open[MS_H][MS_W]; /* revealed */
    uint8_t flag[MS_H][MS_W];
    uint8_t num[MS_H][MS_W]; /* neighbouring mine count, 0..8 */
    uint8_t started;         /* mines placed (the first click happened) */
    uint8_t over;            /* lost */
    uint8_t won;
    uint8_t opened; /* revealed cells */
    uint8_t flags;  /* flags planted */
    uint8_t face;   /* MS_FACE_* */
    uint32_t rng;   /* xorshift state, seeded by ms_init */
} ms_t;

static inline int ms_cell_ok(int x, int y)
{
    return x >= 0 && x < MS_W && y >= 0 && y < MS_H;
}

/* Flag count as the 98 counter shows it: mines left, which may go negative
 * when a user over-flags (the original prints a leading '-' too). */
static inline int ms_mines_left(const ms_t *m)
{
    return MS_MINES - (int)m->flags;
}

static inline uint32_t ms_cell_x(int x) { return MS_BOARD_X + (uint32_t)x * MS_CELL; }
static inline uint32_t ms_cell_y(int y) { return MS_BOARD_Y + (uint32_t)y * MS_CELL; }

/* Cell under a client-local point, or -1 for the header/padding. */
static inline int ms_cell_at(uint32_t lx, uint32_t ly)
{
    int x, y;
    if (lx < MS_BOARD_X || ly < MS_BOARD_Y)
        return -1;
    if (lx >= MS_BOARD_X + MS_BOARD_W || ly >= MS_BOARD_Y + MS_BOARD_H)
        return -1;
    x = (int)((lx - MS_BOARD_X) / MS_CELL);
    y = (int)((ly - MS_BOARD_Y) / MS_CELL);
    if (!ms_cell_ok(x, y))
        return -1;
    return y * MS_W + x;
}

static inline int ms_face_hit(uint32_t lx, uint32_t ly)
{
    return lx >= MS_FACE_X && lx < MS_FACE_X + MS_FACE_W &&
           ly >= MS_FACE_Y && ly < MS_FACE_Y + MS_FACE_H;
}

static inline uint32_t ms_rand(uint32_t *s)
{
    uint32_t v = *s;
    v ^= v << 13;
    v ^= v >> 17;
    v ^= v << 5;
    *s = v ? v : 0x9E3779B9u;
    return *s;
}

/* Clear the board. The seed is kept: ms_init sets it once, and the smiley
 * keeps producing different games from the running state. */
static inline void ms_reset(ms_t *m)
{
    int x, y;
    for (y = 0; y < MS_H; y++)
    {
        for (x = 0; x < MS_W; x++)
        {
            m->mine[y][x] = 0;
            m->open[y][x] = 0;
            m->flag[y][x] = 0;
            m->num[y][x] = 0;
        }
    }
    m->started = 0;
    m->over = 0;
    m->won = 0;
    m->opened = 0;
    m->flags = 0;
    m->face = MS_FACE_SMILE;
    if (m->rng == 0)
        m->rng = 0x2545F491u; /* xorshift must never be seeded with 0 */
}

static inline void ms_init(ms_t *m, uint32_t seed)
{
    if (!m)
        return;
    m->rng = seed ? seed : 0x2545F491u;
    ms_reset(m);
}

/* Neighbouring mine count for a cell (assumes mines are placed). */
static inline uint8_t ms_count_around(const ms_t *m, int x, int y)
{
    int dx, dy;
    uint8_t n = 0;
    for (dy = -1; dy <= 1; dy++)
    {
        for (dx = -1; dx <= 1; dx++)
        {
            if (dx == 0 && dy == 0)
                continue;
            if (ms_cell_ok(x + dx, y + dy) && m->mine[y + dy][x + dx])
                n++;
        }
    }
    return n;
}

/* Place MS_MINES mines, never on (cx,cy) or its neighbours, then fill in
 * the counts. Deterministic for a given rng state: rejection sampling over
 * a bounded board can never loop forever because MS_MINES (10) is far
 * below the 72 admissible cells. */
static inline void ms_place(ms_t *m, int cx, int cy)
{
    int placed = 0, x, y, guard = 0;
    for (y = 0; y < MS_H; y++)
        for (x = 0; x < MS_W; x++)
            m->mine[y][x] = 0;
    while (placed < MS_MINES && guard < 4096) /* bound: 4096 */
    {
        int px = (int)(ms_rand(&m->rng) % MS_W);
        int py = (int)(ms_rand(&m->rng) % MS_H);
        guard++;
        if (px >= cx - 1 && px <= cx + 1 && py >= cy - 1 && py <= cy + 1)
            continue; /* the first click and its neighbours stay safe */
        if (m->mine[py][px])
            continue;
        m->mine[py][px] = 1;
        placed++;
    }
    /* If the guard ever ended early (it cannot with 72 admissible cells),
     * fill deterministically from the top-left so the board still has the
     * promised mine count and the game stays winnable. */
    for (y = 0; y < MS_H && placed < MS_MINES; y++)
    {
        for (x = 0; x < MS_W && placed < MS_MINES; x++)
        {
            if (m->mine[y][x] || (x >= cx - 1 && x <= cx + 1 && y >= cy - 1 && y <= cy + 1))
                continue;
            m->mine[y][x] = 1;
            placed++;
        }
    }
    for (y = 0; y < MS_H; y++)
        for (x = 0; x < MS_W; x++)
            m->num[y][x] = ms_count_around(m, x, y);
    m->started = 1;
}

/* Reveal one cell; a zero-neighbour cell floods. Bounded work: every cell
 * enters the stack at most once (81 cells, 81 slots). */
static inline void ms_reveal(ms_t *m, int sx, int sy)
{
    int stack_x[MS_W * MS_H], stack_y[MS_W * MS_H];
    int sp = 0;
    if (!ms_cell_ok(sx, sy))
        return;
    if (m->flag[sy][sx] || m->open[sy][sx])
        return;
    stack_x[sp] = sx;
    stack_y[sp] = sy;
    sp++;
    while (sp > 0)
    {
        int x, y, dx, dy;
        sp--;
        x = stack_x[sp];
        y = stack_y[sp];
        if (!ms_cell_ok(x, y) || m->open[y][x] || m->flag[y][x])
            continue;
        m->open[y][x] = 1;
        m->opened++;
        if (m->num[y][x] != 0)
            continue;
        for (dy = -1; dy <= 1; dy++)
        {
            for (dx = -1; dx <= 1; dx++)
            {
                int nx = x + dx, ny = y + dy;
                if (dx == 0 && dy == 0)
                    continue;
                if (!ms_cell_ok(nx, ny) || m->open[ny][nx] || m->flag[ny][nx])
                    continue;
                if (sp + 2 <= MS_W * MS_H)
                {
                    stack_x[sp] = nx;
                    stack_y[sp] = ny;
                    sp++;
                }
            }
        }
    }
}

/* End the game as lost: show every mine (flags stay flags). */
static inline void ms_lose(ms_t *m)
{
    m->over = 1;
    m->face = MS_FACE_LOSE;
}

static inline void ms_check_win(ms_t *m)
{
    if (!m->over && m->opened >= (uint8_t)(MS_W * MS_H - MS_MINES))
    {
        m->over = 1;
        m->won = 1;
        m->face = MS_FACE_WIN;
        /* The original flags the remaining mines for you on a win. */
        {
            int x, y;
            for (y = 0; y < MS_H; y++)
                for (x = 0; x < MS_W; x++)
                    if (m->mine[y][x] && !m->flag[y][x])
                    {
                        m->flag[y][x] = 1;
                        m->flags++;
                    }
        }
    }
}

/* Left click on cell (x,y). */
static inline void ms_open(ms_t *m, int x, int y)
{
    if (!m || m->over || !ms_cell_ok(x, y))
        return;
    if (m->flag[y][x] || m->open[y][x])
        return;
    if (!m->started)
        ms_place(m, x, y);
    if (m->mine[y][x])
    {
        m->open[y][x] = 1;
        ms_lose(m);
        return;
    }
    ms_reveal(m, x, y);
    ms_check_win(m);
}

/* Right click on cell (x,y): toggle a flag. Unflagging is always allowed;
 * the last flag cannot be planted twice, and a revealed cell takes none. */
static inline void ms_flag(ms_t *m, int x, int y)
{
    if (!m || m->over || !ms_cell_ok(x, y))
        return;
    if (m->open[y][x])
        return;
    if (m->flag[y][x])
    {
        m->flag[y][x] = 0;
        m->flags--;
    }
    else
    {
        m->flag[y][x] = 1;
        m->flags++;
    }
}

#endif /* GUI_MINES_H */
