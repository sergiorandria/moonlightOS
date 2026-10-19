# BusyBox File-Utils Compat Phase 1 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make moonsh file applets match BusyBox 1_36_stable behavior while splitting them into a modular header.

**Architecture:** Keep the shell engine in `userspace/sh/shell_core.h`; move file applets verbatim into `userspace/sh/applets/shell_file.h`, then upgrade flags/errors per applet using upstream BusyBox patterns (option bitmask + precedence, scan-vs-display, continue-on-error with accumulated exit code).

**Tech Stack:** C (freestanding rv64 + host `gcc`), in-shell ramfs (`userspace/sh/shell_vfs.h`), host test `tests/test_moonsh_busybox.c`.

**Spec:** `docs/superpowers/specs/2026-10-06-busybox-fileutils-design.md`

## Global Constraints

- Ground truth is BusyBox `1_36_stable` (not GNU, not POSIX-minimal); cite upstream file per applet and note deliberate deviations.
- Phase 1 touches file utils only: `ls, cat, touch, write, rm, cp, mv, mkdir, rmdir, head, tail, wc, stat, find, tee`.
- No IPC / VFS-server / spawn changes; everything stays a `static inline int cmd_X(int argc, char **argv)` builtin returning exit code.
- `userspace/sh/applets/shell_file.h` is included only via `userspace/sh/shell_core.h`; no duplicate symbols.
- Exit codes: `0` success, `1` runtime/partial failure, `2` usage error; `$?` reflects it.
- Single `sh_puts` sink (no stderr split yet); exact BusyBox error substrings from spec Sec 4.

## Review Focus

- Multi-path with one missing entry still prints the others and returns 1 (e.g. `ls /etc /nope`, `cat a b`).
- `ls -d` cancels `-R`; `-C/-x/-l/-1` last-wins precedence per `ls.c` (reasonable person expects no double-format output).
- Bare `cat` / `cat -` reads pipe stdin (`sh_stdin_data`), not `usage:` error.
- `cat -b` numbers only non-blank lines and overrides `-n`; `-s` squeezes repeats.
- `rm -r` on ramfs never follows `.`/`..` into parent wipes; `mkdir -p` creates intermediates.

---

### Task 1: Modular split (no behavior change)

**Files:**
- Create: `userspace/sh/applets/shell_file.h`
- Modify: `userspace/sh/shell_core.h:620-1250` (approx file-applet block + builtin table includes)
- Test: `tests/test_moonsh_busybox.c` (unchanged, must stay green)

**Interfaces:**
- Consumes: `shell_vfs.h: vfs_resolve_path, vfs_find, vfs_read_file, vfs_nodes`, engine `sh_puts/sh_putc/sh_print_*`, `sh_stdin_data/len`.
- Produces: `shell_file.h` exporting same `cmd_ls, cmd_cat, cmd_touch, cmd_rm, cmd_cp, cmd_mv, cmd_mkdir, cmd_rmdir, cmd_head, cmd_tail, cmd_wc, cmd_stat, cmd_find, cmd_tee` signatures for Task 2+.

- [ ] **Step 1: Write the failing test (compile gate)**

Add to a temp check (do not change existing asserts yet): compile must fail if `shell_file.h` is missing, i.e. assert `shell_core.h` includes it.

Run: `gcc -Wall -Wextra -o /tmp/test_moonsh_busybox tests/test_moonsh_busybox.c && /tmp/test_moonsh_busybox 2>&1 | tail -3`
Expected: PASS today (baseline before move).

- [ ] **Step 2: Move file applets verbatim into `applets/shell_file.h`**

Move `cmd_ls, cmd_cat, cmd_touch, cmd_write(keep as-is moonsh ext), cmd_rm, cmd_cp, cmd_mv, cmd_mkdir, cmd_rmdir, cmd_head, cmd_tail, cmd_wc, cmd_stat, cmd_find, cmd_tee` with include guard `SHELL_FILE_H`, includes `shell_vfs.h` only; `shell_core.h` includes it and keeps single `shell_builtins[]` table unchanged.

- [ ] **Step 3: Run full suite**

Run: `gcc -Wall -Wextra -o /tmp/test_moonsh_busybox tests/test_moonsh_busybox.c && /tmp/test_moonsh_busybox 2>&1 | tail -3`
Expected: `>>> ALL MOONSH BUSYBOX TESTS PASSED SUCCESSFULLY! <<<`

- [ ] **Step 4: Commit**

```bash
git add userspace/sh/applets/shell_file.h userspace/sh/shell_core.h
git commit -m "refactor: split file applets into shell_file.h (no behavior change)"
```

### Task 2: Shared compat helpers + error/exit uniformity

**Files:**
- Modify: `userspace/sh/applets/shell_file.h` (add `sh_file_error`, option helpers, `help` text updates)
- Test: `tests/test_moonsh_busybox.c` (add error-text + `$?` checks)

**Interfaces:**
- Consumes: Task 1 `shell_file.h` layout.
- Produces: `static inline void sh_file_error(const char *prog, const char *path, const char *msg)` + `sh_unknown_opt(prog, char opt)` returning 2 for all later tasks.

- [ ] **Step 1: Write failing tests**

```c
run_check("ls /nope", "ls: cannot access '/nope'");
shell_exec_line("ls /nope"); run_check("echo $?", "1");
run_check("cat /nope", "cat: /nope: No such file or directory");
run_check("ls -z /", "invalid option");
```

Run: `gcc -Wall -Wextra -o /tmp/test_moonsh_busybox tests/test_moonsh_busybox.c && /tmp/test_moonsh_busybox`
Expected: FAIL (wrong/old strings, no `invalid option --` path).

- [ ] **Step 2: Implement helpers + wire into `ls/cat/rm/cp/mv/mkdir` error paths**

`sh_file_error` prints `prog: ... 'path': msg` via `sh_puts`; unknown-option path prints `prog: invalid option -- 'x'` + usage line and returns 2. Cite `libbb/bb_simple_perror_msg` pattern in comment.

- [ ] **Step 3: Run tests**

Run same command as Step 1.
Expected: new checks PASS + all old checks PASS.

- [ ] **Step 4: Commit**

```bash
git add userspace/sh/applets/shell_file.h tests/test_moonsh_busybox.c
git commit -m "feat: uniform file-applet errors and exit codes (busybox text)"
```

### Task 3: `ls` compat (BusyBox `coreutils/ls.c`)

**Files:**
- Modify: `userspace/sh/applets/shell_file.h: cmd_ls`
- Test: `tests/test_moonsh_busybox.c`

**Interfaces:**
- Consumes: Task 2 helpers.
- Produces: `cmd_ls` with bitmask options + precedence for Task 6 regression.

- [ ] **Step 1: Write failing tests**

```c
run_check("ls -A /", "etc/");
run_check("ls -d /etc", "/etc");
run_check("ls -1 /etc", "os-release");
run_check("ls /etc /nope", "os-release"); // plus $? == 1
run_check("ls -R /", "etc/");
run_check("ls -dR /etc", "/etc");
```

Run same `gcc ... && /tmp/test_moonsh_busybox`; Expected FAIL (missing `-A/-d/-1/-R`, single-path only).

- [ ] **Step 2: Implement `cmd_ls` bitmask + precedence in `shell_file.h`**

Signature unchanged. Behavior per spec Sec 3 + `ls.c`: parse combined shorts into bitmask, resolve `-d` cancels `-R`, `-C/-x/-l/-1` last-wins, multi-path loop with `my_stat`-style single `vfs_find` per entry, `splitdnarray`-style file-then-dir display, `SPLIT_SUBDIR` skips `.`/`..`, per-path continue-on-error accumulating return. Comment cites `ls.c: ls_options / splitdnarray / scan_one_dir`.

- [ ] **Step 3: Run tests**

Same command; Expected PASS including old `ls`, `ls -l /etc` cases.

- [ ] **Step 4: Commit**

```bash
git add userspace/sh/applets/shell_file.h tests/test_moonsh_busybox.c
git commit -m "feat: ls busybox compat (-A/-d/-1/-R, multi-path)"
```

### Task 4: `cat` compat (BusyBox `coreutils/cat.c`)

**Files:**
- Modify: `userspace/sh/applets/shell_file.h: cmd_cat`
- Test: `tests/test_moonsh_busybox.c`

**Interfaces:**
- Consumes: Task 2 helpers (`print_numbered_lines`-equivalent).
- Produces: numbering helper reusable by `head` edge cases if needed.

- [ ] **Step 1: Write failing tests**

```c
run_exact("echo a\\n\\nb | cat -b", "     1\ta\n\n     2\tb\n");
run_check("echo a\\n\\na | cat -s", "a\n");
run_check("cat /etc/version /nope", "0.3.0"); // plus $? == 1
```

Run same command; Expected FAIL.

- [ ] **Step 2: Implement `cmd_cat` in `shell_file.h`**

`-n/-b/-s/-E` (`-b` overrides `-n` on blanks, `-E` shows `$`, `-s` squeezes), `number_state {width=6,start=1,inc=1,sep="\t"}` equivalent, default stdin when `argc==1` or path `-` (use `sh_stdin_data`), multi-file loop with continue-on-error. Comment cites `cat.c: catv() / print_numbered_lines / open_or_warn_stdin`.

- [ ] **Step 3: Run tests**

Same command; Expected PASS.

- [ ] **Step 4: Commit**

```bash
git add userspace/sh/applets/shell_file.h tests/test_moonsh_busybox.c
git commit -m "feat: cat busybox compat (-b/-s/-E, stdin, multi-file)"
```

### Task 5: `head`/`tail`/`wc` compat

**Files:**
- Modify: `userspace/sh/applets/shell_file.h: cmd_head, cmd_tail, cmd_wc`
- Test: `tests/test_moonsh_busybox.c`

**Interfaces:**
- Consumes: Tasks 2, 4 (stdin + error helpers).
- Produces: POSIX/BusyBox `-n/-c`, `tail +n`, `wc total` semantics.

- [ ] **Step 1: Write failing tests**

```c
run_exact("seq 1 5 | head -c 3", "1\n2");
run_exact("seq 1 5 | tail -n +3", "3\n4\n5\n");
run_check("wc /etc/version /etc/hostname", "total");
```

Run same command; Expected FAIL.

- [ ] **Step 2: Implement in `shell_file.h`**

`head/tail` support `-n N`, `-c N`, `tail +n` from-line; `wc` supports `-l/-w/-c/-L`, multi-file + `total`, stdin path. Continue-on-error.

- [ ] **Step 3: Run tests**

Same command; Expected PASS.

- [ ] **Step 4: Commit**

```bash
git add userspace/sh/applets/shell_file.h tests/test_moonsh_busybox.c
git commit -m "feat: head/tail/wc busybox compat"
```

### Task 6: `cp/mv/rm/mkdir/rmdir/touch/stat/find/tee` + full gate

**Files:**
- Modify: `userspace/sh/applets/shell_file.h`, `tests/test_moonsh_busybox.c`
- Test: full suite + `make -C kernel` untouched check

**Interfaces:**
- Consumes: Tasks 1-5.
- Produces: Phase 1 complete; ELF ABI interface note updated if deviations found.

- [ ] **Step 1: Write failing tests**

```c
shell_exec_line("mkdir -p /a/b/c"); run_check("ls /a/b", "c/");
shell_exec_line("touch -c /nope"); run_check("ls /", "etc/");
run_check("stat -c %n test", "test");
run_check("find /etc -name os*", "os-release");
```

Run same command; Expected FAIL.

- [ ] **Step 2: Implement remaining flags**

`touch -c`, `cp -f/-i/-r/-R`, `mv -f/-i`, `rm -f/-i/-r/-R` (decline-without-tty + `-f` override per spec risk), `mkdir -p`, `rmdir -p` best-effort, `stat -c`, `find -name/-type/-maxdepth`, `tee -a`. Cite `cp.c/mv.c/rm.c` continue-on-error patterns in comments.

- [ ] **Step 3: Run full verification**

Run: `gcc -Wall -Wextra -o /tmp/test_moonsh_busybox tests/test_moonsh_busybox.c && /tmp/test_moonsh_busybox 2>&1 | tail -3`
Expected: ALL PASS. Then: `make -C kernel 2>&1 | tail -2` Expected: build OK (no kernel change).

- [ ] **Step 4: Commit**

```bash
git add userspace/sh/applets/shell_file.h tests/test_moonsh_busybox.c
git commit -m "feat: file-utils phase 1 complete (cp/mv/rm/mkdir/stat/find/tee)"
```
