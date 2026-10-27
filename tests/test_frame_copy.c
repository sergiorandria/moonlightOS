/* tests/test_frame_copy.c - K12: frame copies are bounded to 4 KB.
 *
 * v2_real_write/v2_real_read are called with a frame index and a length;
 * the length is model-checked upstream today, but the helper must still
 * refuse a span larger than one frame. The destination here is one byte
 * larger than a frame so an unguarded copy is visible without relying on
 * the sanitizer (the ASan run in verify.sh also covers it).
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../kernel/frame_copy.h"

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

int main(void)
{
    uint8_t dst[V2_FRAME_BYTES + 1];
    uint8_t src[V2_FRAME_BYTES + 1];

    memset(dst, 0, sizeof(dst));
    memset(src, 0xA5, sizeof(src));
    src[0] = 0x5A;
    src[V2_FRAME_BYTES - 1] = 0xC3;
    src[V2_FRAME_BYTES] = 0xFF;

    /* One byte over a frame: refused wholesale, including the last byte. */
    v2_frame_copy_bytes(dst, src, V2_FRAME_BYTES + 1);
    CHECK(dst[0] == 0);
    CHECK(dst[V2_FRAME_BYTES - 1] == 0);
    CHECK(dst[V2_FRAME_BYTES] == 0);

    /* Exactly one frame is the largest accepted span. */
    v2_frame_copy_bytes(dst, src, V2_FRAME_BYTES);
    CHECK(dst[0] == 0x5A);
    CHECK(dst[V2_FRAME_BYTES - 1] == 0xC3);
    CHECK(dst[V2_FRAME_BYTES] == 0); /* sentinel untouched */

    /* Zero length and null operands are fail-closed no-ops. */
    v2_frame_copy_bytes(dst, src, 0);
    CHECK(dst[0] == 0x5A);
    v2_frame_copy_bytes(0, src, 1);
    v2_frame_copy_bytes(dst, 0, 1);

    printf("PASS: test_frame_copy\n");
    return 0;
}
