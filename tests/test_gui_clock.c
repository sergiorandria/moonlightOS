/* tests/test_gui_clock.c - the taskbar tray clock (userspace/gui/clock.h).
 *
 * Host test: clock.h is pure arithmetic over a MMIO page, so every case here
 * runs on the build machine. What is pinned:
 *   1. The shape Windows' notification area is read in: 12-hour, no leading
 *      zero on the hour, zero-padded minute, "AM"/"PM", midnight and noon
 *      both spelled 12.
 *   2. The plausibility gate: a sample outside [2000, 2100) is not a time, and
 *      the tray paints CLOCK_NO_TIME instead of inventing one (an absent RTC
 *      page reads zeros - exactly the 1970 case below).
 *   3. clock_rtc_ns composes the two Goldfish registers as one 64-bit
 *      nanosecond count and refuses a NULL page.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "clock.h"

static int fails;

#define CHECK(c)                                                               \
    do                                                                         \
    {                                                                          \
        if (!(c))                                                              \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                \
            fails++;                                                           \
        }                                                                      \
    } while (0)

/* Seconds since the epoch for a UTC calendar time (Howard Hinnant's
 * days_from_civil, so the test does not import a libc timezone). */
static uint64_t epoch_of(int y, unsigned m, unsigned d, unsigned hh, unsigned mm)
{
    int64_t era, yoe, doy, doe;
    int64_t yy = y - (m <= 2u ? 1 : 0);
    era = (yy >= 0 ? yy : yy - 399) / 400;
    yoe = yy - era * 400;                              /* [0, 399] */
    doy = (153 * (int64_t)(m > 2u ? m - 3u : m + 9u) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (uint64_t)((era * 146097 + doe - 719468) * 86400 + hh * 3600 + mm * 60);
}

/* Format the instant and compare against the expected string. */
static void expect_time(int y, unsigned mo, unsigned d, unsigned hh, unsigned mm,
                        const char *want)
{
    char buf[9];
    uint64_t ns = epoch_of(y, mo, d, hh, mm) * CLOCK_NS_PER_S;
    int ok = clock_format(buf, (int)sizeof(buf), ns);
    if (!ok || strcmp(buf, want) != 0)
    {
        printf("FAIL %04d-%02u-%02u %02u:%02u -> \"%s\" (ok=%d), want \"%s\"\n", y, mo, d, hh,
               mm, ok ? buf : "<refused>", ok, want);
        fails++;
    }
}

int main(void)
{
    char buf[9];

    /* ---- the shape the tray paints ---- */
    expect_time(2026, 11, 12, 15, 42, "3:42 PM");
    expect_time(2026, 11, 12, 3, 5, "3:05 AM"); /* minute zero-padded */
    expect_time(2026, 11, 12, 0, 0, "12:00 AM"); /* midnight is 12 AM */
    expect_time(2026, 11, 12, 12, 0, "12:00 PM"); /* noon is 12 PM */
    expect_time(2026, 11, 12, 23, 59, "11:59 PM"); /* last minute of the day */
    expect_time(2026, 11, 12, 9, 0, "9:00 AM");  /* no leading zero on the hour */
    expect_time(2100, 1, 1, 0, 0, "12:00 AM");   /* upper boundary is accepted */

    /* ---- the gate: an unusable sample is refused, not guessed ---- */
    CHECK(clock_format(buf, (int)sizeof(buf), 0) == 0); /* zeros: no RTC page */
    CHECK(clock_format(buf, (int)sizeof(buf), (CLOCK_EPOCH_MIN - 1) * CLOCK_NS_PER_S) == 0);
    CHECK(clock_format(buf, (int)sizeof(buf), (CLOCK_EPOCH_MAX + 1) * CLOCK_NS_PER_S) == 0);
    CHECK(clock_format(buf, (int)sizeof(buf), UINT64_MAX) == 0);
    /* 2000-01-01T00:00:00Z is the first usable second. */
    CHECK(clock_format(buf, (int)sizeof(buf), CLOCK_EPOCH_MIN * CLOCK_NS_PER_S) == 1);
    /* Small buffer / NULL out: fail closed instead of overrunning. */
    CHECK(clock_format(buf, 8, CLOCK_EPOCH_MIN * CLOCK_NS_PER_S) == 0);
    CHECK(clock_format(NULL, (int)sizeof(buf), CLOCK_EPOCH_MIN * CLOCK_NS_PER_S) == 0);

    /* CLOCK_NO_TIME is exactly the width the clock column expects, so a
     * refused sample cannot shift the tray. */
    CHECK(strlen(CLOCK_NO_TIME) == 5);
    CHECK(sizeof(CLOCK_NO_TIME) == 6);

    /* ---- device read ---- */
    {
        /* No page mapped: 0, never a dereference. */
        CHECK(clock_rtc_ns(NULL) == 0);
    }
    {
        /* TIME_LOW/TIME_HIGH compose as one count (register offsets are
         * bytes in clock.h, words on the bus). */
        static volatile uint32_t regs[4];
        regs[RTC_REG_TIME_LOW / 4] = 0x89ABCDEFu;
        regs[RTC_REG_TIME_HIGH / 4] = 0x00000002u;
        CHECK(clock_rtc_ns(regs) == (((uint64_t)2 << 32) | 0x89ABCDEFu));
        /* A high word that changes between the two samples would have torn
         * the pair; a stable device returns it exactly. */
        regs[RTC_REG_TIME_HIGH / 4] = 0;
        regs[RTC_REG_TIME_LOW / 4] = 1000000000u; /* 1 s */
        CHECK(clock_rtc_ns(regs) == CLOCK_NS_PER_S);
    }

    if (fails)
    {
        printf("test_gui_clock: %d failure(s)\n", fails);
        return 1;
    }
    printf("test_gui_clock: ok\n");
    return 0;
}
