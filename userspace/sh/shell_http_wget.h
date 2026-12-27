/*
 * shell_http_wget.h - wget command implementation.
 *
 * Verbatim split from shell_http.h; included only by shell_http.h in
 * the shell single-TU build. Not standalone: shares client state and
 * shell engine helpers defined before the include site.
 */
#ifndef SHELL_HTTP_WGET_H
#define SHELL_HTTP_WGET_H

/* `wget [-o <file>] <a.b.c.d> [port] [path]`: one HTTP/1.0 GET. Without -o the
 * response is printed as it arrives; with -o the BODY (headers stripped) is
 * appended into the VFS file, which `sync` seals to the disk and boot restores.
 * The port defaults to 80 and the path to "/". */
static SH_NOINLINE int cmd_wget(int argc, char **argv)
{
    uint32_t ip = 0;
    unsigned long port = 80;
    const char *path = "/";
    const char *out_path = 0;
    char out_res[VFS_PATH_MAX];
    int out_idx = -1;
    int argi = 1;
    uint64_t rtag = 0, w1 = 0, sid = 0;
    unsigned long reqlen = 0;
    unsigned long total = 0;
    int polls;

    if (argc > 1 && argv[1][0] == '-' && argv[1][1] != '\0')
    {
        if (vfs_strcmp(argv[1], "-o") == 0 && argc > 2)
        {
            out_path = argv[2];
            argi = 3;
        }
        else
        {
            sh_puts("wget: usage: wget [-o <file>] <a.b.c.d> [port] [path]\n");
            return 2;
        }
    }
    if (argc <= argi)
    {
        sh_puts("wget: usage: wget [-o <file>] <a.b.c.d> [port] [path]\n");
        return 2;
    }
    if (sh_net_parse_ip(argv[argi], &ip) != 0)
    {
        sh_puts("wget: bad address: ");
        sh_puts(argv[argi]);
        sh_putc('\n');
        return 2;
    }
    if (argc > argi + 1)
    {
        unsigned long p = 0;
        int digits = 0;
        const char *s = argv[argi + 1];
        while (*s >= '0' && *s <= '9') /* bound: short arg string */
        {
            p = p * 10UL + (unsigned long)(*s - '0');
            if (p > 65535UL)
            {
                sh_puts("wget: bad port\n");
                return 2;
            }
            s++;
            digits++;
        }
        if (!digits || *s != '\0' || p == 0)
        {
            sh_puts("wget: bad port\n");
            return 2;
        }
        port = p;
    }
    if (argc > argi + 2)
        path = argv[argi + 2];

    /* 0. `-o <file>`: create/truncate the destination before any bytes move,
     * so an unwritable path fails before the connection is opened. */
    if (out_path)
    {
        vfs_resolve_path(sh_cwd, out_path, out_res, sizeof(out_res));
        out_idx = vfs_find(out_res);
        if (out_idx < 0)
            out_idx = vfs_create_node(out_res, 0);
        if (out_idx < 0 || vfs_nodes[out_idx].is_dir)
        {
            sh_file_error("wget", out_path, "Cannot create file");
            return 1;
        }
        (void)vfs_write_file(out_idx, "", 0, 0); /* truncate an existing file */
        sh_http_skip_hdr = 1;
        sh_http_hdr_win = 0;
    }

    /* 1. Bind a local TCP socket (the bound port is the demux key). */
    rtag = 0;
    if (sh_http_call(SH_HTTP_S_OPEN, (uint64_t)SH_HTTP_KIND_TCP, 49153, 0, &rtag, &sid) != 0 ||
        rtag != (uint64_t)SH_HTTP_S_OK)
    {
        sh_puts("wget: net service unavailable (rc=");
        sh_print_ulong((unsigned long)(unsigned int)sh_http_rc);
        sh_puts(")\n");
        return 1;
    }

    /* 2. Active open: S_OK means the handshake completed in the server
     * ([S_CONNECT, sock, ip, port]). */
    rtag = 0;
    w1 = 0;
    if (sh_http_call(SH_HTTP_S_CONNECT, sid, (uint64_t)ip, (uint64_t)port, &rtag, &w1) != 0 ||
        rtag != (uint64_t)SH_HTTP_S_OK)
    {
        unsigned long code = (unsigned long)w1;
        sh_puts("wget: ");
        sh_net_put_ip(ip);
        sh_putc(':');
        sh_print_ulong(port);
        sh_puts(": connect failed (");
        if (code == 1)
            sh_puts("no route");
        else if (code == 2)
            sh_puts("send failed");
        else if (code == 3)
            sh_puts("timeout");
        else if (code == 4)
            sh_puts("connection refused");
        else
        {
            sh_puts("rc=");
            sh_print_ulong(code);
        }
        sh_puts(")\n");
        (void)sh_http_call(SH_HTTP_S_ABORT, sid, 0, 0, &rtag, &w1);
        return 1;
    }

    /* 3. Build the request in the static buffer (no stack pressure). */
    {
        const char *pre = "GET ";
        const char *mid = " HTTP/1.0\r\nHost: ";
        const char *host = argv[argi];
        const char *end = "\r\nUser-Agent: moonsh/0.3\r\nConnection: close\r\n\r\n";
        unsigned long k;
        for (k = 0; pre[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)pre[k];
        for (k = 0; path[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)path[k];
        for (k = 0; mid[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)mid[k];
        for (k = 0; host[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)host[k];
        for (k = 0; end[k] && reqlen < (unsigned long)SH_HTTP_MAX_REQ - 1; k++)
            sh_http_req[reqlen++] = (uint8_t)end[k];
    }
    /* The payload announcement is only honored from the sender that just did
     * the routing phase (single-flight pend_* in the server), so S_SEND must
     * come first: [S_SEND, sock, ip, port] -> [S_OK]. */
    rtag = 0;
    w1 = 0;
    if (sh_http_call(SH_HTTP_S_SEND, sid, (uint64_t)ip, (uint64_t)port, &rtag, &w1) != 0 ||
        rtag != (uint64_t)SH_HTTP_S_OK)
    {
        sh_puts("wget: send phase refused (rc=");
        sh_print_ulong((unsigned long)(unsigned int)(rtag == (uint64_t)SH_HTTP_S_ERR ? w1 : sh_http_rc));
        sh_puts(")\n");
        (void)sh_http_call(SH_HTTP_S_ABORT, sid, 0, 0, &rtag, &w1);
        return 1;
    }
    if (sh_http_put(sh_http_req, reqlen, &rtag, &w1) != 0)
    {
        sh_puts("wget: send failed (rc=");
        sh_print_ulong((unsigned long)(unsigned int)sh_http_rc);
        sh_puts(")\n");
        (void)sh_http_call(SH_HTTP_S_ABORT, sid, 0, 0, &rtag, &w1);
        return 1;
    }

    /* 4. Receive until the peer closes (S_EMPTY twice in a row) or we hit the
     * print budget. Each S_DATA is one segment; the body is echoed verbatim so
     * a terminal can show the real response. */
    for (polls = 0; polls < SH_HTTP_POLLS; polls++) /* bound: SH_HTTP_POLLS */
    {
        long got;
        rtag = 0;
        if (sh_http_call(SH_HTTP_S_TRYRECV, sid, 0, 0, &rtag, &w1) != 0)
            break;
        if (rtag == (uint64_t)SH_HTTP_S_EMPTY)
        {
            /* A FIN may arrive after the last data segment; give the stack a
             * few yields to retire the connection, then stop. */
            if (total > 0)
                break;
            (void)moonlight_yield();
            continue;
        }
        if (rtag != (uint64_t)SH_HTTP_S_DATA)
            break;
        got = sh_http_drain((unsigned long)w1, (unsigned long)sh_http_reply2, out_idx);
        if (got <= 0)
            break;
        total += (unsigned long)got;
        if (total >= (unsigned long)SH_HTTP_MAX_BODY)
            break;
    }
    (void)sh_http_call(SH_HTTP_S_ABORT, sid, 0, 0, &rtag, &w1);
    if (total == 0)
    {
        sh_puts("wget: no response\n");
        return 1;
    }
    if (out_idx >= 0)
    {
        /* vfs_write_file caps a node at VFS_FILE_MAX-1 bytes; say so instead
         * of pretending a long download was stored whole. */
        unsigned long stored = (unsigned long)vfs_nodes[out_idx].size;
        sh_puts("wget: saved ");
        sh_print_ulong(stored);
        sh_puts(" bytes to ");
        sh_puts(out_path);
        if (stored >= (unsigned long)VFS_FILE_MAX - 1UL)
            sh_puts(" (truncated: VFS file limit)");
        sh_putc('\n');
        return 0;
    }
    sh_putc('\n');
    return 0;
}

#endif /* SHELL_HTTP_WGET_H */
