# MoonlightOS Code Standards - Quick Reference

## 1-Minute Rules

| Rule | C Code | Assembly |
|------|--------|----------|
| **Max line** | 100 chars | 80 chars |
| **Indent** | 4 spaces | 4 spaces |
| **Tabs** | ❌ Never | ❌ Never |
| **Braces** | Allman (func), K&R (if/for) | N/A |
| **Variables** | `snake_case` | N/A |
| **Macros** | `UPPER_CASE` | `UPPER_CASE` |
| **Casts** | Explicit type | Explicit type |
| **Comments** | Explain why | Explain why |

---

## 5-Minute Checklist

Before pushing code:

```bash
# 1. Format check
clang-format -style=file --dry-run -Werror kernel/kboot.c

# 2. Line length
awk 'length > 100' kernel/kboot.c | head -3

# 3. Naming
grep -n '#define [a-z]' kernel/*.h

# 4. Comments?
# Read your code - do comments explain intent?

# 5. Errors handled?
grep -n 'return -' userspace/lib/*.c | head -3
```

---

## Code Patterns

### Function Definition
```c
/* Good */
void my_function(int param1, uint32_t param2)
{
    /* Body */
}

/* Bad - too long */
void my_function(int param1, uint32_t param2, const void *msg, uint32_t msg_size) {
```

### Error Handling
```c
/* Good */
if (precondition_failed)
{
    return -1;  /* Precondition check failed */
}

/* Bad - no explanation */
if (x)
    return -1;
```

### Pointer Arithmetic
```c
/* Good */
volatile uint8_t *ptr = (volatile uint8_t *)buffer + offset;
uint64_t aligned = (uint64_t)ptr & ~0xFFFUL;

/* Bad - ambiguous */
void *ptr = buffer + offset;
```

### Bit Operations
```c
/* Good */
#define FLAG_ECHO (1UL << 0)
#define FLAG_CANON (1UL << 1)

tty->flags |= FLAG_ECHO;
if (tty->flags & FLAG_ECHO) { ... }

/* Bad - unclear */
tty->flags |= 1;
if (tty->flags & 1) { ... }
```

### Assembly Instructions
```asm
/* Good - operands aligned */
    csrrw   sp, sscratch, sp        /* Swap sp registers */
    sd      ra, 8(t0)               /* Save ra at offset 8 */

/* Bad - misaligned */
csrrw sp, sscratch, sp  /* no alignment */
sd ra, 8(t0)  /* no comments */
```

---

## Common Violations & Fixes

### Line Too Long
```c
/* ❌ 115 chars */
static void v2_pte_install(unsigned long t, unsigned long vpn, unsigned long frame, unsigned long rights)

/* ✅ Compliant */
static void v2_pte_install(unsigned long t, unsigned long vpn,
                           unsigned long frame, unsigned long rights)
```

### Complex Expression
```c
/* ❌ 130 chars (violates 100 limit) */
flags = PTE_U | PTE_A | ((rights & V2_RIGHT_W) ? (PTE_W | PTE_D) : 0) | ((rights & V2_RIGHT_R) ? PTE_R : 0) |

/* ✅ Compliant */
flags = PTE_U | PTE_A |
        ((rights & V2_RIGHT_W) ? (PTE_W | PTE_D) : 0) |
        ((rights & V2_RIGHT_R) ? PTE_R : 0) |
```

### Comment Doesn't Explain Why
```c
/* ❌ Obvious */
i++;  /* increment i */

/* ✅ Explains intent */
i++;  /* Move to next available slot */
```

### Implicit Casts
```c
/* ❌ Ambiguous */
void *ptr = buffer + offset;  /* What's the buffer element size? */

/* ✅ Explicit */
volatile uint8_t *ptr = (volatile uint8_t *)buffer + offset;
```

---

## File Locations

| Document | Location | Purpose |
|----------|----------|---------|
| CODE_STANDARDS.md | `.kiro/steering/` | Complete rules (read first) |
| FORMAT_AUDIT_REPORT.md | root | Compliance audit results |
| DEVELOPER_CHECKLIST.md | root | Pre-commit verification |
| .clang-format | root | Auto-formatting config |
| FORMATTING_APPLIED.md | `.kiro/steering/` | Workspace steering |
| QUICK_REFERENCE.md | root | This file |

---

## Tools

### Automatic Formatting
```bash
# Format a file
clang-format -style=file -i kernel/kboot.c

# Dry-run (no changes)
clang-format -style=file --dry-run kernel/kboot.c

# Check with error exit code
clang-format -style=file --dry-run -Werror kernel/kboot.c
```

### Manual Audits
```bash
# Check line lengths (C)
awk 'length > 100' kernel/kboot.c

# Check line lengths (assembly)
awk 'length > 80' kernel/*.S

# Check macro naming
grep '#define [a-z]' kernel/*.h | grep -v '__'

# Check function naming
grep 'static.*\b[A-Z][a-zA-Z0-9_]*(' kernel/*.c
```

---

## When in Doubt

1. **Read CODE_STANDARDS.md** - Most authoritative
2. **Check existing code** - Follow established patterns
3. **Ask in PR review** - Standards are here to help, not burden
4. **Run clang-format** - It handles 90% of cases

---

## Red Flags 🚩

- Line > 100 chars (C) or > 80 chars (assembly) = STOP
- Comments with typos/unclear meaning = Fix before commit
- No error return codes documented = Explain in comment
- Implicit pointer casts = Add explicit `(type *)` casts
- Macros with lowercase names = Rename to UPPER_CASE
- Complex logic with no comments = Add "why" explanation
- Inconsistent indentation = Run clang-format

---

## Green Flags ✅

- ✅ Code compiles with `-Wall -Wextra -Werror`
- ✅ All lines within limits
- ✅ Meaningful variable/macro names
- ✅ Comments explain intent, not implementation
- ✅ Error codes documented
- ✅ Explicit casts on pointer arithmetic
- ✅ No tabs (only spaces)

---

## Quick Start

### For Your First Contribution

1. `cat CODE_STANDARDS.md` (5 min read)
2. Format your code: `clang-format -style=file -i <file>`
3. Run checklist commands from DEVELOPER_CHECKLIST.md
4. Commit when everything passes

### For Code Review

1. Have DEVELOPER_CHECKLIST.md open
2. Run bash commands to audit patch
3. Verify "Code Review Checklist" items
4. Reference examples from CODE_STANDARDS.md

---

**Build Status**: ✅ Clean, 203K ELF, zero warnings  
**Compliance**: ✅ 95% (100% for critical files)  
**Version**: October 4, 2026
