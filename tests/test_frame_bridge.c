/* test_frame_bridge.c - differential bridge: kernel/frames.h (pure
 * model) vs kernel/vm_frames.c (the allocator the kernel runs).
 *
 * Both are first-fit from frame 1 over the same initial state, so for
 * any identical alloc/free history they must return identical frame
 * ids and hold identical allocation state (modulo bitmap polarity:
 * model used=1 handed-out, impl bitmap=1 free). Any drift between
 * the model the host tests exercise and the allocator the kernel
 * runs fails here. Built with ASan/UBSan by tools/verify.sh S1h.
 *
 * vm_frames.c is compiled in directly (like test_elf.c does elf.c):
 * frame_zero (MMIO wipe) is stubbed out below — the wipe is not part
 * of the allocation decision being bridged.
 */
#define V2_FRAME_ZERO_IMPL 1
#include <stdio.h>
#include <string.h>

void frame_zero(int f)
{
    (void)f;
}
void kputs(const char *s)
{
    (void)s;
}
void kputdec(unsigned long v)
{
    (void)v;
}

#include "../kernel/vm_frames.c"
#include "../kernel/frames.h"

static int failures;

#define CHECK(cond, why)                                                                           \
    do                                                                                             \
    {                                                                                              \
        if (!(cond))                                                                               \
        {                                                                                          \
            printf("FAIL: %s (line %d)\n", why, __LINE__);                                         \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static v2_frames_t model;

static void check_states_equal(const char *why)
{
    int i;
    for (i = 0; i < V2_FRAMES_MAX; i++)
    {
        int impl_used = frame_bitmap[i] == 0;
        if ((int)model.used[i] != impl_used)
        {
            printf("FAIL: state divergence at frame %d (%s): model used=%d impl free=%d\n", i, why,
                   model.used[i], frame_bitmap[i]);
            failures++;
            return;
        }
    }
}

static unsigned long lcg_state = 0x9e3779b97f4a7c15UL;

static unsigned long lcg(void)
{
    lcg_state = lcg_state * 6364136223846793005UL + 1442695040888963407UL;
    return lcg_state >> 33;
}

int main(void)
{
    int i, iter;

    v2_frames_init(&model);
    frame_pool_init();
    check_states_equal("init");

    /* Random alloc/free history, exact identity required. */
    for (iter = 0; iter < 20000 && failures == 0; iter++)
    {
        if ((lcg() % 100u) < 55u)
        {
            unsigned long owner = lcg() % V2_CAP_THREADS;
            int m = v2_frames_alloc(&model, owner);
            int f = frame_alloc();
            int m_norm = (m == V2_ERR_OVERFLOW) ? -1 : m;
            if (f != m_norm)
            {
                printf("FAIL: alloc iter=%d model=%d impl=%d\n", iter, m, f);
                failures++;
                break;
            }
        }
        else
        {
            /* Free ids span invalid range too: model must refuse with
             * no state change; impl must ignore with no state change. */
            int f = (int)(lcg() % (unsigned long)(V2_FRAMES_MAX + 4)) - 2;
            (void)v2_frames_release(&model, (unsigned long)f);
            frame_free(f);
        }
        if ((iter & 63) == 0)
            check_states_equal("random history");
        if (failures)
            break;
    }
    check_states_equal("after random history");

    /* Exhaustion: identical usable count, then reallocation identity. */
    {
        int m, f, n = 0;
        for (;;)
        {
            m = v2_frames_alloc(&model, 0);
            f = frame_alloc();
            if (m == V2_ERR_OVERFLOW || f < 0)
            {
                CHECK(m == V2_ERR_OVERFLOW && f < 0, "both exhaust together");
                break;
            }
            CHECK(m == f, "exhaustion identity");
            n++;
            if (n > V2_FRAMES_MAX)
            {
                CHECK(0, "exhaustion runaway");
                break;
            }
        }
        check_states_equal("exhausted");
        for (i = 1; i < V2_FRAMES_MAX; i += 2)
        {
            (void)v2_frames_release(&model, (unsigned long)i);
            frame_free(i);
        }
        check_states_equal("odd freed");
        for (i = 1; i < V2_FRAMES_MAX; i += 2)
        {
            int mf = v2_frames_alloc(&model, 0);
            int ff = frame_alloc();
            CHECK(mf == i && ff == i, "first-fit refills odd frames in order");
        }
        check_states_equal("refilled");
    }

    /* Frame 0 reserved in both, double-free is a no-op in both. */
    CHECK(v2_frames_alloc(&model, 0) == V2_ERR_OVERFLOW, "model stays exhausted");
    frame_free(0);
    CHECK(frame_bitmap[0] == 0, "impl frame 0 never freed");
    check_states_equal("final");

    if (failures == 0)
        printf("PASS: test_frame_bridge\n");
    return failures != 0;
}
