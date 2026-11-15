# Microkernel checklist

Use this when adding a kernel mechanism or a privileged userspace service. The
questions are ordered by how often they catch real bugs.

## 1. Ownership and authority

- [ ] Which single thread/service owns the device or data structure? Write it
      in a comment and in the architecture doc.
- [ ] Is every MMIO page mapped into exactly the owning address space?
- [ ] Is the mapping read-only where the consumer only reads (RTC, sensors,
      counters)? A stray store should fault, not change the machine.
- [ ] Does the service hold a capability it never uses? Remove it.
- [ ] Can a client reach the device without going through the service? If yes,
      the boundary is decorative.

Deny-path tests to write:

- A thread without the capability gets the documented refusal, not a fault and
  not silent success.
- A revoked/unmapped capability cannot be reused.
- A read-only device page faults on store.

## 2. Memory and address spaces

- [ ] Every physical range has one name and one size constant shared by the
      kernel map and the userspace consumer.
- [ ] Arena/table bounds are asserted at compile time and checked at runtime
      where input is untrusted.
- [ ] Frames have an owner and a free path; a failed spawn returns its frames.
- [ ] User-copy helpers validate the whole range (start + length, wrap,
      canonicality), not just the first byte.
- [ ] Stack layout, guard pages, and the ABI's maximum stack use are documented.
- [ ] W^X holds after every map/protect operation, including ELF segments and
      DMA windows.

Failure modes to force:

- zero-length and maximum-length copy;
- address near the top of the user range (wrap);
- unaligned and cross-page buffers;
- frame exhaustion during spawn, then spawn again.

## 3. IPC

- [ ] Message size and word count are fixed and documented.
- [ ] The queue has a finite depth; full is a defined result.
- [ ] A send to a dead/closed endpoint returns an error instead of blocking
      forever.
- [ ] A reply token cannot be forged or replayed by another thread.
- [ ] Blocking sends/recvs are interruptible by the scheduler's rules.
- [ ] The monitor/inspection view can explain a stuck queue (who waits, depth).

Tests: empty/full queue, wrap, cross-endpoint delivery, wrong-endpoint denial,
dead peer, concurrent send/recv, and a message larger than the bound.

## 4. Scheduling and traps

- [ ] Trap entry saves every register the ABI requires, including the stack
      pointer and the return address.
- [ ] Timer ticks are bounded work; no unbounded callback list in trap context.
- [ ] Idle blocks the CPU or enters a low-power wait; it does not spin on a
      volatile flag.
- [ ] Wake bits/events are cleared exactly once and cannot be lost.
- [ ] A fault in one thread parks that thread with a marker; it does not take
      down the kernel or another qube.
- [ ] Preemption points do not run with a lock held unless the lock is
      interrupt-safe.

Tests: trap from U-mode, misaligned access, illegal instruction, timer wake,
spurious IRQ, fault isolation, and a thread that never yields.

## 5. ELF loading

- [ ] Magic, class, endianness, machine, and ABI version are checked.
- [ ] Segment offsets/sizes do not overflow and stay inside the file.
- [ ] File size <= memory size; the BSS tail is zeroed.
- [ ] Segment flags are mapped with W^X (no W+X segment).
- [ ] Entry point is inside an executable segment.
- [ ] The loader rejects a truncated image and a missing initrd entry.
- [ ] Spawn failure cleans up frames, caps, stacks, and page tables.

## 6. Drivers

- [ ] The transport is discovered by the documented mechanism (PCI ECAM, DT,
      ACPI) with a bounded scan.
- [ ] Feature bits are negotiated before use (for example virtio
      `VIRTIO_F_VERSION_1`).
- [ ] BARs are sized by the mask-probe and bounds-checked before mapping.
- [ ] DMA buffers are aligned as the device requires and mapped only where
      needed.
- [ ] IRQ acknowledgement happens in the owner, and a spurious IRQ is harmless.
- [ ] The device is reset/quiesced before the owner exits.
- [ ] Polling mode is an explicit fallback with a reason, not the default.

Tests: no device, wrong device id, missing BAR, IRQ storm, and a device that
returns a short transfer.

## 7. Time, power, and idle

- [ ] Time sources state their unit and epoch. Nano/micro/seconds conversions
      are centralized.
- [ ] A torn multi-register read is handled (read high-low-high, or latch).
- [ ] Implausible samples are rejected and rendered as "no time", not invented.
- [ ] The display/shell does not poll for time; a wake event or timer does it.
- [ ] Power requests come from the privileged shell/service, not from an
      unprivileged UI directly.
- [ ] Shutdown/reboot has one path and logs its reason.

## 8. Boot, logging, and observability

- [ ] Each subsystem prints one stable readiness marker only after it can
      serve requests.
- [ ] A failed subsystem prints a distinct failure marker and does not print
      readiness.
- [ ] Per-event trace is behind a level; the terminal stays dmesg-like.
- [ ] Markers are asserted by the gate; a rename updates the gate in the same
      commit.
- [ ] A stuck boot leaves a diagnosable last marker, not a blank screen.

## 9. Failure injection

For every new resource, ask "what happens if it is missing?" and test it:

- no initrd entry / no disk / no NIC / no display / no RNG;
- no memory frames;
- a service dies mid-request;
- a malformed packet or filesystem node;
- a client sends the maximum message count and then one more.

The answer must be a documented refusal or SKIP. "It happens to work" is not an
answer.

## 10. Review smells

- Two functions computing the same rectangle or protocol length.
- A kernel file that includes a UI header, or a UI file that programs a device.
- A new global that shadows state the owner already has.
- A magic number repeated in three files.
- A test that only asserts "not null" or greps an unconditional log line.
- A SKIP reported as success.
