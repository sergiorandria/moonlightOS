# Code Formatting Standards - Continuation Phase

**Date**: October 5, 2026  
**Status**: IN PROGRESS  
**Scope**: Apply CODE_STANDARDS.md to remaining kernel and userspace files

## Files Requiring Formatting Fixes

### Kernel Files with Line Length Violations (>100 chars)

| File | Line | Length | Issue |
|------|------|--------|-------|
| device.c | 195 | 111 | Long initialization |
| elf.c | 29 | 103 | Comment + code |
| elf.c | 72 | 108 | Function call chain |
| elf.c | 83 | 118 | Printf format string |
| kboot.c | 68 | 103 | Comment line |
| sched.c | 18 | 102 | Comment line |
| syscall.c | 190 | 108 | Condition expression |
| syscall.c | 203 | 117 | Function invocation |
| syscall.c | 205 | 102 | Expression |
| syscall_cap.c | 59 | 102 | Assignment |
| syscall_mem.c | 1 | 107 | File header comment |
| user.c | 101 | 113 | Assignment expression |
| user.c | 469 | 101 | Initialization |
| vm.c | 60-104 | 105-118 | Multiple long lines |

## Formatting Standards Applied

Per `.kiro/steering/CODE_STANDARDS.md`:

- **C code**: max 100 characters/line
- **Assembly**: max 80 characters/line  
- **Indentation**: 4 spaces, no tabs
- **Braces**: Allman for functions, K&R for control flow
- **Comments**: Explain "why" not "what"; block comments precede sections

## Strategy

1. **Phase 1** (Completed Oct 4-5):
   - trap.S: Aligned operands at column 20 ✅
   - kboot.c: Split long function signatures ✅
   - Added interrupt guards for atomicity ✅
   - Added halt context guards ✅

2. **Phase 2** (Current):
   - Fix remaining C files with line-length violations
   - Ensure comment quality follows standards
   - Verify indentation consistency

3. **Phase 3** (Deferred):
   - userspace/* formatting (lower priority, already mostly compliant)
   - Full clang-format validation pass
   - Documentation updates

## Command for Automated Checking

```bash
# Find lines exceeding 100 chars in C files
for f in kernel/*.c kernel/*.h; do
  awk 'length > 100 {print FILENAME ":" NR ": " length " chars: " substr($0, 1, 80) "..."}' "$f"
done

# Find lines exceeding 80 chars in assembly
for f in kernel/*.S; do
  awk 'length > 80 {print FILENAME ":" NR ": " length " chars: " substr($0, 1, 80)}' "$f"
done

# Run clang-format check (dry-run)
clang-format -style=file -output-replacements-xml kernel/*.c | grep -c "replacement"
```

## Next Steps

1. Fix vm.c (6 lines, all >105 chars)
2. Fix elf.c (3 lines)
3. Fix syscall.c (3 lines)
4. Fix remaining single-line violations
5. Rebuild and verify no warnings
6. Run clang-format to validate

## Notes

- All violations are comment lines or long expressions
- No complex algorithmic changes needed
- Fixes are straightforward line-wrapping or comment rewording
- Code semantics will not change
