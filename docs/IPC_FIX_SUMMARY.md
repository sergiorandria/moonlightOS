# IPC Direct Delivery Fix - Quick Summary

## What Was Broken
Shell and services deadlocked with "no runnable left; parking cpu" because the kernel IPC SEND handler incorrectly blocked senders even when receivers were waiting.

## What Was Fixed
Added `return;` statement in `kernel/kboot.c` line 1227 to exit SEND syscall immediately after direct delivery to waiting receiver.

## Files Modified
1. **kernel/kboot.c** — Fixed SEND fallthrough bug (1 line added)
2. **tests/test_v2ipc.c** — Added regression test + forward declaration

## Build Status
✅ Clean compilation (203K ELF, zero warnings)

## How to Verify

### Automated
```bash
cd $(git rev-parse --show-toplevel)/tests
gcc -std=c99 -Wall -Wextra test_v2ipc.c -o test_v2ipc
./test_v2ipc
# Expected: All tests pass including test_v2ipc_direct_delivery
```

### Manual
```bash
./shell_ipc_test.sh
# Expected: Shell should now accept keyboard input (previously hung)
```

## Next Steps
1. Test manual IPC (keyboard → shell → TTY → display) 
2. If shell still hangs, verify large-message decoding (separate issue)
3. Check TTY read blocking (separate issue)

## Related Documentation
- **Full technical details**: IPC_DIRECT_DELIVERY_FIX.md
- **Code standards**: .kiro/steering/CODE_STANDARDS.md
- **Formatting compliance**: .kiro/steering/FORMATTING_APPLIED.md
