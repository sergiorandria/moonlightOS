/* kernel/frame_copy.h - bounded byte copy into/out of a 4 KB frame.
 *
 * K12: v2_real_write/v2_real_read documented a `len <= V2_WORD_BYTES`
 * precondition but never enforced it; an overlong len walked past the
 * frame pool. Keep the guard and the copy in one host-testable helper so
 * the bound is pinned (tests/test_frame_copy.c) instead of living only in
 * a comment.
 *
 * The pointers are volatile so the target build cannot elide the copy
 * across the frame's physical alias (the Write-Through Mirror).
 */
#ifndef V2_FRAME_COPY_H
#define V2_FRAME_COPY_H

#include <stddef.h>
#include <stdint.h>

#define V2_FRAME_BYTES 4096UL

static inline void v2_frame_copy_bytes(volatile uint8_t *dst,
                                       const volatile uint8_t *src,
                                       size_t len)
{
    if (!dst || !src || len > V2_FRAME_BYTES)
        return;
    for (size_t i = 0; i < len; i++) /* bound: V2_FRAME_BYTES */
        dst[i] = src[i];
}

#endif /* V2_FRAME_COPY_H */
