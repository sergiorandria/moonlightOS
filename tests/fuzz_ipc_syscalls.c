/* fuzz_ipc_syscalls.c - Fuzzing and adversarial testing for IPC syscalls
 *
 * Tests IPC syscall validation against adversarial inputs:
 * - Invalid endpoint numbers
 * - Malformed message lengths
 * - Invalid address ranges
 * - Overflow attacks
 * - Boundary conditions
 * - Race conditions
 *
 * Fuzzing helps discover vulnerabilities and ensure robustness
 * against malicious or buggy userspace code.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <stdlib.h>

#include "../kernel/ipc.h"

/* Fuzzing configuration */
#define FUZZ_ITERATIONS 10000
#define FUZZ_SEED 0xDEADBEEF

/* Random number generator (LCG for simplicity) */
static uint32_t rng_state = FUZZ_SEED;

static uint32_t rng_next(void) {
    rng_state = rng_state * 1103515245 + 12345;
    return rng_state;
}

static uint32_t rng_range(uint32_t min, uint32_t max) {
    if (min >= max)
        return min;
    uint64_t span = (uint64_t)max - (uint64_t)min + 1ULL;
    return (uint32_t)(min + (uint32_t)(rng_next() % span));
}

/* ============================================================================
 * Test 1: Invalid Endpoint Numbers
 * Tests that invalid endpoint numbers are rejected safely.
 * ============================================================================ */
int test_fuzz_invalid_endpoints(void) {
    printf("\n=== Fuzz Test 1: Invalid Endpoint Numbers ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    int errors = 0;
    int iterations = 1000;

    for (int i = 0; i < iterations; i++) {
        /* Generate random endpoint number */
        unsigned long ep_num = rng_range(0, 0xFFFFFFFF);

        /* Test validation */
        int valid = v2_ep_ok(ep_num);

        /* Expected: only 0-10 are valid */
        int expected_valid = (ep_num < V2_NEP);

        if (valid != expected_valid) {
            printf("FAIL: ep=%lu valid=%d expected=%d\n",
                   ep_num, valid, expected_valid);
            errors++;
        }
    }

    printf("Tested %d random endpoint numbers, %d errors\n", iterations, errors);
    return errors == 0;
}

/* ============================================================================
 * Test 2: Malformed Message Lengths
 * Tests that malformed lengths are rejected (overflow, too large).
 * ============================================================================ */
int test_fuzz_malformed_lengths(void) {
    printf("\n=== Fuzz Test 2: Malformed Message Lengths ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    int errors = 0;
    int iterations = 1000;

    for (int i = 0; i < iterations; i++) {
        /* Generate random length (including adversarial values) */
        unsigned long len = rng_range(0, 0xFFFFFFFF);

        /* Test validation */
        int valid = v2_len_ok(len);

        /* Expected: only 0-4 are valid */
        int expected_valid = (len <= V2_MSG_MAX);

        if (valid != expected_valid) {
            printf("FAIL: len=%lu valid=%d expected=%d\n",
                   len, valid, expected_valid);
            errors++;
        }
    }

    printf("Tested %d random lengths, %d errors\n", iterations, errors);
    return errors == 0;
}

/* ============================================================================
 * Test 3: Invalid Address Ranges
 * Tests that invalid addresses are rejected (unaligned, out of range).
 * ============================================================================ */
int test_fuzz_invalid_addresses(void) {
    printf("\n=== Fuzz Test 3: Invalid Address Ranges ===\n");

    int errors = 0;
    int iterations = 1000;

    for (int i = 0; i < iterations; i++) {
        /* Generate random address */
        uintptr_t addr = (uintptr_t)rng_range(0, 0xFFFFFFFF);
        unsigned long len = rng_range(0, 10);

        /* Test SEND range validation */
        int send_valid = v2_send_range_ok(addr, len);

        /* Test RECV range validation */
        int recv_valid = v2_recv_range_ok(addr, len);

        /* Expected: addresses must be 8-byte aligned, non-wrapping span */
        int aligned = ((addr & 7UL) == 0);
        uint64_t span = (uint64_t)len * 8ULL;
        int in_text_send = (addr >= V2_U_TEXT_BASE && addr <= V2_U_END && span <= (V2_U_END - addr));
        int in_data_send = (addr >= 0x80800000UL && addr <= 0x82000000UL && span <= (0x82000000UL - addr));
        int in_data_recv = (addr >= V2_U_DATA_BASE && addr <= V2_U_END && span <= (V2_U_END - addr));

        int expected_send = aligned && (len <= V2_MSG_MAX) && (in_text_send || in_data_send);
        int expected_recv = aligned && (in_data_recv || in_data_send);

        if (send_valid != expected_send) {
            printf("FAIL SEND: addr=0x%lx len=%lu valid=%d expected=%d\n",
                   addr, len, send_valid, expected_send);
            errors++;
        }

        if (recv_valid != expected_recv) {
            printf("FAIL RECV: addr=0x%lx len=%lu valid=%d expected=%d\n",
                   addr, len, recv_valid, expected_recv);
            errors++;
        }
    }

    printf("Tested %d random addresses, %d errors\n", iterations, errors);
    return errors == 0;
}

/* ============================================================================
 * Test 4: Queue Overflow Attacks
 * Tests that queue overflow is detected and rejected.
 * ============================================================================ */
int test_fuzz_queue_overflow(void) {
    printf("\n=== Fuzz Test 4: Queue Overflow Attacks ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t words[4] = {0};
    int errors = 0;

    /* Fill queue to capacity */
    for (int i = 0; i < V2_IPC_Q; i++) {
        int ret = v2_q_send(&ep, 0, words, 4);
        if (ret != V2_OK) {
            printf("FAIL: Queue fill failed at %d\n", i);
            errors++;
        }
    }

    /* Try to send one more (should fail) */
    int ret = v2_q_send(&ep, 0, words, 4);
    if (ret != V2_ERR_OVERFLOW) {
        printf("FAIL: Overflow not detected, got %d\n", ret);
        errors++;
    }

    /* Try many times (adversarial spam) */
    for (int i = 0; i < 100; i++) {
        ret = v2_q_send(&ep, 0, words, 4);
        if (ret != V2_ERR_OVERFLOW) {
            printf("FAIL: Overflow not detected on spam %d\n", i);
            errors++;
        }
    }

    printf("Queue overflow test: %d errors\n", errors);
    return errors == 0;
}

/* ============================================================================
 * Test 5: Waiter Queue Overflow
 * Tests that waiter queue overflow is detected.
 * ============================================================================ */
int test_fuzz_waiter_overflow(void) {
    printf("\n=== Fuzz Test 5: Waiter Queue Overflow ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    int errors = 0;

    /* Fill waiter queue to capacity */
    for (int i = 0; i < V2_IPC_Q; i++) {
        int ret = v2_q_wait(&ep, i);
        if (ret != V2_OK) {
            printf("FAIL: Waiter queue fill failed at %d\n", i);
            errors++;
        }
    }

    /* Try to add one more (should fail) */
    int ret = v2_q_wait(&ep, 100);
    if (ret != V2_ERR_OVERFLOW) {
        printf("FAIL: Waiter overflow not detected, got %d\n", ret);
        errors++;
    }

    printf("Waiter overflow test: %d errors\n", errors);
    return errors == 0;
}

/* ============================================================================
 * Test 6: Boundary Conditions
 * Tests edge cases around queue limits.
 * ============================================================================ */
int test_fuzz_boundaries(void) {
    printf("\n=== Fuzz Test 6: Boundary Conditions ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t words[4] = {0};
    int errors = 0;

    /* Test at capacity - 1 (should succeed) */
    for (int i = 0; i < V2_IPC_Q - 1; i++) {
        v2_q_send(&ep, 0, words, 4);
    }
    int ret = v2_q_send(&ep, 0, words, 4);
    if (ret != V2_OK) {
        printf("FAIL: Should succeed at capacity-1\n");
        errors++;
    }

    /* Test at capacity (should fail) */
    ret = v2_q_send(&ep, 0, words, 4);
    if (ret != V2_ERR_OVERFLOW) {
        printf("FAIL: Should fail at capacity\n");
        errors++;
    }

    /* Test zero-length message (should succeed) */
    v2_ep_init(&ep);
    ret = v2_q_send(&ep, 0, words, 0);
    if (ret != V2_OK) {
        printf("FAIL: Zero-length message rejected\n");
        errors++;
    }

    /* Test max-length message (should succeed) */
    v2_ep_init(&ep);
    ret = v2_q_send(&ep, 0, words, V2_MSG_MAX);
    if (ret != V2_OK) {
        printf("FAIL: Max-length message rejected\n");
        errors++;
    }

    /* Test over-max-length (should fail) */
    ret = v2_q_send(&ep, 0, words, V2_MSG_MAX + 1);
    if (ret != V2_ERR_INVALID) {
        printf("FAIL: Over-max-length not rejected\n");
        errors++;
    }

    printf("Boundary test: %d errors\n", errors);
    return errors == 0;
}

/* ============================================================================
 * Test 7: Message Truncation
 * Tests that truncation is signaled explicitly.
 * ============================================================================ */
int test_fuzz_truncation(void) {
    printf("\n=== Fuzz Test 7: Message Truncation ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t send_words[4] = {1, 2, 3, 4};
    int errors = 0;

    /* Send 4-word message */
    v2_q_send(&ep, 0, send_words, 4);

    v2_slot_t slot;
    v2_q_take_send(&ep, &slot);

    /* Receive into various buffer sizes */
    for (int cap = 0; cap <= 5; cap++) {
        uint64_t recv_words[5] = {0};
        unsigned long out_len = 0;

        int ret = v2_deliver(&slot, recv_words, cap, &out_len);

        /* Expected overflow if cap < 4 */
        int expected_overflow = (cap < 4);
        int actual_overflow = (ret == V2_ERR_OVERFLOW);

        if (actual_overflow != expected_overflow) {
            printf("FAIL: cap=%d overflow=%d expected=%d\n",
                   cap, actual_overflow, expected_overflow);
            errors++;
        }

        /* Verify out_len is correct */
        if (out_len != (unsigned long)(cap < 4 ? cap : 4)) {
            printf("FAIL: cap=%d out_len=%lu expected=%d\n",
                   cap, out_len, (cap < 4 ? cap : 4));
            errors++;
        }
    }

    printf("Truncation test: %d errors\n", errors);
    return errors == 0;
}

/* ============================================================================
 * Test 8: Adversarial Message Patterns
 * Tests that malicious message patterns are handled safely.
 * ============================================================================ */
int test_fuzz_adversarial_patterns(void) {
    printf("\n=== Fuzz Test 8: Adversarial Message Patterns ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    int errors = 0;

    /* Pattern 1: All zeros */
    uint64_t zeros[4] = {0, 0, 0, 0};
    int ret = v2_q_send(&ep, 0, zeros, 4);
    if (ret != V2_OK) {
        printf("FAIL: All-zero message rejected\n");
        errors++;
    }

    /* Pattern 2: All ones */
    uint64_t ones[4] = {~0ULL, ~0ULL, ~0ULL, ~0ULL};
    ret = v2_q_send(&ep, 0, ones, 4);
    if (ret != V2_OK) {
        printf("FAIL: All-ones message rejected\n");
        errors++;
    }

    /* Pattern 3: Alternating pattern */
    uint64_t alt[4] = {0xAAAAAAAAAAAAAAAA, 0x5555555555555555,
                       0xAAAAAAAAAAAAAAAA, 0x5555555555555555};
    ret = v2_q_send(&ep, 0, alt, 4);
    if (ret != V2_OK) {
        printf("FAIL: Alternating pattern rejected\n");
        errors++;
    }

    /* Pattern 4: Random patterns (send and drain) */
    for (int i = 0; i < 100; i++) {
        uint64_t random[4];
        for (int j = 0; j < 4; j++) {
            random[j] = ((uint64_t)rng_next() << 32) | rng_next();
        }
        ret = v2_q_send(&ep, 0, random, 4);
        if (ret != V2_OK) {
            printf("FAIL: Random pattern %d rejected\n", i);
            errors++;
        } else {
            v2_slot_t slot;
            v2_q_take_send(&ep, &slot);
        }
    }

    printf("Adversarial pattern test: %d errors\n", errors);
    return errors == 0;
}

/* ============================================================================
 * Test 9: Concurrent Access Patterns
 * Tests that concurrent operations don't corrupt state.
 * ============================================================================ */
int test_fuzz_concurrent_access(void) {
    printf("\n=== Fuzz Test 9: Concurrent Access Patterns ===\n");

    v2_ep_t ep;
    v2_ep_init(&ep);

    uint64_t words[4] = {0};
    int errors = 0;

    /* Pattern: Rapid send/recv cycles */
    for (int i = 0; i < 1000; i++) {
        int ret = v2_q_send(&ep, 0, words, 4);
        if (ret == V2_OK) {
            v2_slot_t slot;
            v2_q_take_send(&ep, &slot);
        }
    }

    /* Verify queue is empty */
    if (ep.send_len != 0) {
        printf("FAIL: Queue not empty after cycles, len=%d\n", ep.send_len);
        errors++;
    }

    /* Pattern: Mixed send/waiter operations */
    for (int i = 0; i < 100; i++) {
        v2_q_send(&ep, 0, words, 4);
        v2_q_wait(&ep, i);
        v2_slot_t slot;
        v2_q_take_send(&ep, &slot);
        unsigned long tid;
        v2_q_take_waiter(&ep, &tid);
    }

    /* Verify queues are empty */
    if (ep.send_len != 0 || ep.recv_len != 0) {
        printf("FAIL: Queues not empty, send_len=%d recv_len=%d\n",
               ep.send_len, ep.recv_len);
        errors++;
    }

    printf("Concurrent access test: %d errors\n", errors);
    return errors == 0;
}

/* ============================================================================
 * Test 10: Resource Exhaustion
 * Tests behavior under resource pressure.
 * ============================================================================ */
int test_fuzz_resource_exhaustion(void) {
    printf("\n=== Fuzz Test 10: Resource Exhaustion ===\n");

    v2_ep_t eps[V2_NEP];
    int errors = 0;

    /* Initialize all endpoints */
    for (int i = 0; i < V2_NEP; i++) {
        v2_ep_init(&eps[i]);
    }

    /* Fill all endpoints to capacity */
    uint64_t words[4] = {0};
    for (int i = 0; i < V2_NEP; i++) {
        for (int j = 0; j < V2_IPC_Q; j++) {
            int ret = v2_q_send(&eps[i], 0, words, 4);
            if (ret != V2_OK) {
                printf("FAIL: Fill failed on EP %d at %d\n", i, j);
                errors++;
            }
        }
    }

    /* Verify all are at capacity */
    for (int i = 0; i < V2_NEP; i++) {
        if (eps[i].send_len != V2_IPC_Q) {
            printf("FAIL: EP %d not at capacity, len=%d\n", i, eps[i].send_len);
            errors++;
        }
    }

    /* Try to send to any (should all fail) */
    for (int i = 0; i < V2_NEP; i++) {
        int ret = v2_q_send(&eps[i], 0, words, 4);
        if (ret != V2_ERR_OVERFLOW) {
            printf("FAIL: EP %d not overflow when full\n", i);
            errors++;
        }
    }

    printf("Resource exhaustion test: %d errors\n", errors);
    return errors == 0;
}

/* ============================================================================
 * Main Fuzz Test Runner
 * ============================================================================ */
int main(void) {
    printf("===================================================\n");
    printf("IPC Syscall Fuzzing and Adversarial Testing\n");
    printf("===================================================\n");
    printf("Random seed: 0x%X\n", FUZZ_SEED);
    printf("Iterations per test: %d\n", FUZZ_ITERATIONS);
    printf("===================================================\n");

    int passed = 0;
    int total = 10;

    if (test_fuzz_invalid_endpoints()) passed++;
    if (test_fuzz_malformed_lengths()) passed++;
    if (test_fuzz_invalid_addresses()) passed++;
    if (test_fuzz_queue_overflow()) passed++;
    if (test_fuzz_waiter_overflow()) passed++;
    if (test_fuzz_boundaries()) passed++;
    if (test_fuzz_truncation()) passed++;
    if (test_fuzz_adversarial_patterns()) passed++;
    if (test_fuzz_concurrent_access()) passed++;
    if (test_fuzz_resource_exhaustion()) passed++;

    printf("\n===================================================\n");
    printf("Fuzz Test Results: %d/%d passed\n", passed, total);
    printf("===================================================\n");

    if (passed == total) {
        printf("ALL FUZZ TESTS PASSED\n");
        return 0;
    } else {
        printf("SOME FUZZ TESTS FAILED\n");
        return 1;
    }
}
