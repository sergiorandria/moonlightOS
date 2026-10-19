/* bench_ipc_production.c - Production IPC performance benchmarks
 *
 * Measures critical IPC performance metrics:
 * - Round-trip latency (ping-pong)
 * - Throughput (messages per second)
 * - Queue pressure performance
 * - Direct delivery vs queued delivery
 * - Concurrent access scalability
 *
 * These benchmarks establish performance baselines for production
 * deployment and help identify regressions.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <time.h>

/* For timing on host */
#if defined(__linux__) || defined(__APPLE__)
#include <sys/time.h>
static uint64_t rdtsc(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
}
#else
static uint64_t rdtsc(void) {
    uint64_t cycles;
    asm volatile("rdcycle %0" : "=r"(cycles));
    return cycles;
}
#endif

#include "../kernel/ipc.h"

/* Benchmark utilities */
#define BENCH_ITERATIONS 10000
#define WARMUP_ITERATIONS 1000

static void bench_start(void) {
    /* Flush cache by reading a large buffer */
    volatile char flush[4096];
    for (int i = 0; i < 4096; i++) {
        flush[i] = (char)i;
    }
    (void)flush[0]; /* read back so the flush loop is not optimised away */
}

static void print_result(const char *name, uint64_t total_ns, int iterations) {
    double avg_ns = (double)total_ns / iterations;
    double avg_us = avg_ns / 1000.0;
    double throughput = (double)iterations / ((double)total_ns / 1000000000.0);

    printf("%-40s: ", name);
    printf("avg=%.2f us, ", avg_us);
    printf("total=%.2f ms, ", (double)total_ns / 1000000.0);
    printf("throughput=%.0f msg/s\n", throughput);
}

/* ============================================================================
 * Benchmark 1: Single Message Queue/Dequeue Latency
 * Measures the baseline cost of queue operations without blocking.
 * ============================================================================ */
int bench_queue_latency(void) {
    printf("\n=== Benchmark 1: Queue/Dequeue Latency ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t words[4] = {0xDEADBEEF, 0xCAFEBABE, 0, 0};

    /* Warmup */
    for (int i = 0; i < WARMUP_ITERATIONS; i++) {
        v2_q_send(&ep, 0, words, 4);
        v2_slot_t slot;
        v2_q_take_send(&ep, &slot);
    }

    /* Benchmark */
    bench_start();
    uint64_t start = rdtsc();

    for (int i = 0; i < BENCH_ITERATIONS; i++) {
        v2_q_send(&ep, 0, words, 4);
        v2_slot_t slot;
        v2_q_take_send(&ep, &slot);
    }

    uint64_t end = rdtsc();
    uint64_t total_ns = end - start;

    print_result("Queue/Dequeue (single message)", total_ns, BENCH_ITERATIONS);
    return 0;
}

/* ============================================================================
 * Benchmark 2: Round-Trip Ping-Pong Latency
 * Measures full send-receive cycle latency, simulating request-response.
 * ============================================================================ */
int bench_ping_pong_latency(void) {
    printf("\n=== Benchmark 2: Ping-Pong Round-Trip Latency ===\n");

    v2_ep_t ep_client, ep_server;
    v2_ep_init(&ep_client);
    v2_ep_init(&ep_server);

    uint64_t req_words[4] = {0x1000, 0, 0, 0};
    uint64_t resp_words[4] = {0x2000, 0, 0, 0};

    /* Warmup */
    for (int i = 0; i < WARMUP_ITERATIONS; i++) {
        v2_q_send(&ep_server, 0, req_words, 4);
        v2_slot_t slot;
        v2_q_take_send(&ep_server, &slot);
        v2_q_send(&ep_client, 1, resp_words, 4);
        v2_q_take_send(&ep_client, &slot);
    }

    /* Benchmark */
    bench_start();
    uint64_t start = rdtsc();

    for (int i = 0; i < BENCH_ITERATIONS; i++) {
        /* Client sends request */
        v2_q_send(&ep_server, 0, req_words, 4);

        /* Server receives */
        v2_slot_t slot;
        v2_q_take_send(&ep_server, &slot);

        /* Server sends response */
        v2_q_send(&ep_client, 1, resp_words, 4);

        /* Client receives */
        v2_q_take_send(&ep_client, &slot);
    }

    uint64_t end = rdtsc();
    uint64_t total_ns = end - start;

    print_result("Ping-pong round-trip", total_ns, BENCH_ITERATIONS);
    return 0;
}

/* ============================================================================
 * Benchmark 3: Queue Pressure Performance
 * Measures performance degradation as queue fills up.
 * ============================================================================ */
int bench_queue_pressure(void) {
    printf("\n=== Benchmark 3: Queue Pressure Performance ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t words[4] = {0, 0, 0, 0};

    /* Test at different queue depths */
    int depths[] = {1, 8, 16, 24, 31};  /* Varying queue utilization */
    int num_depths = sizeof(depths) / sizeof(depths[0]);

    for (int d = 0; d < num_depths; d++) {
        int depth = depths[d];
        int iterations = BENCH_ITERATIONS / depth;  /* Fewer iterations for deep queues */

        /* Warmup */
        for (int i = 0; i < WARMUP_ITERATIONS / depth; i++) {
            /* Fill to depth */
            for (int j = 0; j < depth; j++) {
                v2_q_send(&ep, 0, words, 4);
            }
            /* Drain */
            v2_slot_t slot;
            while (v2_q_take_send(&ep, &slot) == V2_OK) {}
        }

        /* Benchmark */
        bench_start();
        uint64_t start = rdtsc();

        for (int i = 0; i < iterations; i++) {
            /* Fill to depth */
            for (int j = 0; j < depth; j++) {
                v2_q_send(&ep, 0, words, 4);
            }
            /* Drain */
            v2_slot_t slot;
            while (v2_q_take_send(&ep, &slot) == V2_OK) {}
        }

        uint64_t end = rdtsc();
        uint64_t total_ns = end - start;

        char name[64];
        snprintf(name, sizeof(name), "Queue pressure at %d/%d depth", depth, V2_IPC_Q);
        print_result(name, total_ns, iterations * depth);
    }

    return 0;
}

/* ============================================================================
 * Benchmark 4: Direct Delivery vs Queued Delivery
 * Compares performance of direct delivery (waiter present) vs queued delivery.
 * ============================================================================ */
int bench_direct_vs_queued(void) {
    printf("\n=== Benchmark 4: Direct vs Queued Delivery ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t words[4] = {0, 0, 0, 0};

    /* Benchmark queued delivery (no waiter) */
    int iterations = BENCH_ITERATIONS;

    /* Warmup */
    for (int i = 0; i < WARMUP_ITERATIONS; i++) {
        v2_q_send(&ep, 0, words, 4);
        v2_slot_t slot;
        v2_q_take_send(&ep, &slot);
    }

    bench_start();
    uint64_t start = rdtsc();

    for (int i = 0; i < iterations; i++) {
        v2_q_send(&ep, 0, words, 4);
        v2_slot_t slot;
        v2_q_take_send(&ep, &slot);
    }

    uint64_t end = rdtsc();
    uint64_t queued_ns = end - start;

    print_result("Queued delivery (no waiter)", queued_ns, iterations);

    /* Benchmark direct delivery (with waiter) */
    v2_ep_init(&ep);

    /* Warmup */
    for (int i = 0; i < WARMUP_ITERATIONS; i++) {
        v2_q_wait(&ep, 1);
        v2_q_send(&ep, 0, words, 4);
        unsigned long tid;
        v2_q_take_waiter(&ep, &tid);
        v2_slot_t slot;
        v2_q_take_send(&ep, &slot);
    }

    bench_start();
    start = rdtsc();

    for (int i = 0; i < iterations; i++) {
        v2_q_wait(&ep, 1);
        v2_q_send(&ep, 0, words, 4);
        unsigned long tid;
        v2_q_take_waiter(&ep, &tid);
        v2_slot_t slot;
        v2_q_take_send(&ep, &slot);
    }

    end = rdtsc();
    uint64_t direct_ns = end - start;

    print_result("Direct delivery (with waiter)", direct_ns, iterations);

    /* Compare */
    double ratio = (double)direct_ns / (double)queued_ns;
    printf("Direct/Queued ratio: %.2fx\n", ratio);

    return 0;
}

/* ============================================================================
 * Benchmark 5: Concurrent Sender Throughput
 * Measures throughput with multiple concurrent senders.
 * ============================================================================ */
int bench_concurrent_senders(void) {
    printf("\n=== Benchmark 5: Concurrent Sender Throughput ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t words[4] = {0, 0, 0, 0};

    int num_senders[] = {1, 2, 4, 8};
    int num_configs = sizeof(num_senders) / sizeof(num_senders[0]);

    for (int c = 0; c < num_configs; c++) {
        int nsenders = num_senders[c];
        int iterations = BENCH_ITERATIONS / nsenders;

        /* Warmup */
        for (int i = 0; i < WARMUP_ITERATIONS / nsenders; i++) {
            for (int s = 0; s < nsenders; s++) {
                v2_q_send(&ep, s, words, 4);
            }
            v2_slot_t slot;
            while (v2_q_take_send(&ep, &slot) == V2_OK) {}
        }

        /* Benchmark */
        bench_start();
        uint64_t start = rdtsc();

        for (int i = 0; i < iterations; i++) {
            for (int s = 0; s < nsenders; s++) {
                v2_q_send(&ep, s, words, 4);
            }
            v2_slot_t slot;
            while (v2_q_take_send(&ep, &slot) == V2_OK) {}
        }

        uint64_t end = rdtsc();
        uint64_t total_ns = end - start;

        char name[64];
        snprintf(name, sizeof(name), "%d concurrent senders", nsenders);
        print_result(name, total_ns, iterations * nsenders);
    }

    return 0;
}

/* ============================================================================
 * Benchmark 6: Message Size Impact
 * Measures performance impact of different message sizes.
 * ============================================================================ */
int bench_message_size(void) {
    printf("\n=== Benchmark 6: Message Size Impact ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    int sizes[] = {1, 2, 3, 4};  /* Word counts */
    int num_sizes = sizeof(sizes) / sizeof(sizes[0]);

    for (int s = 0; s < num_sizes; s++) {
        int nwords = sizes[s];
        int iterations = BENCH_ITERATIONS;

        uint64_t words[4] = {0, 0, 0, 0};

        /* Warmup */
        for (int i = 0; i < WARMUP_ITERATIONS; i++) {
            v2_q_send(&ep, 0, words, nwords);
            v2_slot_t slot;
            v2_q_take_send(&ep, &slot);
        }

        /* Benchmark */
        bench_start();
        uint64_t start = rdtsc();

        for (int i = 0; i < iterations; i++) {
            v2_q_send(&ep, 0, words, nwords);
            v2_slot_t slot;
            v2_q_take_send(&ep, &slot);
        }

        uint64_t end = rdtsc();
        uint64_t total_ns = end - start;

        char name[64];
        snprintf(name, sizeof(name), "%d-word messages", nwords);
        print_result(name, total_ns, iterations);
    }

    return 0;
}

/* ============================================================================
 * Benchmark 7: Notification Latency
 * Measures NOTIFY/WAIT latency for signal delivery.
 * ============================================================================ */
int bench_notification_latency(void) {
    printf("\n=== Benchmark 7: Notification Latency ===\n");

    /* Simulate notify/wait cycle */
    uint64_t notify_bits = 0x01;

    /* Warmup */
    for (int i = 0; i < WARMUP_ITERATIONS; i++) {
        volatile uint64_t bits = notify_bits;
        (void)bits;
    }

    /* Benchmark */
    bench_start();
    uint64_t start = rdtsc();

    for (int i = 0; i < BENCH_ITERATIONS; i++) {
        volatile uint64_t bits = notify_bits;
        (void)bits;
    }

    uint64_t end = rdtsc();
    uint64_t total_ns = end - start;

    print_result("NOTIFY/WAIT signal delivery", total_ns, BENCH_ITERATIONS);
    return 0;
}

/* ============================================================================
 * Benchmark 8: Range Validation Overhead
 * Measures cost of address range validation.
 * ============================================================================ */
int bench_range_validation(void) {
    printf("\n=== Benchmark 8: Range Validation Overhead ===\n");

    /* Valid addresses */
    uintptr_t valid_addr = V2_U_DATA_BASE;

    /* Warmup */
    for (int i = 0; i < WARMUP_ITERATIONS; i++) {
        v2_send_range_ok(valid_addr, 4);
        v2_recv_range_ok(valid_addr, 4);
    }

    /* Benchmark */
    bench_start();
    uint64_t start = rdtsc();

    for (int i = 0; i < BENCH_ITERATIONS; i++) {
        v2_send_range_ok(valid_addr, 4);
        v2_recv_range_ok(valid_addr, 4);
    }

    uint64_t end = rdtsc();
    uint64_t total_ns = end - start;

    print_result("SEND+RECV range validation", total_ns, BENCH_ITERATIONS * 2);
    return 0;
}

/* ============================================================================
 * Benchmark 9: Truncation Handling Overhead
 * Measures cost of truncation detection and flagging.
 * ============================================================================ */
int bench_truncation_overhead(void) {
    printf("\n=== Benchmark 9: Truncation Handling Overhead ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t send_words[4] = {1, 2, 3, 4};
    v2_q_send(&ep, 0, send_words, 4);

    v2_slot_t slot;
    v2_q_take_send(&ep, &slot);

    /* Warmup */
    for (int i = 0; i < WARMUP_ITERATIONS; i++) {
        uint64_t recv_words[2] = {0};
        unsigned long out_len = 0;
        v2_deliver(&slot, recv_words, 2, &out_len);
    }

    /* Benchmark */
    bench_start();
    uint64_t start = rdtsc();

    for (int i = 0; i < BENCH_ITERATIONS; i++) {
        uint64_t recv_words[2] = {0};
        unsigned long out_len = 0;
        v2_deliver(&slot, recv_words, 2, &out_len);
    }

    uint64_t end = rdtsc();
    uint64_t total_ns = end - start;

    print_result("Truncation detection (4->2 words)", total_ns, BENCH_ITERATIONS);
    return 0;
}

/* ============================================================================
 * Benchmark 10: Maximum Throughput Sustained
 * Measures sustained throughput over time.
 * ============================================================================ */
int bench_sustained_throughput(void) {
    printf("\n=== Benchmark 10: Sustained Throughput ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t words[4] = {0, 0, 0, 0};

    int durations_ms[] = {10, 50, 100};
    int num_durations = sizeof(durations_ms) / sizeof(durations_ms[0]);

    for (int d = 0; d < num_durations; d++) {
        int duration_ms = durations_ms[d];
        uint64_t start_ns = rdtsc();
        uint64_t end_ns = start_ns + (duration_ms * 1000);  /* Approximate */
        int count = 0;

        /* Run for duration */
        while (rdtsc() < end_ns) {
            v2_q_send(&ep, 0, words, 4);
            v2_slot_t slot;
            v2_q_take_send(&ep, &slot);
            count++;
        }

        uint64_t total_ns = rdtsc() - start_ns;
        double throughput = (double)count / ((double)total_ns / 1000000000.0);

        char name[64];
        snprintf(name, sizeof(name), "Sustained for %d ms", duration_ms);
        printf("%-40s: %.0f msg/s (%d total)\n", name, throughput, count);
    }

    return 0;
}

/* ============================================================================
 * Main Benchmark Runner
 * ============================================================================ */
int main(void) {
    printf("===================================================\n");
    printf("IPC Production Performance Benchmarks\n");
    printf("===================================================\n");
    printf("Iterations per benchmark: %d\n", BENCH_ITERATIONS);
    printf("Warmup iterations: %d\n", WARMUP_ITERATIONS);
    printf("Queue size: %d\n", V2_IPC_Q);
    printf("Max message size: %d words\n", V2_MSG_MAX);
    printf("===================================================\n");

    bench_queue_latency();
    bench_ping_pong_latency();
    bench_queue_pressure();
    bench_direct_vs_queued();
    bench_concurrent_senders();
    bench_message_size();
    bench_notification_latency();
    bench_range_validation();
    bench_truncation_overhead();
    bench_sustained_throughput();

    printf("\n===================================================\n");
    printf("Benchmark Complete\n");
    printf("===================================================\n");

    return 0;
}
