/* userspace/gui/clock.h - the taskbar clock: read the wall clock, format it.
 *
 * The taskbar's notification area ends in the time of day, the way Windows'
 * does, so the display server needs an epoch - not an uptime. The machine has
 * one: QEMU's virt board carries a Goldfish RTC at 0x101000 whose TIME_LOW/
 * TIME_HIGH pair is nanoseconds since the Unix epoch, seeded from the host's
 * clock at reset and free-running after that. kernel/dev_wire.c maps that one
 * page READ-ONLY into this thread (RTC_MMIO_UVA below), so the server can
 * read the clock but cannot reprogram the device's alarm.
 *
 * Two functions, both pure enough to host-test (tests/test_gui_clock.c):
 * clock_rtc_ns() samples the device without tearing across a 32-bit
 * rollover, and clock_format() turns a sample into the string the tray
 * paints. Nothing here allocates, blocks or writes; the read is two MMIO
 * loads, so a clock poll costs less than one glyph.
 *
 * A sample outside [2000, 2100) is not a time: an absent or wedged device, or
 * a bus that answered zeros. clock_format() refuses it and the tray paints
 * CLOCK_NO_TIME instead of inventing a date - the same rule the Linux
 * personality applies to CLOCK_REALTIME.
 */
#ifndef GUI_CLOCK_H
#define GUI_CLOCK_H

#include <stdint.h>

/* l1_t[T_GUI][15]: the RTC register page, mapped R|U (never W). */
#define RTC_MMIO_UVA 0x81E00000UL
#define RTC_REG_TIME_LOW 0x00u
#define RTC_REG_TIME_HIGH 0x04u

#define CLOCK_NS_PER_S 1000000000ULL
#define CLOCK_S_PER_DAY 86400ULL

/* Plausibility window for a wall-clock sample, in seconds since the epoch:
 * 2000-01-01 .. 2100-01-01. A machine with no RTC (or one whose page read
 * zeros) lands outside it, and the tray says so. */
#define CLOCK_EPOCH_MIN 946684800ULL
#define CLOCK_EPOCH_MAX 4102444800ULL

/* What the tray paints when there is no usable sample: same width as a real
 * time so the clock column never jumps. */
#define CLOCK_NO_TIME "--:--"

static inline uint32_t clock_rd(const volatile uint32_t *regs, uint32_t off)
{
    return regs[off / 4u];
}

/* Nanoseconds since the epoch, torn-read safe.
 *
 * Goldfish exposes the clock as two 32-bit registers, so a read that
 * straddles a low-word rollover would otherwise combine the new low with the
 * old high (off by 2^32 ns = 4.29 s). Sample high-low-high and accept the
 * pair only when both high reads agree; three failures means the clock is
 * rolling over faster than it can be read (impossible at 1 s per rollover),
 * so the last sample is returned rather than spinning. */
static inline uint64_t clock_rtc_ns(const volatile uint32_t *regs)
{
    int i;
    if (regs == 0)
        return 0;
    for (i = 0; i < 3; i++) /* bound: 3 */
    {
        uint32_t hi1 = clock_rd(regs, RTC_REG_TIME_HIGH);
        uint32_t lo = clock_rd(regs, RTC_REG_TIME_LOW);
        uint32_t hi2 = clock_rd(regs, RTC_REG_TIME_HIGH);
        if (hi1 == hi2)
            return ((uint64_t)hi1 << 32) | (uint64_t)lo;
    }
    return ((uint64_t)clock_rd(regs, RTC_REG_TIME_HIGH) << 32) | (uint64_t)clock_rd(regs, RTC_REG_TIME_LOW);
}

/* Write the tray's time string: "3:42 PM", "12:07 AM", "11:59 PM".
 *
 * Windows' taskbar shows 12-hour time with no leading zero on the hour and a
 * zero-padded minute, and that is the shape the notification area is read
 * in; a 24-hour "15:42" here would be the only place in the UI that is not
 * local-time-shaped. `out` must hold 9 bytes; returns 1 on a plausible
 * sample, 0 when the caller should paint CLOCK_NO_TIME.
 *
 * The value is UTC: the RTC page is the host's clock with no timezone, and a
 * UTC-labelled time is honest where a guessed offset is not. */
static inline int clock_format(char *out, int max, uint64_t ns)
{
    uint64_t sec;
    uint32_t sod, hh, mm;
    int n = 0, pm;

    if (out == 0 || max < 9)
        return 0;
    sec = ns / CLOCK_NS_PER_S;
    if (sec < CLOCK_EPOCH_MIN || sec > CLOCK_EPOCH_MAX)
        return 0;

    sod = (uint32_t)(sec % CLOCK_S_PER_DAY);
    hh = sod / 3600u;
    mm = (sod / 60u) % 60u;
    pm = hh >= 12u;
    hh %= 12u;
    if (hh == 0u)
        hh = 12u; /* midnight and noon are 12, never 0 */

    if (hh >= 10u)
        out[n++] = (char)('0' + hh / 10u);
    out[n++] = (char)('0' + hh % 10u);
    out[n++] = ':';
    out[n++] = (char)('0' + mm / 10u);
    out[n++] = (char)('0' + mm % 10u);
    out[n++] = ' ';
    out[n++] = pm ? 'P' : 'A';
    out[n++] = 'M';
    out[n] = '\0';
    return 1;
}

#endif /* GUI_CLOCK_H */
