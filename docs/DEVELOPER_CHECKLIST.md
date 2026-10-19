# MoonlightOS Developer Checklist

Before committing code, run through this checklist to ensure compliance with CODE_STANDARDS.md.

## Pre-Commit Checks

### 1. Format Verification

**Run clang-format**:
```bash
cd $(git rev-parse --show-toplevel)
clang-format -style=file -i kernel/kboot.c userspace/lib/ipc_helpers.c
```

**Dry-run (no changes)**:
```bash
clang-format -style=file --dry-run -Werror kernel/kboot.c
```

**Check specific file**:
```bash
awk 'length > 100' kernel/kboot.c | head -5  # Should be empty
```

### 2. Line Length Audit

**C Files** (limit 100 chars):
```bash
awk 'length > 100 && !/^[[:space:]]*\*/ && !/^[[:space:]]*\/\// {print NR": "length" chars"}' *.c
```

**Assembly** (limit 80 chars):
```bash
awk 'length > 80 && !/^[[:space:]]*\/\*/ {print NR": "length" chars"}' *.S
```

### 3. Naming Convention Audit

**Check macros are UPPER_CASE**:
```bash
grep -n '#define [a-z]' kernel/*.h | grep -v '__'  # Should be empty
```

**Check functions are snake_case**:
```bash
grep -n 'static.*\b[A-Z][a-zA-Z0-9_]*(' kernel/*.c  # Should only show constructors
```

### 4. Comment Quality

**Verify comments explain "why"**:
- Read through new code
- Check that comments describe intent, not obvious implementation
- ❌ Bad: `i++;  /* increment i */`
- ✅ Good: `i++;  /* advance to next buffer entry */`

**Check block comments precede complex sections**:
```c
/* This logic handles the direct-delivery case where the receiver
 * is already waiting. We deliver the message, mark the receiver runnable,
 * set the sender's result, and then switch to the receiver. */
if (v2_q_take_waiter(e, &r) == V2_OK && r < NTHREADS)
{
    /* ... */
}
```

### 5. Error Handling Review

**Check all error codes are documented**:
```bash
grep -n 'return -' userspace/lib/*.c | head -10  # Review each return value
```

**Verify error paths have comments**:
```c
if (precondition_failed)
{
    return V2_ERR_INVALID;  /* Precondition check failed */
}
```

### 6. Inline Assembly Audit

**Check register constraints are explicit**:
```c
/* Good: explicit constraints */
register long r_a0 asm("a0") = a0;
asm volatile("ecall" : "+r"(r_a0) : "r"(r_a7) : "memory");

/* Bad: implicit return handling */
asm("ecall");  /* Where's the result? */
```

### 7. Pointer Casts Audit

**Check all pointer arithmetic has explicit casts**:
```bash
grep -n '(void \*)[^(]' kernel/*.c  # Should be explicit
grep -n '(uint8_t \*)' userspace/lib/*.c | wc -l  # Should be used consistently
```

**Verify address math uses explicit types**:
```c
/* Good */
volatile uint8_t *ptr = (volatile uint8_t *)shmem + offset;
uint64_t aligned = (uint64_t)ptr & ~0xFFFUL;

/* Bad */
void *ptr = shmem + offset;  /* Ambiguous pointer arithmetic */
```

### 8. Bit Operations Audit

**Check bit masks are named, not literal**:
```bash
grep -n 'flags &\|flags |' userspace/tty/*.c | grep -v 'FLAG_'
```

**Verify explicit masks for multi-bit fields**:
```c
/* Good */
#define VPN_MASK 0xFFFFFFFFFFFUL
uint32_t vpn = (address >> 12) & VPN_MASK;

/* Bad */
uint32_t vpn = (address >> 12) & 0xFFF;  /* What does 0xFFF mean? */
```

### 9. Include Organization

**Check header order** (system → project):
```c
/* Good */
#include <stdint.h>
#include <string.h>
#include "moonlight.h"
#include "ipc_helpers.h"

/* Bad */
#include "moonlight.h"
#include <stdint.h>
```

### 10. Function Signature Length

**Verify function signatures fit on one line when possible**:
```bash
grep -n '^[a-z_]*(' kernel/*.c | wc -l  # Multi-line signatures; review each
```

**If multi-line needed, format consistently**:
```c
/* Good */
int function_with_long_name(uint32_t param1, uint32_t param2,
                             const void *msg, uint32_t msg_size)

/* Bad */
int function_with_long_name(uint32_t param1, uint32_t param2, const void *msg,
uint32_t msg_size)  /* Inconsistent indentation */
```

---

## Code Review Checklist

When reviewing PRs or patches, verify:

- [ ] **Format**: No lines exceed limits (80 asm, 100 C)
- [ ] **Naming**: Variables use `snake_case`, macros use `UPPER_CASE`
- [ ] **Braces**: Allman for functions, K&R for control flow
- [ ] **Comments**: Explain "why", not "what"
- [ ] **Errors**: Negative return codes used consistently; all paths documented
- [ ] **Assembly**: Register alignment at column 20, tab between mnemonic and operands
- [ ] **Casts**: All pointer arithmetic has explicit types
- [ ] **Bits**: Bit operations use named masks from `#define`
- [ ] **Includes**: System includes before project includes
- [ ] **Compilation**: `make` succeeds with no warnings

---

## Automated Checks

### Git Hook (Pre-commit)

Create `.git/hooks/pre-commit`:
```bash
#!/bin/bash
set -e

# Format check
echo "Checking formatting..."
if ! clang-format -style=file --dry-run -Werror kernel/kboot.c 2>/dev/null; then
    echo "ERROR: clang-format check failed"
    echo "Run: clang-format -style=file -i <file>"
    exit 1
fi

# Line length check
echo "Checking line lengths..."
if awk 'length > 100' kernel/kboot.c | grep -q .; then
    echo "ERROR: Lines exceed 100 characters in kernel/kboot.c"
    awk 'length > 100 {print NR": "length" chars"}' kernel/kboot.c
    exit 1
fi

# Macro case check
if grep -n '#define [a-z]' kernel/*.h | grep -v '__' | grep -q .; then
    echo "ERROR: Macros must be UPPER_CASE"
    grep '#define [a-z]' kernel/*.h | grep -v '__'
    exit 1
fi

echo "✓ Format checks passed"
exit 0
```

### CI/CD Workflow

Add to GitHub Actions (`.github/workflows/format-check.yml`):
```yaml
name: Format Check
on: [push, pull_request]
jobs:
  format:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v2
      - name: Check clang-format
        run: |
          clang-format -style=file --dry-run -Werror kernel/kboot.c
          clang-format -style=file --dry-run -Werror userspace/lib/*.c
      - name: Check line lengths
        run: |
          [ $(awk 'length > 100' kernel/kboot.c | wc -l) -eq 0 ]
          [ $(awk 'length > 80' kernel/*.S | wc -l) -eq 0 ]
```

---

## Common Issues & Fixes

### Issue: Function signature too long
**Fix**: Break into multiple lines with consistent indentation
```c
/* Before */
static void very_long_function_name(int param1, int param2, int param3, int param4) {

/* After */
static void very_long_function_name(int param1, int param2,
                                    int param3, int param4)
{
```

### Issue: Complex expression exceeds line limit
**Fix**: Split across multiple lines at operators
```c
/* Before (115 chars) */
if (condition1 && condition2 && condition3 && condition4 && condition5 && condition6) {

/* After */
if (condition1 && condition2 && condition3 &&
    condition4 && condition5 && condition6) {
```

### Issue: Comment doesn't explain intent
**Fix**: Add clarification
```c
/* Before */
i++;  /* increment i */

/* After */
i++;  /* Move to next available slot in the queue */
```

### Issue: Missing error return documentation
**Fix**: Add inline comment
```c
/* Before */
if (error_condition)
    return -1;

/* After */
if (error_condition)
    return -1;  /* Invalid endpoint number */
```

### Issue: Bare pointer arithmetic without cast
**Fix**: Add explicit type
```c
/* Before */
void *ptr = buffer + offset;  /* Ambiguous: what size is buffer? */

/* After */
volatile uint8_t *ptr = (volatile uint8_t *)buffer + offset;
```

---

## Questions?

Refer to:
1. **CODE_STANDARDS.md** - Detailed formatting rules
2. **FORMAT_AUDIT_REPORT.md** - Compliance status of each file
3. **.clang-format** - Machine-readable configuration

For assembly code, manual inspection is still needed (clang-format has limited RISC-V support).
