# Large Message Support Design Document

## Overview

The current V2 IPC subsystem uses 32-byte inline messages (4 words) for efficiency. This document designs an extension to support larger messages using shared memory DMA while maintaining the inline path for small messages.

## Requirements

- Support messages up to 4KB (one page)
- Maintain 32-byte inline path for common small messages
- Zero-copy where possible
- Minimal performance impact on existing code
- Compatible with existing endpoint model
- Security: enforce memory bounds and permissions

## Architecture

### Dual-Path Design

```
Small Messages (< 32 bytes):
  Inline Path (existing)
  ┌─────────┐         ┌─────────┐
  │ Sender  │──SEND──>│ Receiver│
  └─────────┘         └─────────┘
  Message data in kernel words array

Large Messages (>= 32 bytes):
  Shared Memory Path (new)
  ┌─────────┐         ┌─────────┐
  │ Sender  │──SEND──>│ Receiver│
  └─────────┘         └─────────┘
       │                   │
       v                   v
  ┌─────────────────────────────┐
  │ Shared Memory Region       │
  │ (DMA-capable, mapped)      │
  └─────────────────────────────┘
  SEND carries: frame cap, offset, length
  RECV copies from shared memory
```

### Message Layout

#### Inline Message (existing)
```
words[0..3]: Message data (max 32 bytes)
```

#### Large Message (new)
```
words[0]: MSG_LARGE_MESSAGE flag (bit 63)
words[1]: Frame capability (shared memory frame)
words[2]: Offset in frame (bytes)
words[3]: Length (bytes)
```

### Shared Memory Pool

```
Region: 0x81000000 - 0x82000000 (16MB)
Purpose: IPC shared memory buffers
Management: Frame pool (kernel/frames.h)
Security: Per-qube isolation via PMP + caps
```

## Protocol Extensions

### New Message Types

```c
/* ipc_protocol.h additions */
#define MSG_LARGE_MESSAGE_FLAG (1ULL << 63)  /* Bit 63 indicates large message */

#define MSG_LARGE_TRANSFER 0x5000  /* Large message transfer */
#define MSG_LARGE_ACK     0x5001  /* Acknowledge receipt */

typedef struct {
    uint32_t msg_type;      /* MSG_LARGE_TRANSFER */
    uint32_t msg_id;        /* Sequence number */
    uint32_t frame_cap;     /* Frame capability for shared memory */
    uint32_t offset;        /* Offset in frame */
    uint32_t length;        /* Data length */
    uint32_t checksum;      /* Data integrity */
} msg_large_transfer_t;
```

### Large Message Protocol

1. **Sender allocates shared buffer**
   - Call `V2_INV_LARGE_ALLOC` to get frame cap
   - Frame is mapped in sender's VSpace
   - Sender writes data to frame

2. **Sender sends large message**
   - SEND with `MSG_LARGE_TRANSFER`
   - Words contain: frame cap, offset, length, checksum
   - Kernel validates cap and maps frame

3. **Kernel transfers data**
   - If receiver is waiting: direct DMA copy
   - If receiver not waiting: queue metadata only
   - Kernel validates receiver can access frame

4. **Receiver processes**
   - RECV gets message with frame cap
   - Receiver maps frame (if not already)
   - Receiver copies data from frame
   - Receiver sends `MSG_LARGE_ACK`

5. **Cleanup**
   - Sender receives ACK
   - Sender revokes frame cap
   - Frame returned to pool

## Kernel Changes

### New INVOKE Operations

```c
/* kernel.h additions */
#define V2_INV_LARGE_ALLOC 20  /* Allocate shared buffer */
#define V2_INV_LARGE_FREE  21  /* Free shared buffer */
#define V2_INV_LARGE_MAP   22  /* Map shared buffer */
```

### SEND Path Enhancement

```c
/* In sys_send() */
if (msg.words[0] & MSG_LARGE_MESSAGE_FLAG) {
    /* Large message path */
    msg_large_transfer_t *large = (msg_large_transfer_t *)msg.words;

    /* Validate frame cap */
    if (!v2_cap_valid(&caps, cur, large->frame_cap, V2_RIGHT_R)) {
        return V2_ERR_INVALID;
    }

    /* Validate bounds */
    if (large->offset + large->length > FRAME_SIZE) {
        return V2_ERR_INVALID;
    }

    /* Check if receiver can access this frame */
    if (!v2_frame_access_allowed(ep, large->frame_cap)) {
        return V2_ERR_INVALID;
    }

    /* Copy metadata to queue (not data) */
    v2_q_send(e, cur, msg.words, 4);

    /* Direct delivery if receiver waiting */
    if (v2_q_take_waiter(e, &r) == V2_OK) {
        /* DMA copy from shared memory to receiver buffer */
        v2_dma_copy(large->frame_cap, large->offset,
                    threads[r].ipc_ptr, large->length);
        /* Wake receiver */
    }
} else {
    /* Existing inline path */
    v2_q_send(e, cur, msg.words, ln);
}
```

### RECV Path Enhancement

```c
/* In sys_recv() */
if (msg.words[0] & MSG_LARGE_MESSAGE_FLAG) {
    /* Large message path */
    msg_large_transfer_t *large = (msg_large_transfer_t *)msg.words;

    /* Map frame in receiver's VSpace if needed */
    if (!v2_frame_mapped(cur, large->frame_cap)) {
        v2_map_shared_frame(cur, large->frame_cap);
    }

    /* Copy from shared memory to receiver buffer */
    uint64_t frame_addr = v2_frame_get_addr(large->frame_cap);
    u_copy_in_from_shared(up, frame_addr + large->offset, large->length);

    /* Send ACK */
    msg_large_ack_t ack = {
        .msg_type = MSG_LARGE_ACK,
        .msg_id = large->msg_id
    };
    v2_q_send(&eps[large->sender], cur, &ack, 4);
} else {
    /* Existing inline path */
    v2_q_take_send(e, &slot);
    u_copy_out(up, slot.words, nw);
}
```

## Userspace API

### Large Message Helpers

```c
/* ipc_helpers.h additions */

/**
 * Allocate shared buffer for large message
 *
 * @param size Buffer size (max 4096)
 * @return Frame capability or -1 on error
 */
int ipc_large_alloc(uint32_t size);

/**
 * Free shared buffer
 *
 * @param frame_cap Frame capability to free
 * @return 0 on success, negative on error
 */
int ipc_large_free(uint32_t frame_cap);

/**
 * Send large message
 *
 * @param target_tid Target thread ID
 * @param frame_cap Frame capability for data
 * @param offset Offset in frame
 * @param data Pointer to data (will be copied to frame)
 * @param length Data length
 * @return 0 on success, negative on error
 */
int ipc_send_large(uint32_t target_tid, uint32_t frame_cap,
                   uint32_t offset, const void *data, uint32_t length);

/**
 * Receive large message
 *
 * @param sender_tid Sender thread ID
 * @param frame_cap Output: frame capability for data
 * @param buffer Output buffer
 * @param max_len Maximum length
 * @return Bytes received, negative on error
 */
int ipc_recv_large(uint32_t sender_tid, uint32_t *frame_cap,
                   void *buffer, uint32_t max_len);
```

### Usage Example

```c
/* Sender */
uint32_t frame_cap = ipc_large_alloc(1024);
if (frame_cap < 0) {
    /* Handle error */
}

/* Write data to frame (mapped by kernel) */
const char *data = "This is a large message...";
memcpy_to_frame(frame_cap, 0, data, strlen(data));

/* Send */
int ret = ipc_send_large(target_tid, frame_cap, 0, data, strlen(data));
if (ret < 0) {
    /* Handle error */
}

/* Wait for ACK */
ipc_large_wait_ack();

/* Free frame */
ipc_large_free(frame_cap);

/* Receiver */
uint32_t frame_cap;
char buffer[1024];
int len = ipc_recv_large(sender_tid, &frame_cap, buffer, sizeof(buffer));
if (len > 0) {
    /* Process data */
    process_data(buffer, len);
}

/* Send ACK */
ipc_send_large_ack(sender_tid);
```

## Security Considerations

### Frame Access Control

- Frames are capability-based
- Kernel validates caps on each SEND/RECV
- Qube isolation enforced via PMP
- Cross-qube transfers require QX

### Bounds Checking

- Offset + length must not exceed frame size
- Frame size is fixed (4KB)
- Kernel validates on every operation

### DMA Safety

- DMA only to valid user addresses
- SUM=0 enforced for kernel
- Kernel-only alias for shared memory region

## Performance Impact

### Inline Path (unchanged)
- 32-byte messages: ~1-2 µs latency
- No additional overhead
- All existing code continues using inline path

### Large Message Path (new)
- Allocation: ~5-10 µs
- SEND: ~10-20 µs (includes DMA)
- RECV: ~10-20 µs (includes DMA)
- Free: ~5 µs

### Memory Usage
- Shared pool: 16MB configurable
- Per-message overhead: 4KB frame
- Can support ~4000 concurrent large messages

## Migration Path

### Phase 1: Infrastructure
- Add frame pool extension for IPC
- Implement large message syscalls
- Add kernel DMA copy function

### Phase 2: Userspace API
- Implement ipc_large_alloc/free
- Add ipc_send_large/recv_large helpers
- Add unit tests

### Phase 3: Integration
- Update services to use large messages where needed
- Add performance benchmarks
- Monitor large message usage

### Phase 4: Optimization
- Add zero-copy optimization for same-qube
- Implement frame reuse pool
- Add compression for very large messages

## Testing

### Unit Tests
- Frame allocation/deallocation
- Large message SEND/RECV
- Bounds checking
- Cross-qube transfers

### Integration Tests
- End-to-end large message flow
- Mixed inline/large message traffic
- Memory pressure scenarios

### Performance Tests
- Latency comparison inline vs large
- Throughput with varying message sizes
- DMA copy performance

## Future Enhancements

### Zero-Copy
- Map frame in both sender and receiver
- No kernel copy for same-qube transfers
- Requires careful synchronization

### Compression
- Compress large messages before transfer
- Decompress on receiver side
- Trade CPU for bandwidth

### Scatter-Gather
- Support messages spanning multiple frames
- iovec-style interface
- For very large messages (>4KB)

## Compatibility

### Backward Compatibility
- All existing 32-byte inline messages unchanged
- No changes to existing message types
- Existing services continue working without modification

### Version Detection
- Kernel capability flag for large message support
- Userspace can detect and fall back to chunking
- Graceful degradation on older kernels

## Conclusion

This design provides a clean extension to support large messages while maintaining the efficiency of the inline path for common small messages. The dual-path approach ensures no performance regression for existing code while enabling new use cases that require larger data transfers.
