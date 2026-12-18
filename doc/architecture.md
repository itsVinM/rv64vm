# Architecture

## Execution model

RV64VM is an interpreter. It does not execute guest RISC-V instructions on the
host CPU. The Rust CPU loop performs an instruction transaction:

```text
Host CLI
  │
  ▼
Vm::tick / Vm::run
  │
  ▼
Cpu::step
  ├─ advance cycle counter
  ├─ publish interrupt state
  ├─ translate instruction fetch
  ├─ read guest instruction
  ├─ decode
  ├─ execute
  ├─ handle trap or update PC
  └─ advance instruction counter
       │
       ▼
  Bus implementation
       │
       ▼
  DRAM / CLINT / PLIC / UART / VirtIO
```

## Core abstractions

### `Cpu`

`Cpu` owns:

- 32 architectural registers
- PC
- privilege state
- CSR file
- halt state
- LR/SC reservation state

It is deliberately not responsible for host console or filesystem behavior.

### `Bus`

`Bus` is the boundary between architectural memory operations and concrete
guest-device implementations.

```rust
pub trait Bus {
    fn read8(&self, addr: u64) -> Result<u8, TrapCause>;
    fn write64(&mut self, addr: u64, val: u64) -> Result<(), TrapCause>;
    // timers, PLIC, UART and interrupt state
}
```

This permits:

- the concrete `Mmu`
- unit-test memory substitutes
- future host/network-backed devices
- no_std embedders

### `Vm`

`Vm` owns one CPU and a mutable reference to a `Bus`. It also owns:

- debugger breakpoints
- halt state
- SBI ECALL handling
- instruction-run policy

### `Mmu`

Despite its name, `Mmu` is both the physical memory map and bus implementation.
It owns DRAM and devices.

## Trust boundaries

The architecture has three trust levels:

1. **Rust host**
   - the trusted emulator implementation
   - should use bounds-checked operations
   - should never panic from malformed guest data
2. **Guest supervisor/U-mode**
   - untrusted guest software
   - may change SATP, CSRs and device registers
   - must not escape the modeled privilege or MMU rules
3. **Guest physical memory**
   - data supplied by the guest
   - may contain malformed page tables, DTBs, descriptor rings and ELF data

Guest-controlled addresses must therefore be treated as untrusted inputs by
every Rust host function.

## Memory map

| Region | Guest address | Owner |
|---|---:|---|
| CLINT | `0x02000000` | `Mmu::clint` |
| PLIC | `0x0C000000` | `Mmu::plic` |
| UART | `0x10000000` | `Mmu::uart` |
| VirtIO block | `0x10001000` | `Mmu::virtio` |
| DRAM | `0x80000000` | `Mmu::dram` |
| DTB | `0x86000000` | copied into DRAM |

The host process also has non-guest disk state only when `--disk` is used.

## Boot privilege model

### M-mode

Plain binaries start in M-mode. This is useful for firmware and VM self-tests.
M-mode bypasses Sv39 translation in the current implementation.

### S-mode

Kernel binaries start in S-mode at `0x80200000`. The host writes:

- `a0 = hart ID`
- `a1 = DTB physical address`
- `MEPC = 0x80200000`
- `MEDELEG = exceptions`
- `SATP = bare`

The guest enters S-mode and relies on SBI calls for M-mode operations.

## Architectural choices

### Why Rust for the VM

Rust provides:

- safe host memory operations
- typed trap and result values
- no_std support through the `Bus` abstraction
- explicit mutability for CPU/bus state
- a maintainable host executable

The cost is a more verbose implementation than a C interpreter and more
careful borrow management around CPU and bus access.

### Why C for the guest kernel

C makes the guest kernel approachable and exposes real hardware concepts:

- inline CSRs
- naked entry
- linker sections
- BSS and stack setup
- bare-metal traps
- Sv39 PTE construction

The kernel intentionally avoids libc and dynamic allocation dependencies.

### Why Python for tooling

Python keeps ELF diagnostics decoupled from Rust and C. It is appropriate for:

- developer inspection
- fixture generation
- one-off validation
- test automation

It is not part of guest execution.

### Why interpreter, not JIT

An interpreter was chosen for:

- correctness first
- simple debugger integration
- inspectable instruction flow
- cross-platform host compatibility

A JIT or dynamic translation layer can be added later, but it would increase
cache, self-modifying-code, memory-protection and debugging complexity.
