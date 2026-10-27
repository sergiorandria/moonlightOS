/* tests/test_service_bounds.c - R3.8 receive-side bounds pins.
 *
 * Drives the REAL console/tty service main loops on the host with scripted
 * IPC. ipc_recv is the only trusted seam: a scripted message can claim any
 * len/max_len, exactly like a malicious peer. Every payload copy/loop must
 * clamp to the concrete struct capacity before touching data[].
 *
 * Build (verify.sh does this):
 *   gcc -Wall -Wextra -Werror -I userspace/include -I userspace/console \
 *       -I userspace/tty -I userspace/abi -o /tmp/test_service_bounds \
 *       tests/test_service_bounds.c userspace/console/console.c \
 *       userspace/tty/tty.c
 *
 * The same binary is rebuilt under ASan+UBSan: an unclamped len makes the
 * 32-byte ipc_message_t read past its stack redzone, and an unclamped read
 * max_len overflows msg_app_read_resp_t.data - both abort the test.
 */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "console.h"
#include "services/ipc_helpers.h"
#include "services/ipc_protocol.h"
#include "tty.h"

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

/* ---- scripted IPC seam ------------------------------------------------- */

static ipc_message_t inbox[16];
static int inbox_count;
static int inbox_pos;
static int reply_oob;
static int send_oob;
static jmp_buf loop_exit;

static void queue_msg(const void *m, uint32_t n)
{
    if (inbox_count >= (int)(sizeof(inbox) / sizeof(inbox[0])))
        return;
    memset(&inbox[inbox_count], 0, sizeof(inbox[0]));
    if (n > sizeof(inbox[0]))
        n = sizeof(inbox[0]);
    memcpy(&inbox[inbox_count], m, n);
    inbox_count++;
}

int ipc_recv(uint32_t my_tid, void *msg, uint32_t msg_size, uint32_t *sender)
{
    (void)my_tid;
    if (inbox_pos >= inbox_count)
        longjmp(loop_exit, 1);
    uint32_t n = msg_size < sizeof(ipc_message_t) ? msg_size : sizeof(ipc_message_t);
    memset(msg, 0, msg_size);
    memcpy(msg, &inbox[inbox_pos++], n);
    if (sender)
        *sender = 77;
    return (int)n;
}

int ipc_reply(uint32_t target_tid, const void *resp, uint32_t resp_size)
{
    (void)target_tid;
    /* Only read responses are long enough to be msg_app_read_resp_t. */
    if (resp && resp_size >= sizeof(msg_app_read_resp_t))
    {
        const msg_app_read_resp_t *r = (const msg_app_read_resp_t *)resp;
        if (r->msg_type == MSG_ACK && r->len > TTY_BUF_SIZE)
            reply_oob = 1;
    }
    return 0;
}

int ipc_send_async(uint32_t target_tid, const void *msg, uint32_t msg_size)
{
    (void)target_tid;
    if (msg && msg_size >= sizeof(msg_tty_write_t))
    {
        const msg_tty_write_t *w = (const msg_tty_write_t *)msg;
        if (w->msg_type == MSG_TTY_WRITE && w->len > TTY_BUF_SIZE)
            send_oob = 1;
    }
    return 0;
}

int moonlight_yield(void)
{
    return 0;
}

/* ---- ANSI parser ------------------------------------------------------- */

static int test_ansi_params(void)
{
    static console_state_t con;
    static char seq[12000];
    uint32_t n = 0;

    memset(&con, 0, sizeof(con));

    /* S2: 5000 parameters. An uncapped ansi_param_count makes the SGR
     * loop read far past ansi_params[8] (ASan catches the struct overrun). */
    seq[n++] = '\x1b';
    seq[n++] = '[';
    for (int i = 0; i < 5000; i++)
    {
        seq[n++] = '1';
        seq[n++] = ';';
    }
    seq[n++] = 'm';
    console_write(&con, seq, n);
    CHECK(con.ansi_state == 0); /* oversized CSI terminates */

    /* Normal SGR still works: fg 31 -> 1, bg 42 -> 2. */
    static const char sgr[] = "\x1b[31;42m";
    console_write(&con, sgr, (uint32_t)(sizeof(sgr) - 1));
    CHECK(con.fg_color == 1 && con.bg_color == 2); /* SGR fg/bg */

    /* Cursor clamp still holds. */
    static const char cup[] = "\x1b[999;999H";
    console_write(&con, cup, (uint32_t)(sizeof(cup) - 1));
    CHECK(con.cursor_x == CONSOLE_WIDTH - 1 && con.cursor_y == CONSOLE_HEIGHT - 1); /* CUP clamp */
    return 0;
}

/* ---- console receive loop --------------------------------------------- */

static int test_console_len(void)
{
    msg_tty_write_t w;
    msg_kernel_boot_log_t b;

    console_init();
    inbox_count = inbox_pos = 0;

    memset(&w, 0, sizeof(w));
    w.msg_type = MSG_TTY_WRITE;
    w.tty_id = 0;
    w.len = 64; /* > data[16] and > the 32-byte inline message */
    memset(w.data, 'A', sizeof(w.data));
    queue_msg(&w, sizeof(w));

    memset(&b, 0, sizeof(b));
    b.msg_type = MSG_KERNEL_BOOT_LOG;
    b.len = 64; /* > data[24] */
    memset(b.data, 'B', sizeof(b.data));
    queue_msg(&b, sizeof(b));

    if (setjmp(loop_exit) == 0)
        console_main();
    CHECK(inbox_pos == 2);
    return 0;
}

/* ---- TTY receive loop -------------------------------------------------- */

static int test_tty_len(void)
{
    msg_tty_ioctl_t io;
    msg_console_input_t in;
    msg_app_write_t aw;
    msg_app_read_t rd;

    tty_init();
    inbox_count = inbox_pos = 0;
    reply_oob = send_oob = 0;

    memset(&io, 0, sizeof(io));
    io.msg_type = MSG_APP_IOCTL;
    io.tty_id = 0;
    io.cmd = TTY_IOCTL_RAW;
    io.arg = 1;
    queue_msg(&io, sizeof(io));

    /* Oversized input len: 16 bytes of data, claim 64. */
    memset(&in, 0, sizeof(in));
    in.msg_type = MSG_CONSOLE_INPUT;
    in.tty_id = 0;
    in.len = 64;
    memset(in.data, 'a', sizeof(in.data));
    queue_msg(&in, sizeof(in));

    /* Fill to 64 bytes so a read with max_len=64 would overflow
     * msg_app_read_resp_t.data[16] without the clamp. */
    for (int k = 0; k < 3; k++)
    {
        memset(&in, 0, sizeof(in));
        in.msg_type = MSG_CONSOLE_INPUT;
        in.tty_id = 0;
        in.len = sizeof(in.data);
        memset(in.data, 'b' + k, sizeof(in.data));
        queue_msg(&in, sizeof(in));
    }

    memset(&aw, 0, sizeof(aw));
    aw.msg_type = MSG_APP_WRITE;
    aw.tty_id = 0;
    aw.len = 64; /* > data[16] */
    memset(aw.data, 'w', sizeof(aw.data));
    queue_msg(&aw, sizeof(aw));

    memset(&rd, 0, sizeof(rd));
    rd.msg_type = MSG_APP_READ;
    rd.msg_id = 9;
    rd.tty_id = 0;
    rd.max_len = 64; /* > data[16] in the response */
    queue_msg(&rd, sizeof(rd));

    if (setjmp(loop_exit) == 0)
        tty_main();

    CHECK(inbox_pos == 7);
    CHECK(reply_oob == 0);
    CHECK(send_oob == 0);
    return 0;
}

int main(void)
{
    CHECK(ipc_payload_len(0, 16) == 0);
    CHECK(ipc_payload_len(15, 16) == 15);
    CHECK(ipc_payload_len(16, 16) == 16);
    CHECK(ipc_payload_len(17, 16) == 16);
    CHECK(ipc_payload_len(UINT32_MAX, 24) == 24);

    if (test_ansi_params())
        return 1;
    if (test_console_len())
        return 1;
    if (test_tty_len())
        return 1;

    printf("PASS: test_service_bounds\n");
    return 0;
}
