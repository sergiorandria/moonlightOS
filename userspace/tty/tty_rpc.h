/*
 * tty_rpc.h - console input and application open/read/write/ioctl handlers.
 *
 * Verbatim split from tty.c; included only by that translation unit.
 * Not standalone: shares TTY state, debug helpers and log policy
 * defined in earlier unity headers.
 */
#ifndef TTY_RPC_H
#define TTY_RPC_H

/*
 * Handle input from console service.
 * Characters are processed through the line discipline; if a line becomes
 * ready, pending readers are woken immediately.
 */
static void handle_console_input(const msg_console_input_t *msg)
{
    if (msg->tty_id >= TTY_COUNT)
        return;

    tty_state_t *tty = &ttys[msg->tty_id];
    uint32_t len = ipc_payload_len(msg->len, sizeof(msg->data));

    for (uint32_t i = 0; i < len; i++)
    {
        tty_input_char(tty, msg->data[i]);
    }
}

/*
 * Handle TTY open request from application
 */
static void handle_app_open(const msg_app_open_t *msg, uint32_t sender)
{
    if (msg->tty_id >= TTY_COUNT)
    {
        msg_response_t resp = {.msg_type = MSG_ERROR, .msg_id = msg->msg_id, .status = 1};
        ipc_reply(sender, &resp, sizeof(resp));
        return;
    }

    tty_state_t *tty = &ttys[msg->tty_id];
    tty->flags |= TTY_FLAG_OPEN;
    tty->owner_tid = sender;

    dbg_puts("TTY: opened by tid=");
    dbg_putc('0' + (sender % 10));
    dbg_putc('\n');

    msg_response_t resp = {.msg_type = MSG_ACK, .msg_id = msg->msg_id, .status = 0};
    ipc_reply(sender, &resp, sizeof(resp));
}

/*
 * Handle read request from application.
 *
 * KEY CHANGE: if no line is ready, we stash the reader in pending_readers[]
 * and do NOT reply — the reply is deferred to tty_flush_pending_readers()
 * which is called from tty_process_enter() once a full line is available.
 */
static void handle_app_read(const msg_app_read_t *msg, uint32_t sender)
{
    if (msg->tty_id >= TTY_COUNT)
    {
        msg_response_t resp = {.msg_type = MSG_ERROR, .msg_id = msg->msg_id, .status = 1};
        ipc_reply(sender, &resp, sizeof(resp));
        return;
    }

    tty_state_t *tty = &ttys[msg->tty_id];

    /* The reply payload is TTY_BUF_SIZE; max_len is sender-controlled and
     * must not drive tty_read_* past resp.data (S3). */
    uint32_t max_len = ipc_payload_len(msg->max_len, TTY_BUF_SIZE);

    /* If data is already available, reply immediately */
    if (tty->flags & TTY_FLAG_CANON)
    {
        if (tty->line_ready)
        {
            msg_app_read_resp_t resp;
            resp.msg_type = MSG_ACK;
            resp.msg_id = msg->msg_id;
            resp.len = (uint32_t)tty_read_line(tty, resp.data, max_len);
            ipc_reply(sender, &resp, sizeof(resp));
            return;
        }
    }
    else
    {
        if (tty->input_count > 0)
        {
            msg_app_read_resp_t resp;
            resp.msg_type = MSG_ACK;
            resp.msg_id = msg->msg_id;
            resp.len = (uint32_t)tty_read_raw(tty, resp.data, max_len);
            ipc_reply(sender, &resp, sizeof(resp));
            return;
        }
    }

    /* No data yet — stash this reader for a deferred reply */
    if (tty->pending_count < TTY_MAX_PENDING_READERS)
    {
        tty_pending_read_t *slot = &tty->pending_readers[tty->pending_count++];
        slot->reader_tid = sender;
        slot->msg_id = msg->msg_id;
        slot->max_len = ipc_payload_len(msg->max_len, TTY_BUF_SIZE);
        if (u_log_level_get() >= U_LOG_DBG)
        {
            dbg_puts("TTY: read deferred for tid=");
            dbg_putc('0' + (sender % 10));
            dbg_putc('\n');
        }
        /* DO NOT reply here - we will reply when line is ready */
    }
    else
    {
        /* Queue full - reply with empty data so caller doesn't hang forever */
        msg_app_read_resp_t resp;
        resp.msg_type = MSG_ACK;
        resp.msg_id = msg->msg_id;
        resp.len = 0;
        ipc_reply(sender, &resp, sizeof(resp));
    }
}

/*
 * Handle write request from application.
 * Writes text via TTY line discipline to the console.
 * Note: tty_write() in ipc_helpers.h is fire-and-forget async — we do NOT reply.
 */
static void handle_app_write(const msg_app_write_t *msg, uint32_t sender)
{
    (void)sender; /* No reply for async writes */

    if (msg->tty_id >= TTY_COUNT)
    {
        return; /* silently drop invalid tty_id for async writes */
    }

    tty_state_t *tty = &ttys[msg->tty_id];

    /* Write to console via TTY → Console service */
    tty_output_string(tty, msg->data, ipc_payload_len(msg->len, sizeof(msg->data)));
}

/*
 * Handle ioctl request from application
 */
static void handle_app_ioctl(const msg_tty_ioctl_t *msg, uint32_t sender)
{
    if (msg->tty_id >= TTY_COUNT)
    {
        msg_response_t resp = {.msg_type = MSG_ERROR, .status = 1};
        ipc_reply(sender, &resp, sizeof(resp));
        return;
    }

    tty_state_t *tty = &ttys[msg->tty_id];

    switch (msg->cmd)
    {
    case TTY_IOCTL_ECHO:
        if (msg->arg)
        {
            tty->flags |= TTY_FLAG_ECHO;
        }
        else
        {
            tty->flags &= ~TTY_FLAG_ECHO;
        }
        break;

    case TTY_IOCTL_CANON:
        if (msg->arg)
        {
            tty->flags |= TTY_FLAG_CANON;
            tty->flags &= ~TTY_FLAG_RAW;
        }
        else
        {
            tty->flags &= ~TTY_FLAG_CANON;
        }
        break;

    case TTY_IOCTL_RAW:
        if (msg->arg)
        {
            tty->flags |= TTY_FLAG_RAW;
            tty->flags &= ~TTY_FLAG_CANON;
        }
        else
        {
            tty->flags &= ~TTY_FLAG_RAW;
        }
        break;

    case TTY_IOCTL_CLEAR:
        tty->input_count = 0;
        tty->input_head = 0;
        tty->input_tail = 0;
        tty->line_len = 0;
        tty->line_ready = 0;
        break;
    }

    msg_response_t resp = {.msg_type = MSG_ACK, .status = 0};
    ipc_reply(sender, &resp, sizeof(resp));
}

#endif /* TTY_RPC_H */
