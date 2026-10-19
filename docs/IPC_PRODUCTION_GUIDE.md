# IPC Production Guide for MoonlightOS Service Developers

## Overview

This guide provides production-ready patterns and best practices for using the MoonlightOS V2 IPC subsystem. The IPC system is designed for microkernel services with the following characteristics:

- **32-byte inline messages**: All messages fit in 4 words (32 bytes) for kernel efficiency
- **Per-thread endpoints**: Each thread owns one endpoint (EP i owned by thread i)
- **Blocking rendezvous**: SEND blocks when queue full, RECV blocks when queue empty
- **Direct delivery optimization**: Messages delivered directly when receiver is waiting
- **Flow control**: Backpressure notifications at 50% queue capacity
- **Qube security**: Cross-qube communication requires QX (qube cross) capability

## Architecture

### Service Endpoint Layout

```
Thread 0: Kernel (EP 0) - parked
Thread 1: Shell/moonsh (EP 1)
Thread 2: mem_server (EP 2)
Thread 3: Console (EP 3)
Thread 4: TTY (EP 4)
Thread 5: Firewall (EP 5)
Thread 6: Network (EP 6)
Thread 7: Scratch (EP 7)
Thread 8: Vault (EP 8)
Thread 9: Cryptblk (EP 9)
Thread 10: GUI (EP 10)
```

### Message Flow

```
Service A (EP a) --SEND--> Service B (EP b) --RECV-->
Service B --SEND--> Service A (EP a) --RECV-->
```

## IPC Patterns

### Pattern 1: Synchronous Request-Response

Use when you need a response before proceeding.

```c
#include "services/ipc_helpers.h"
#include "services/ipc_protocol.h"

/* Send request and wait for response */
msg_app_read_t req = {
    .msg_type = MSG_APP_READ,
    .msg_id = next_msg_id++,  /* Unique ID for matching */
    .tty_id = 0,
    .max_len = 16
};

msg_app_read_resp_t resp;
int ret = ipc_send_sync(my_tid, SERVICE_TTY, &req, sizeof(req),
                        &resp, sizeof(resp));

if (ret < 0) {
    /* Handle error */
    return -1;
}

/* Process response */
for (uint32_t i = 0; i < resp.len; i++) {
    buf[i] = resp.data[i];
}
```

**Best Practices:**
- Always check return codes
- Use `msg_id` for request-response matching
- Set reasonable timeouts for long-running operations
- Handle truncation (check `ovf` flag in response)

### Pattern 2: Asynchronous Fire-and-Forget

Use for logging, metrics, notifications where no response needed.

```c
/* Send without waiting for response */
msg_console_putc_t msg = {
    .msg_type = MSG_CONSOLE_PUTC,
    .x = x,
    .y = y,
    .ch = c,
    .fg_color = fg,
    .bg_color = bg
};

int ret = ipc_send_async(SERVICE_GUI, &msg, sizeof(msg));
if (ret < 0) {
    /* Log error but don't block */
    log_error("Failed to send to GUI");
}
```

**Best Practices:**
- Don't expect responses
- Handle errors gracefully (log and continue)
- Use for high-frequency events (keyboard, mouse)
- Consider flow control: queue may fill

### Pattern 3: Event Loop with WAIT

Use for services that need to respond to multiple event types.

```c
while (1) {
    /* Wait for any notification (IPC, IRQ, timer) */
    uint64_t bits = moonlight_wait();

    /* Check for IPC messages */
    if (bits & (1UL << 4)) {  /* IPC_MSG_BIT */
        /* Process pending messages */
        while (1) {
            uint32_t sender;
            moonlight_msg_t msg;
            int ret = moonlight_recv(my_tid, &msg);
            if (ret < 0) break;  /* No more messages */

            /* Handle message based on type */
            handle_message(&msg, sender);
        }
    }

    /* Check for IRQ notifications */
    if (bits & NET_IRQ_BIT) {
        handle_net_irq();
    }

    /* Check for timer */
    if (bits & TIMER_BIT) {
        handle_timer();
    }
}
```

**Best Practices:**
- Always check all notification bits
- Process all queued messages before re-waiting
- Keep message handlers fast (don't block)
- Use NOTIFY for one-shot signals

### Pattern 4: Chunked Large Transfers

For data larger than 32 bytes, chunk into multiple messages.

```c
/* Send large string in chunks */
#define CHUNK_SIZE 16  /* TTY_BUF_SIZE */
const char *data = "This is a long message...";
uint32_t len = strlen(data);
uint32_t sent = 0;

while (sent < len) {
    msg_app_write_t msg = {
        .msg_type = MSG_APP_WRITE,
        .tty_id = 0,
        .len = 0
    };

    /* Fill chunk */
    while (msg.len < CHUNK_SIZE && sent < len) {
        msg.data[msg.len++] = data[sent++];
    }

    int ret = ipc_send_async(SERVICE_TTY, &msg, sizeof(msg));
    if (ret < 0) {
        /* Handle backpressure */
        moonlight_yield();  /* Give receiver time */
        continue;
    }
}
```

**Best Practices:**
- Use fixed chunk size (TTY_BUF_SIZE = 16)
- Add flow control checks between chunks
- Use `moonlight_yield()` on backpressure
- Consider message ordering guarantees

## Error Handling

### Common Errors

**V2_ERR_INVALID (-1)**
- Invalid endpoint number
- Invalid address range
- Cross-qube permission denied

**V2_ERR_OVERFLOW (-2)**
- Queue full (send)
- Waiter queue full (recv)

**Truncation (ovf flag)**
- Receiver buffer too small
- Check `a3` register after RECV

### Error Handling Pattern

```c
int ret = ipc_send_sync(my_tid, target_tid, &msg, sizeof(msg),
                        &resp, sizeof(resp));

switch (ret) {
    case 0:
        /* Success */
        break;
    case V2_ERR_INVALID:
        log_error("Invalid endpoint or address");
        return -EINVAL;
    case V2_ERR_OVERFLOW:
        log_error("Queue full - backpressure");
        moonlight_yield();
        /* Retry after delay */
        return -EAGAIN;
    default:
        log_error("Unknown IPC error: %d", ret);
        return -EIO;
}
```

## Flow Control

### Backpressure Detection

```c
/* Check flow control status */
uint32_t fc = ipc_check_flow_control(my_tid);
if (fc & (1UL << 0)) {
    /* Flow control triggered - slow down sends */
    moonlight_yield();
}
```

### Proactive Backpressure

```c
/* Check queue depth before sending */
if (queue_depth(target_ep) > V2_FLOW_CONTROL_THRESHOLD) {
    /* Wait for queue to drain */
    moonlight_yield();
    continue;
}
```

## Performance Optimization

### Direct Delivery Optimization

The kernel optimizes for direct delivery when a receiver is waiting:

```c
/* Good: Receiver calls RECV before sender SENDs */
/* Thread A (receiver) */
while (1) {
    moonlight_recv(my_tid, &msg);  /* Blocks waiting */
    handle_message(&msg);
}

/* Thread B (sender) */
while (1) {
    prepare_message(&msg);
    moonlight_send(target_tid, &msg);  /* Direct delivery */
}
```

**Performance Impact:**
- Direct delivery: ~1-2 µs
- Queued delivery: ~5-10 µs
- Always prefer direct delivery when possible

### Batch Processing

```c
/* Process multiple messages per wakeup */
while (1) {
    moonlight_wait();  /* Wait for notification */

    /* Drain all queued messages */
    int processed = 0;
    while (processed < MAX_BATCH) {
        uint32_t sender;
        moonlight_msg_t msg;
        int ret = moonlight_recv(my_tid, &msg);
        if (ret < 0) break;

        handle_message(&msg, sender);
        processed++;
    }
}
```

## Monitoring

### Enabling Monitoring

Compile with `IPC_MONITOR_ENABLED=1` in kernel configuration.

### Reading Statistics

```c
/* From monitoring service */
extern const ipc_global_stats_t *ipc_monitor_get_global_stats(void);
extern const ipc_ep_stats_t *ipc_monitor_get_ep_stats(int ep);

/* Get global stats */
const ipc_global_stats_t *global = ipc_monitor_get_global_stats();
printf("Total syscalls: %lu\n", global->total_syscalls);
printf("Direct deliveries: %lu\n", global->direct_deliveries);

/* Get per-endpoint stats */
const ipc_ep_stats_t *ep_stats = ipc_monitor_get_ep_stats(SERVICE_TTY);
printf("Messages sent: %lu\n", ep_stats->messages_sent);
printf("Max queue depth: %u\n", ep_stats->max_depth);
```

### Key Metrics to Monitor

- **Queue depth**: Should stay below 50% capacity
- **Message rate**: Unexpected spikes indicate issues
- **Error rate**: Should be near zero
- **Direct delivery ratio**: Higher is better
- **Latency percentiles**: Track p50, p95, p99

## Security Considerations

### Qube Isolation

```c
/* Cross-qube communication requires QX capability */
if (!qube_has_qx(my_tid)) {
    /* Cannot send to other qubes */
    return -EPERM;
}
```

### Input Validation

```c
/* Always validate message fields */
if (msg.tty_id >= MAX_TTYS) {
    return -EINVAL;
}

if (msg.len > TTY_BUF_SIZE) {
    return -EMSGSIZE;
}
```

### Sender Verification

```c
/* Kernel stamps sender TID in all messages */
uint32_t sender = msg.sender_tcb;
if (sender != expected_sender) {
    log_security("Unexpected sender: %u", sender);
    return -EACCES;
}
```

## Debugging

### Enable Runtime Logging

Set `boot_log_enabled = 1` in kernel during development.

### Common Issues

**Deadlock**
- Check for circular wait patterns
- Ensure all services eventually RECV
- Use timeouts for long operations

**Message Loss**
- Check queue overflow logs
- Verify flow control handling
- Review chunked transfer logic

**Performance Degradation**
- Check queue depth metrics
- Verify direct delivery ratio
- Profile message handlers

## Testing

### Unit Tests

Run kernel unit tests:
```bash
make test_v2ipc
./tests/test_v2ipc
```

### Integration Tests

Run end-to-end tests:
```bash
make test_ipc_integration
./tests/test_ipc_integration
```

### Performance Benchmarks

Run performance tests:
```bash
make bench_ipc_production
./tests/bench_ipc_production
```

## Migration from V1

### Key Changes

1. **No combined CALL**: Use SEND + RECV pattern
2. **Per-thread endpoints**: EP i owned by thread i
3. **32-byte limit**: All messages must fit in 4 words
4. **No shared memory**: Use chunking for large transfers
5. **Qube security**: Cross-qube requires QX capability

### Migration Example

**V1:**
```c
moonlight_call(ep, &msg);  /* Atomic call/reply */
```

**V2:**
```c
ipc_send_sync(my_tid, ep, &msg, sizeof(msg),
              &resp, sizeof(resp));  /* Explicit send/recv */
```

## Best Practices Summary

1. **Always check return codes** - Never ignore errors
2. **Use msg_id for request-response** - Enables proper matching
3. **Prefer direct delivery** - RECV before SEND when possible
4. **Handle backpressure** - Check flow control, yield when needed
5. **Validate all inputs** - Never trust message fields
6. **Chunk large transfers** - Keep messages under 32 bytes
7. **Monitor key metrics** - Queue depth, error rate, latency
8. **Use WAIT for event loops** - Efficient multi-source polling
9. **Keep handlers fast** - Don't block in message handlers
10. **Test extensively** - Unit, integration, and performance tests

## Support

For questions or issues:
- Check test cases in `tests/test_ipc_integration.c`
- Review protocol definitions in `userspace/include/services/ipc_protocol.h`
- Consult kernel implementation in `kernel/syscall_ipc.c`
- Monitor system via `ipc_monitor_print_summary()`
