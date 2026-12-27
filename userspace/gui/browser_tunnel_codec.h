/*
 * browser_tunnel_codec.h - nonce construction and big-endian helpers.
 *
 * Verbatim split from browser_tunnel.h; included only by that header.
 * Not standalone: shares transport constants, buffers and helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_BROWSER_TUNNEL_CODEC_H
#define GUI_BROWSER_TUNNEL_CODEC_H

static void br_nonce(const uint8_t salt[8], uint8_t nonce[12], uint32_t ctr)
{
    uint8_t i;
    for (i = 0; i < 8u; i++) /* bound: 8 */
        nonce[i] = salt[i];
    nonce[8] = (uint8_t)(ctr >> 24);
    nonce[9] = (uint8_t)(ctr >> 16);
    nonce[10] = (uint8_t)(ctr >> 8);
    nonce[11] = (uint8_t)ctr;
}

static uint32_t br_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void br_put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

#endif /* GUI_BROWSER_TUNNEL_CODEC_H */
