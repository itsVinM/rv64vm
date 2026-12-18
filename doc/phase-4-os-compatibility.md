# Phase 4: OS Compatibility

Phase 4 turns RV64VM from a bare-metal emulator into a platform for supervisor
operating systems. It is implemented incrementally and validated with real guest
binaries whenever a suitable artifact is available.

## Implementation status

| Area | Status | Notes |
|---|---|---|
| RV64 compressed instructions | Implemented | 16-bit fetch and initial C decoder/executor support |
| Multiple-hart state | Implemented | Generic hart records and start/stop/status API |
| SBI behavior | Implemented subset | BASE, TIME, IPI, RFENCE, HSM, SRST and DBCN paths |
| DTB generation | Implemented subset | RV64GC CPU names and VirtIO MMIO node |
| xv6-riscv boot | Implemented and tested | Supplied M-mode kernel boots and prints to UART |
| Linux boot | Blocked | No kernel or initramfs artifact is present locally |
| Golden/conformance tests | In progress | xv6 boot and ELF fixtures are automated |

## 1. RV64 compressed instructions

The CPU fetch path now supports both 16-bit and 32-bit instructions.

Design requirements:

- read 16 bits before deciding whether the instruction is 32 bits
- decode instructions whose low two bits are not `11` as compressed
- advance the PC by 2 bytes for ordinary C instructions
- preserve branch and jump targets
- keep instruction-alignment traps for odd PC values
- execute reserved encodings as illegal instructions

The decoder currently covers the core C instruction families used by the
RV64 toolchain, including integer immediates, loads, stores, branches, jumps,
arithmetic operations and stack-pointer operations.

Remaining work:

- broaden every reserved encoding edge case
- verify all C.SD/C.SDSP field encodings
- test compressed CSR-adjacent and system instructions
- differential-test against an RV64 reference

## 2. Multiple harts

The core exposes:

- `HartStatus::Started`
- `HartStatus::Stopped`
- `HartStatus::StartPending`
- `Hart`
- `Vm::with_harts`
- `Vm::start_hart`
- `Vm::stop_hart`
- `Vm::hart_status`

The hart state remains no_std-compatible and generic over `Cpu` and `Bus`.

The next platform step is to execute harts from a shared scheduler rather than
tracking state alone.

### Target scheduler

```text
Vm
  ├─ harts: Vec<Hart>
  ├─ shared Bus
  └─ round-robin scheduler

Hart
  ├─ Cpu
  └─ HartStatus
```

Per-hart state should include:

- PC
- registers
- CSRs
- privilege
- LR/SC reservation
- timer compare
- software interrupt
- PLIC context

## 3. SBI

The SBI dispatcher supports legacy and SBI v0.2-style extension IDs.

### BASE

- implementation ID
- implementation version
- specification version
- extension probing
- MVENDORID, MARCHID and MIMPID

### TIME

`set_timer` updates both CLINT and SSTC timer state.

### IPI

The current IPI path accepts a hart mask and mask base and forwards it to the
bus. Mmu maps hart 0 to the CLINT software-interrupt bit.

### RFENCE

The first implementation acknowledges remote fence requests. Full hart-mask
resolution and TLB invalidation are scheduler-level work.

### HSM

The HSM path distinguishes:

- started
- stopped
- start pending
- stop pending
- suspended

Hart start and stop should update the shared hart table rather than halting the
whole VM.

### SRST

Reset/shutdown calls return VM halt behavior. Future versions should expose
reset versus poweroff separately.

### DBCN

Console write, read and write-byte operations are dispatched through the
host UART abstraction.

## 4. DTB boot contract

The generated DTB now describes:

- a configurable number of CPU nodes, up to four for the first API
- `riscv,sv39`
- RV64GC ISA text
- CLINT
- PLIC
- ns16550 UART
- VirtIO MMIO block
- bootargs and stdout path
- 128 MiB memory

Use `generate_dtb_for_harts(hart_count)` for multi-hart platforms.

The boot handoff remains:

```text
a0 = hartid
a1 = DTB physical address
pc = kernel entry
SATP = bare
mode = M or S
```

Linux and initramfs compatibility requires a formal `BootImage` structure,
initrd reservation metadata and architecture-specific memory layout.

## 5. Supplied xv6 boot

The repository contains `kernel/xv6-kernel`, an ELF64 RISC-V kernel.

The successful validation command is:

```sh
cargo run -- kernel/xv6-kernel
cargo run -- --steps 100000 kernel/xv6-kernel
```

The automated integration test loads the ELF, runs 100,000 instructions and
checks that UART output contains:

```text
xv6 kernel is booting
```

The plain M-mode path is intentionally used for this kernel.

## 6. Linux compatibility roadmap

Linux boot requires, in order:

1. Full RV64GC compressed instruction conformance.
2. Hart scheduler and per-hart CLINT/PLIC state.
3. HSM and IPI behavior tied to real hart state.
4. Specification-grade RFENCE behavior.
5. Linux-compatible DTB nodes and reservations.
6. VirtIO MMIO block and interrupt conformance.
7. ns16550 or 8250 Linux driver compatibility.
8. A Linux `Image` or compressed `Image` loader.
9. Initramfs placement and bootargs.
10. End-to-end Linux shell boot.

No Linux image or initramfs currently exists in the workspace. Add both as
external test fixtures before enabling Linux boot tests.

## 7. Recommended boot-image interface

```rust
pub struct BootInfo {
    pub entry: u64,
    pub hartid: u64,
    pub dtb_address: u64,
    pub initrd_start: Option<u64>,
    pub initrd_end: Option<u64>,
    pub privilege: Privilege,
}
```

The boot-image loader should accept:

- ELF
- flat RISC-V `Image`
- gzip-compressed `Image`
- optional initramfs
- appended bootargs

## 8. Conformance validation

Recommended golden trace fields:

- PC
- raw instruction
- privilege
- register changes
- CSR changes
- memory changes
- trap cause
- trap value

Differential references should be used for:

- compressed instructions
- AMO and LR/SC
- page-table walks
- exception priority
- delegation
- timer and IPI timing

## 9. Exit criteria

Phase 4 is complete when:

- xv6 boots and reaches its shell/process/filesystem tests
- Linux boots to an interactive shell
- multiple harts start and receive IPIs
- RV64GC instructions pass conformance tests
- SBI calls have deterministic two-result behavior
- DTB and initrd metadata match kernel expectations
- disk I/O persists across VM runs
- OS boot smoke tests are automated
