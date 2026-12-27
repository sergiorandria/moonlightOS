/*
 * browser_tunnel_error.h - transport failure page text.
 *
 * Verbatim split from browser_tunnel.h; included only by that header.
 * Not standalone: shares transport constants, buffers and helpers
 * defined in earlier unity headers.
 */
#ifndef GUI_BROWSER_TUNNEL_ERROR_H
#define GUI_BROWSER_TUNNEL_ERROR_H

/* What the failure page says. One sentence per reason: br_wrap breaks it at
 * spaces, and the status strip carries the short label (br_err_reason). */
static const char *br_fail_body(int stage, uint16_t rc)
{
    if (stage == 2)
    {
        if (rc == 4u)
            return "Connection refused: nothing is listening on the host at "
                   "127.0.0.1:8088. Start the proxy with python3 "
                   "tools/moon_proxy.py, then press Enter to retry.";
        if (rc == 3u)
            return "Connect timeout: 10.0.2.2:8088 did not answer within 6 s. "
                   "Check that the boot log printed NET: dhcp and NET: link up, "
                   "then press Enter to retry.";
        if (rc == 1u)
            return "No route: the guest could not resolve the next hop to "
                   "10.0.2.2. Check the boot log for NET: up and NET: link up, "
                   "then press Enter to retry.";
        if (rc == 2u)
            return "The network device refused the SYN. Check the boot log for "
                   "NET: tx ok, then press Enter to retry.";
    }
    return "The browser could not reach the host proxy. Start "
           "tools/moon_proxy.py on the host, then press Home or "
           "Enter to retry. The guest has no TLS stack: the proxy "
           "fetches the page and encrypts the answer.";
}

#endif /* GUI_BROWSER_TUNNEL_ERROR_H */
