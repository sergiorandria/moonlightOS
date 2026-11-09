# MoonlightOS — Production-Grade Microkernel + Qubes-Style Isolation Plan

Goal: turn the current MoonlightOS microkernel (RISC-V + CHERI, userspace
servers/drivers, Isabelle proofs) into a production-grade system that isolates
workloads the way Qubes OS does — security by compartmentalization — but built
on a capability microkernel instead of Xen/Linux, so the TCB stays small and
mechanically checked.

Status: PLAN (no code). Each stage ends with exit criteria: demo + tests +
proof deltas. Nothing here is claimed as built; existing assets are marked
`[HAVE]` with their tree paths, everything else is `[TODO]`.

## 0. What "like Qubes" means here (and what it doesn't)

Qubes OS in one paragraph: the machine runs a set of mutually distrustful
domains ("qubes"). There is no general-purpose OS with ambient authority;
`dom0`/AdminVM only administers, never runs user workloads or networking.
Each qube gets the devices, network paths, and data it needs and nothing else.
A typed RPC layer (`qrexec`) with an explicit policy engine mediates every
cross-domain action (open URL in another qube, copy/paste, file transfer).
Persistence is split: read-only TemplateVM roots + per-qube private overlays;
DisposableVMs boot clean every time. GUI, audio, USB, and networking are each
isolated behind dedicated service qubes with untrusted-input parsers.

Non-goals (deliberate): running Linux guests (no binary compat layer),
paravirtualized Windows, seamless GUI windows in v1 (start with explicit
qube-tagged switching), live migration, SMP guests (hart-per-qube first).

## 1. Starting assets [HAVE]

- Microkernel: 8 syscalls, 11 cap types, TCB ~3.5k LOC (`kernel/src/`,
  `docs/ARCHITECTURE.md`).
- Userspace servers: `mem_server`, `sched_server` (EDF), `vfs_server`
  (per-client FD tables, `FS_Verification.thy`), `sh/moonsh`.
- Drivers (capability-isolated, kernel-validated DMA windows, micro-reboot,
  host tests + freestanding rv64 `-Werror` gate in `tools/verify.sh [1b/1c]`):
  `virtio_net` (+TX/RX queues), `block` (virtio-blk), `vga` text,
  `uart`, `plic`, `timer` (CLINT), `rtc`, `power` (`userspace/drivers/`).
- Proven properties: CHERI monotonicity, cache coloring, kernel-validated
  DMA confinement (R1.4; no IOMMU in the shipped system), EDF/partition
  isolation (`kernel/isabelle/`, 11/14 theorems).
- Measured boot scaffolding: `boot/dice.c` (see `PLAN.md` 1.1 — must be
  wired before it counts), reproducible build (`docs/REPRODUCIBLE.md`).
- Target: QEMU `riscv64`/`riscv64cheristd`, `-M virt`.

## 2. Threat model delta (extends `docs/THREAT_MODEL.md`)

New adversaries beyond A1–A4:

| ID | Capability | Mitigation (stage) |
|---|---|---|
| Q1 | Compromised NetVM sniffs/redirects all traffic | FirewallVM as separate qube, no NetVM→AppVM path except via firewall; net driver's DMA confined to the NetVM's kernel-validated window (S3) |
| Q2 | Compromised USB device attacks stack (BadUSB) | USBVM owns the controller; only typed device-events cross to AdminVM (S3) |
| Q3 | Malicious qube escapes via hypervisor/VM boundary | H-ext two-stage translation + PMP + CHERI; escape requires breaking the capability derivation chain, covered by confinement proof (S1/S6) |
| Q4 | Cross-qube GUI spoofing (fake password prompt) | Trusted window chrome rendered by AdminVM/GUIVM from unforgeable qube labels; clients draw into bounded Frame caps only (S4) |
| Q5 | Clipboard/file-transfer exfiltration or comprimise | qrexec-equivalent policy engine: default-deny, per-pair rules, user confirmation for cross-label flows (S2) |
| Q6 | Persistent malware in a qube | Template roots read-only + verified at update; Disposables boot clean; per-qube overlay wipe on demand (S5) |
| Q7 | Evil-maid / boot tampering | DICE measured boot + sealed storage; attestation before releasing vault keys (S7) |

## 3. Qube taxonomy (target steady state)

```
vault (no net, sealed keys) ──policy──> work ──> firewall ──> net ──> wire
personal ──> firewall ──> net            usb ──policy──> AdminVM
disp1234 (disposable, overlay tmpfs)     templates (read-only roots)
AdminVM (no net, no user apps: policy + GUI chrome + updater only)
```

- `vault`: GPG/SSH keys, password store. No network cap, no clipboard-out
  without confirmation. Sealed storage bound to DICE measurement.
- `net`: owns `virtio_net` driver + NIC DMA window. Only peer: FirewallVM.
- `firewall`: owns filtering policy (nftables-equivalent ruleset as data,
  reviewable). Only peers: AppVMs in, NetVM out.
- `usb`: owns USB controller (needs USB HCI driver — new, S3). Exports
  per-device attach decisions, never raw URBs, to AdminVM.
- `work` / `personal`: AppVMs. Template root (ro) + private overlay (rw).
- `dispNNNN`: DisposableVMs. Overlay in RAM, destroyed on close.
- `templates`: read-only roots, updated atomically, hash-pinned.
- `AdminVM`: policy engine, GUI chrome, updater client. No user parsers.

Labeling: every qube has an immutable label (name + color + trust level)
minted at creation by AdminVM; the label travels on every IPC (like
`ipc_msg_t.sender_tcb` today) and is rendered by trusted chrome.

## 4. Mechanism map (Qubes concept → Moonlight implementation)

| Qubes mechanism | Moonlight implementation | State |
|---|---|---|
| Xen VM boundary | H-ext two-stage `satp` + per-qube VSpace + PMP + CHERI bounds per thread | [TODO] S1-deferred (VSpace+cap isolation shipped instead; see S1 BUILT note in §11) |
| dom0 | AdminVM (U-mode server, no ambient caps) | [HAVE] S2: `userspace/adminvm/v2_main.c` |
| qrexec + policy | `qrexec_server`: typed RPC over Endpoints, policy table, confirm path | [HAVE] S2: `userspace/qrexec_server/v2_main.c`; staged, not booted (S9/R4.4). Live T_CALL legs BUILT 2026-09-24 are historical; their boot markers (`QREXEC: admin registered` + `VAULT: live ok` + `AUD: deny rpc=2`) are retired. Routing lives in `userspace/include/services/topology.h`, host-pinned by `tests/test_topology.c` + `tests/test_v2ipc.c` |
| NetVM/FirewallVM split | `net` qube (`userspace/net/v2_main.c` → `userspace/build/net.elf`, initrd 4, thread 6, qube 5) + `firewall` filter server (`userspace/firewall/fw.h` + `userspace/firewall/v2_main.c` → `userspace/build/firewall.elf`, initrd 3, thread 5, qube 4); host tests `tests/test_netfw.c` + `tests/test_qargs.c`; proofs `kernel/isabelle/Qubes_C.thy` | [HAVE] S3 (USB HCI still TODO) |
| Encrypted storage | `cryptblk` qube (blk MMIO+IRQ, sector AEAD, `/dev/blk0` ciphertext + `/` plaintext views: `userspace/cryptblk/v2_main.c` → `userspace/build/cryptblk.elf`, initrd 9, thread 9, qube 7) + `vault` qube (KEKs/VMK, per-label slot release: `userspace/vault/v2_main.c` → `userspace/build/vault.elf`, initrd 8, thread 8, qube 6); crypto `userspace/crypt/`; host tests `tests/test_aead.c` + `tests/test_crypt.c`; proofs `kernel/isabelle/Qubes_D.thy` | [HAVE] FDE (templates/overlays/disposables/updates/backup stay TODO) |
| USBVM | `usb` qube + new USB HCI driver (bulk-only first, no isochronous) | [TODO] S3 |
| GUI domain | `gui` server (`userspace/gui/gui_hw.c` → `userspace/build/gui.elf`, initrd 10, thread 10, qube 0; terminal FILL 6 + WM tags 7–13, R_OK 0/R_DENY -1; host tests `tests/test_gui.c` + `tests/test_compositor.c`; proofs `max_eps = 11` + `pci_scan_covers`-family in `kernel/isabelle/V2_C.thy`) | [HAVE] S4a–S4e display stack: bochs bind + terminal/window surfaces + desktop shell; S4d BUILT 2026-11-08 (4 MB tid-10-only arena: 800×600 terminal + 4×400×300 client surfaces, server-painted chrome, z-ordered damage-tracked present; markers `GUI: desktop ready` / `GUI: composed ok`); S4e BUILT 2026-11-09 (Luna taskbar/Start menu, title drag + Close/minimize, server-owned System/Help panels, desktop icon, three wallpaper skins, `WM_TITLE` 13); input markers `INPUT: kbd found` / `INPUT: mouse found` + `GUI: keyboard ready` / `GUI: mouse ready` / `GUI: serial input ready`; qube 0 by boot placement (`QUBE_GUI` reserved, no owner row, no QX grant); per-qube clients/focus/clipboard stay [TODO] |
| TemplateVM + overlays | `vfs_server` extensions: ro root caps + per-qube rw overlay, COW | [TODO] S5 |
| DisposableVMs | `mem_server` overlay-from-template + destroy-on-close | [TODO] S5 |
| Updates | atomic template swap + hash pin + rollback slot | [TODO] S5 |
| Backup | encrypted qube-export via vault-held keys | [TODO] S5 |
| AEM / boot trust | DICE (`boot/dice.c` wired) + sealed storage | [TODO] S7 |

## 5. IPC policy engine (`qrexec_server`, S2 — the load-bearing piece)

Everything cross-qube goes through typed RPC; raw IPC between qubes is
denied by default. Policy table lives in AdminVM-owned memory, entries:

```
<src-label> <dst-label> <rpc-name> <action> [confirm-text]
work        vault       keys.sign  ask      "work wants a signature"
*           *           clipboard  deny
usb         AdminVM     device.attach ask   "attach USB device?"
```

- RPC descriptors are data: name, schema (typed args, max lengths —
  adversarial-length tests from day one, cf. `V2_DESIGN.md` §4).
- Each call carries caller label (kernel-stamped, unforgeable).
- `ask` suspends the call and raises a trusted prompt in AdminVM chrome;
  the answer resumes or kills the call. No TOCTOU: args are copied at call
  time and hashed; the prompt shows the hash.
- Audit log: append-only, per-qube ring, exportable to vault.
- Unit tests: policy matrix (allow/ask/deny × label pairs), malformed
  lengths, caller-spoof attempts (must fail: label is kernel-stamped).

## 6. Device isolation rules (apply to every driver, S1–S3)

1. One driver, one qube: a driver compartment holds caps for exactly one
   device class instance (extends the current per-driver DMA windows).
2. DMA only inside the qube's kernel-validated DMA window (the kernel
   re-checks every submitted `(vpn,off)` on enqueue; a future hardware
   IOMMU would enforce the same window in the SMMU — already the
   `virtio_net`/`block` pattern; new drivers copy it).
3. IRQs terminate in the owning qube via PLIC (`plic.c` bindings); cross-qube
   signaling is Notification badges, never shared MMIO.
4. MMIO caps are exact-bounds (`cheri_bounds_set` pattern); `init` refuses
   unvalidated devices (already the `__riscv` probe rule).
5. New drivers needed: USB HCI (bulk-only), GUI framebuffer multiplexer
   (extends `vga.c` pattern: per-qube surfaces), virtio-console or GUI
   input routing for qube-tagged keyboard focus (extends `kbd.c` + `plic`).

## 7. Storage model (S5, extends `vfs_server`)

- FDE BUILT 2026-09-24 (S5-storage partial — full-disk encryption now,
  templates/overlays below still TODO): every disk byte is ciphertext
  (ChaCha20-Poly1305 per 4 KiB sector under a volume key,
  `userspace/crypt/`); per-qube keyslots (≤8, LUKS-like header) released
  by label only (`vault` qube, `T_KEY`-by-grant handoff); `cryptblk`
  serves raw ciphertext on `/dev/blk0` (label-independent) and plaintext
  under `/home/<own-label>` post-unlock. Proofs `Qubes_D.thy`
  (slot-release-only-to-label, ciphertext-view label-independence,
  no-ambient-decrypt). Honest limits: KDF-only stolen-disk gate, no
  rollback protection, test-grade DRBG, plaintext filenames, no
  re-encryption on revoke, no journaling (fail-closed `EIO`). Details +
  markers in `V2_DESIGN.md` §9 FDE entry.
- Template root: read-only Frame caps, content-hash pinned at update time.
- Private overlay: per-qube read-write, copy-on-write against the template.
- DisposableVM: overlay is RAM-only, destroyed with the qube; nothing persists.
- Update transaction: download → verify hash → stage slot B → atomic flip →
  keep slot A as rollback. A failed flip boots A and reports.
- Vault files: encrypted at rest with DICE-sealed keys; keys never leave vault.
- `FS_Verification.thy` extensions: overlay isolation (no qube reads
  another's overlay), ro-root immutability, atomic-flip correctness.

## 8. Network model (S3)

- `net` qube: only code with the NIC MMIO + DMA window. No policy
  exceptions, no direct AppVM path.
- `firewall` qube: declarative ruleset (default-deny outbound, DNS pinned,
  per-qube egress profiles). Ruleset is versioned data, diffable, auditable.
- Inter-qube networking: denied by default; explicit `netvm-link` policy
  entries create point-to-point channels via `qrexec_server`, never L2.
- Tests: leak tests (AppVM packet must egress only via firewall rules),
  firewall unit matrix, NetVM-compromise containment (attacker in NetVM
  sees ciphertext/metadata only — vault/work plaintext never traverses).

## 9. GUI isolation (S4)

- Each qube renders into its own Frame-capped surface; out-of-bounds traps.
- Trusted chrome (label, color border, focus indicator) is drawn ONLY by
  AdminVM/gui-server — clients cannot address chrome pixels (separate caps).
- Input focus is explicit: keystrokes go to the focused qube; focus switches
  only via a secure attention gesture routed through AdminVM (no qube can
  steal focus programmatically).
- Clipboard is a qrexec RPC (`clipboard.copy dst`), default-deny across
  labels, `ask` with content preview for vault-out flows.
- v1 scope: full-screen qube switching with trusted top bar (no seamless
  windows); seamless is explicitly post-1.0.

## 10. Boot, update, recovery (S7)

1. DICE measured boot first (`PLAN.md` 1.1 must close: wire `dice.c`,
   implement `sha256`, `PROVIDE(expected_hash)`, call from `kernel_boot`).
2. Sealed storage: vault keys bound to the measurement; re-measure on
   update, re-seal as part of the atomic-flip transaction (S5).
3. Recovery: slot-A rollback boots without network; AdminVM shows measured
   vs expected hashes for user verification.
4. Reproducible builds stay green (`docs/REPRODUCIBLE.md`): every release
   artifact hash-pinned, `verify.sh` asserts.

## 11. Staged roadmap (each stage: code + host tests + QEMU demo + proof delta)

- **S0 — Spec + policy model.** Isabelle: qube labels, allow/ask/deny
  semantics, confinement over labels (anti-vacuity rules from `V2_DESIGN.md`
  §6 apply). *Demo:* host simulator runs a 3-qube policy matrix.
  - BUILT 2026-09-12: `kernel/isabelle/Qubes_A.thy` (session `V2`,
    `isabelle build` clean, 0 axioms, 0 `sorry`, 35 lemmas). State =
    qube-label list + policy table (first-match-wins, default-deny) +
    bounded pending-ask queue + append-only audit; transitions
    `q_create/q_call/q_decide/q_destroy` (all total: full queues fail
    closed, bad indices no-ops). Theorems: deny-closed, default-deny,
    ask-suspends, ask-no-bypass, allow-only-by-rule, decide-approves,
    bad-index no-op, destroy-denies-inflight; uniqueness/boundedness
    preservation across all 4 transitions; mutant witnesses for all 3
    invariants; `eval` lemmas pinning the work/vault/net demo matrix
    (fetch allowed, vault→net denied, sign suspended then approved/denied).
    Gated by `verify.sh [2b/2c]` anti-vacuity checks like the other
    v2 theories.
- **S1 — H-ext isolation core.** Two-stage translation, per-qube VSpace,
  qube-create/destroy syscalls or Invoke ops, label stamping on IPC.
  *Theorem:* authority confinement over qube labels. *Demo:* two qubes,
  cross-read faults, contained.
  - BUILT 2026-09-19 (H-ext deferred, VSpace+cap isolation shipped):
    `kernel/qube.h` (labels, `V2_RIGHT_QX=0x8UL`, `V2_INV_QCREATE=14`/
    `V2_INV_QDESTROY=15`, `qube_raw_ok` gate, ask/audit ops) +
    `kernel/kboot.c` wiring (`qube_of[]`, SEND/RECV gate fail-closed
    with `QUB: xread denied`, QCREATE/QDESTROY, RECV stamp
    `(a0=nw,a1=sender,a2=qube,a3=ovf)`); NTHREADS 4→6.
    Host tests `tests/test_qlabels.c` + `tests/test_qube_policy.c`
    (`verify.sh [1f]`). The former boot markers (`QUB: qube0 qube1
    up`, `QUB: xread denied`) are retired with the staged qube demo;
    the gate logic stays host/Isabelle-pinned. Proofs: `Qubes_B.thy` (`raw_ok_same/cross`,
    `c_q_call_refines`, `c_q_destroy_refines`, preservation + mutants,
    C(8)-vs-spec(16) strictness pin (`mutant_b_c9_bad` +
    `mutant_b_c9_spec_ok`).
- **S2 — qrexec + AdminVM.** Policy engine, ask/confirm path, audit log,
  label chrome hooks. *Demo:* work→vault sign with prompt; denied
  clipboard exfil test.
  - BUILT 2026-09-19: `userspace/qrexec_server/v2_main.c` (boot policy
    work→vault `keys.sign` ask / `clipboard` deny, T_CALL/T_DECIDE broker
    path, `QREXEC:`/`AUD:` transcript) + `userspace/adminvm/v2_main.c`
    (HELLO-register, T_ASK prompt display, T_DECIDE verdict; deny by
    default — no GETC in the UABI, so T_DECIDE carries byte 0), packed
    as initrd indexes 1–2 before staging (S9/R4.4;
    `userspace/STAGING.md`; `v2_user.ld` `ALIGN(4096)` fix for the
    second LOAD). The former boot markers (`QREXEC: ask/allow/deny`,
    `AUD: 3 entries`) are retired; semantics stay pinned by
    `c_decide_eq` (`Qubes_B.thy`). Demo RPCs are arg-less (T_DECIDE
    forwards zeros).
  - Live T_CALL→ASK→DECIDE→DELIVER BUILT 2026-09-24 (deferred-A;
    historical now that the services are staged, S9/R4.4):
    per-thread EPs (`V2_NEP 10`, `eps[]`, RECV-own-EP rule,
    `kernel/kboot.c`; host tests `tests/test_v2ipc.c`; proofs
    `ep_separation_send` / `ep_separation_recv` + `no_cross_deliver`
    in `V2_C.thy`); broker routing now lives in
    `userspace/include/services/topology.h` (`ml_svc_of_qube` /
    `ml_rpc_qube`, checked by `tests/test_topology.c`) with the
    collapsed-dst `QREXEC_QUBE` retired; the thread-A SEND+RECV legs,
    their grants, and the `QREXEC: admin registered` / `VAULT: live
    ok` / `AUD: deny rpc=2` smoke markers were removed with the boot
    demo. Refinements + closed holes (EP0 misdelivery, dead admin
    registration, collapsed-dst misrouting) + B/C/D remainder stay in
    `V2_DESIGN.md` §9 deferred-A entry.
- **S3 — Net/firewall/USB split.** `net` qube (existing driver), `firewall`
  filter server, USB HCI driver + `usb` qube. *Demo:* AppVM web fetch
  through the chain; USB attach prompt.
  - BUILT 2026-09-20 (net/firewall; USB HCI + `usb` qube stay `[TODO]`):
    `userspace/firewall/fw.h` + `userspace/firewall/v2_main.c` →
    `userspace/build/firewall.elf` (initrd 3, thread 5, qube 4) and
    `userspace/net/v2_main.c` → `userspace/build/net.elf` (initrd 4,
    thread 6, qube 5) are explicit build targets, staged and not in
    the boot image (S9/R4.4; `userspace/STAGING.md`); NTHREADS 6→8 at
    the `V2_CAP_THREADS` cap bound.
    Host tests `tests/test_qargs.c` + `tests/test_netfw.c` (`verify.sh
    [1f]`); the former smoke markers (`NETQ: labels ok`, `FW:
    allow/deny/up`, `NET: up`, `LEAK: denied`, `SPOOF: ignored`,
    `AUD:`, `NET: link up/tx ok/irq ok`) are retired with the staged
    services. The kernel device-probe marker `DEVMMIO: owner pages
    distinct` still prints at boot. Proofs `kernel/isabelle/Qubes_C.thy` (69 lemmas:
    `packet_integrity`, `deliver_allow_pins`, `net_trust_deliver`,
    `fw_default_deny_nomatch`, `mmio_tid6_only`, `irq_of_index_valid`,
    `c_decide_args_eq`; hash reasoning over the `pkt_hash` byte-sum
    stand-in, not FNV-1a). Net reach is one page tid-6-only (R1.2: slot 0
    of the tid-6 window holds the kernel-discovered transport); the IRQ is
    scanned by the kernel 1..8 (never hardcoded); S2 deferred (c) closed
    (`v2_qask_t`
    arg0/arg1, `T_DECIDE` re-attaches). Refinements + deferred list in
    `V2_DESIGN.md` §9 S3 entry.
- **S4 — GUI isolation (partial: S4a BUILT 2026-09-25, S4b pilot BUILT 2026-10-02, S4c input BUILT 2026-10-04, S4d compositor BUILT 2026-11-08).**
  Target: surfaces, trusted chrome, focus gesture, clipboard RPC.
  *Demo:* two qubes, spoofed prompt visibly untrusted (not built).
  - S4a BUILT (bring-up): `userspace/gui/rect.h` + `pci.h`
    (800×600×4 geometry, `rect_off`/`rect_fill_ok`, `pci_cfg_off`/
    `pci_bar_ok`, bochs 0x1234/0x1111 from QEMU source) +
    `userspace/gui/gui_hw.c` (L1 server: bus-0 ECAM scan, bochs bind,
    LFB-leaf paint, FILL loop on EP10) + thread-A 4 FILL legs
    (`kernel/user.c`, retired by the S4d demo) + boot wiring
    (`kernel/kboot.c`: tid 10 / qube 0 / EP10, `l1_t[10][6]`/`[7]`
    leaves, no QX grant — the thread-0 client shares qube 0; bump set
    11/11/9).
    Host test `tests/test_gui.c` (`verify.sh [1f]`); the S4a
    `GUI: up` / `GUI: fill ok` markers were retired by S4d, which
    gates `GUI: desktop ready` / `GUI: composed ok` (`verify.sh
    [4/4]`); proofs `max_eps = 11` + `ep_separation_send`/
    `ep_separation_recv` + `pci_scan_covers`-family
    (`kernel/isabelle/V2_C.thy`, 0 sorry, 0 axioms); svc/rpc tables
    unchanged. Layers L0 (kernel maps only) / L1 (server binds+serves)
    / L2 (thread-0 client, no hw touch) / L3+ (per-qube client ELFs
    still TODO); invariants: one hw path (tid-10-only), addressed IPC
    only, least privilege per layer. Refinements + honest remainder
    in `V2_DESIGN.md` §9 S4 entry.
  - S4b pilot BUILT 2026-10-02 (server-owned surfaces 4x40x30 on EP10,
    tags SURF_CREATE 7 / SURF_DESTROY 8 / COMPOSE 9 alongside FILL 6,
    replies R_OK 0 / R_DENY -1, 20px server-painted chrome, pilot legs
    CREATE/FILL/COMPOSE in `kernel/user.c`, marker `GUI: composed ok`
    in `verify.sh [4/4]`; tag pins + `max_eps = 11` unchanged in
    `kernel/isabelle/V2_C.thy`, 0 sorry, 0 axioms; no-bump: no
    NTHREADS/V2_NEP/frames/slots change). Superseded by S4d: the
    surfaces are now 400×300 clients in the 4 MB arena, and tags
    10/11/12 add client WM_FILL/WM_TEXT/WM_RAISE.
  - S4c input BUILT 2026-10-04 (virtio-keyboard/mouse → single-qube
    console: `l1_t[10][9]`/`[10]` tid-10-only leaves,
    `KBD_IRQ_BIT 0x4`/`MOUSE_IRQ_BIT 0x8`, WAIT-driven
    poll-only-when-notified loop, KATs `tests/test_input.c`, pins
    `ipc_s4c_*`/`input_*` in `V2_C.thy`; kernel device-probe markers
    `INPUT: kbd found` / `INPUT: mouse found` and userspace readiness
    `GUI: keyboard ready` / `GUI: mouse ready` / `GUI: serial input
    ready` in `verify.sh [4/4]`; burst-typing race PARKED as known
    issue, wake path canary-verified only — see `V2_DESIGN.md` §9
    S4c entry + retro-spec).
  - S4d windowed compositor BUILT 2026-11-08 (4 MB tid-10-only arena
    at physical/VA 0x81800000: 800×600 terminal surface + four
    400×300 client surfaces at 0x819E0000; WM_CREATE 7 / WM_DESTROY 8
    / COMPOSE 9 / WM_FILL 10 / WM_TEXT 11 / WM_RAISE 12 on EP10;
    server paints chrome and composites dirty rows + z-ordered
    windows + pointer save-under; thread-0 demo creates two
    overlapping windows, fills two client areas, writes two text
    runs, then COMPOSE; markers `GUI: desktop ready` /
    `GUI: composed ok`; host tests `tests/test_gui.c` +
    `tests/test_compositor.c`; no thread/EP/qube/cap/frame bump).
  - S4e desktop shell BUILT 2026-11-09 (Luna palette/taskbar/Start
    menu; title drag + Close/Minimize; server-owned System/Help
    panels; one desktop icon; three wallpaper skins; `WM_TITLE` 13;
    chrome geometry in `gui/chrome.h`, icon layout in `gui/icons.h`;
    extended host tests; no thread/EP/qube/cap/frame bump).
  - S4 remainder `[TODO]`: focus gesture, clipboard RPC, per-qube
    client ELFs (only the in-kernel thread-0 demo talks WM), trusted
    input indicator, console migration (serial stays primary),
    fallback devices (ramfb/virtio-gpu), multi-bus PCI, resolution
    negotiation, ANSI/CP437 upper half (`kbd.c` does not exist;
    virtio-input + serial cover input).
- **FDE — encrypted storage (S5-storage partial).**
  - BUILT 2026-09-24: `userspace/crypt/` (ChaCha20-Poly1305, SHA-256,
    PBKDF2, test-grade DRBG) + `userspace/cryptblk/layout.h`/`slot.h` +
    `vault`/`cryptblk` ELFs (initrd 8–9, threads 8–9, qubes 6–7;
    NTHREADS 8→10, `V2_FRAMES_MAX` 16→32); qrexec rows
    `VAULT_UNWRAP 7`/`VAULT_REWRAP 8`/`VOL_FORMAT 9`; host tests
    `test_aead` + `test_crypt`; smoke markers `VAULT:`/`CRYPT:`/`DEVMMIO: owner pages distinct`;
    proofs `kernel/isabelle/Qubes_D.thy` (0 sorry, 0 axioms,
    KAT-correspondence). Refinements + honest limits in `V2_DESIGN.md`
    §9 FDE entry. Templates/overlays/disposables/updates/backup below
    stay `[TODO]`.
- **S5 — Storage: templates/overlays/disposables/updates/backup.**
  *Demo:* disposable boots clean, template atomic flip + rollback.
- **S6 — Hardening + proofs replay.** Confinement/IPC-integrity/temporal
  theorems extended to qubes; CBMC in CI per `PRODUCTION.md`; fuzz the
  policy engine and all untrusted-input parsers.
- **S7 — Boot trust + release.** DICE wired, sealed vault, recovery flow,
  reproducible release artifacts, first versioned release.
- **Deferred-B/C BUILT 2026-09-25; D noted (harness-owned remainder
  still open):** (B) audit-cap `V2_AUDIT_MAX=64` overflow modeling —
  fail-closed allow via `qube_audit_room`/`qube_audit_allow`
  (`kernel/qube.h`) + the two broker allow arms
  (`userspace/qrexec_server/v2_main.c`); host test extended
  (`tests/test_qube_policy.c`, `verify.sh [1f]`); the former in-kernel
  self-test leg and its `AUD: full ok` boot marker were retired with
  the qube demo; model
  `max_audit = 64` + `audit_full_blocks_allow` / deny-still-proceeds
  (`decide_always_dequeues`, `deny_appends_or_drops`) + preservation
  (`audit_preserved_capped`) in `kernel/isabelle/Qubes_A.thy` with
  C-mirrors (`c_full_blocks_allow`, `c_q_decide`) in `Qubes_B.thy`;
  destroy is the take-prefix rule. Non-allow-arm `qube_audit`
  returns are intentionally unchecked (best-effort by design). (C)
  qube-lifecycle aliases — `T_DEAD 3` distinct from `T_BLOCKED 2`
  (`kernel/kboot.c`), all state sites audited, the 3 SPAWN/FORK/
  QCREATE scans simplified to `state == T_DEAD` alone, gated by the
  host suite with zero `verify.sh` change at the time (the boot demo
  that printed the qube transcript has since been retired). (D)
  demo-convention brittleness — still open (minor; harness owner:
  `verify.sh`/`run_qemu.sh` hardening); the other 8 deferred minors
  are addressed (one rejected with reviewer sign-off — empty-take
  bare-`continue`, design spec §4 item 8 — the rest in code/lemmas/
  comments). Full disposition + closed holes (silent audit drop,
  alias fragility) + honest remainder in `V2_DESIGN.md` §9
  gap-closure entry. Deferred-A (live T_CALL→ASK→DECIDE→DELIVER
  traffic) BUILT 2026-09-24 — see the S2 note above; it closed EP0
  misdelivery, dead admin registration, and collapsed-dst
  misrouting.

## 12. Hardware + emulation requirements

- Primary: RISC-V with H extension + IOMMU + PMP + CHERI (or CHERI-QEMU
  `riscv64cheristd` until silicon). Base QEMU `-M virt` suffices through S2;
  S3 needs virtio-net + USB HCI devices attached in `tools/run_qemu.sh`.
- CI matrix: host unit (all current + new qube/policy tests), Isabelle
  (old + new theories), rv64 `-Werror` driver/server gates, QEMU text
  smokes per stage (assert banner + a qube interaction, cf. `verify.sh` §8
  rule: smoke asserts text, not bytes).

## 13. Open questions (decided late, deliberately)

1. H-ext vs. pure VSpace+cap isolation for qubes (hypervisor cost vs.
   proof reuse of the current VSpace model) — decide in S0, freeze after S1.
2. Whether `qrexec_server` lives in AdminVM or is its own qube (fault
   containment vs. extra IPC hops) — decide in S2.
3. GUI scope for 1.0: switching-only vs. seamless — default switching-only
   unless S4 finishes early.
4. SMP/hart-per-qube scheduling vs. time-sliced single hart — measure in
   S1, freeze in S3 (EDF partitions already exist: reuse, don't reinvent).

## 14. Definition of done (production grade)

- [ ] All S0–S7 exit criteria met with green `tools/verify.sh` + CI matrix.
- [ ] No aspirational doc claims: every `.md` claim links to a proof name,
  test name, or artifact hash (existing docs rule, extended to new docs).
- [ ] Qube-escape, policy-bypass, and DMA-exfiltration adversary tests exist
  and fail closed (Q1–Q7 each have at least one red test turned green).
- [ ] Release: versioned, reproducible, measured-boot attested, with
  rollback and recovery documented in `docs/`.
