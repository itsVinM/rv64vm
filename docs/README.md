# RV64VM Documentation

This directory describes the repository as a system. It is intended for
contributors, kernel developers, emulator developers, and technical reviewers.

## Documentation map

- [Repository map](repository-map.md)
- [Architecture](architecture.md)
- [Rust VM](rust-vm.md)
- [C bare-metal kernel](c-kernel.md)
- [Python tooling](python-tooling.md)
- [Boot and execution](boot-and-execution.md)
- [Devices](devices.md)
- [Testing and validation](testing.md)
- [Debugging](debugging.md)
- [Phase 4: OS compatibility](phase-4-os-compatibility.md)

## Recommended reading order

1. Start with [Architecture](architecture.md) for trust boundaries and data flow.
2. Read [Boot and execution](boot-and-execution.md) for M-mode and S-mode startup.
3. Read [Rust VM](rust-vm.md) for CPU, MMU, traps, and SBI internals.
4. Read [C bare-metal kernel](c-kernel.md) for guest-side behavior.
5. Read [Devices](devices.md) for MMIO and interrupt behavior.
6. Read [Python tooling](python-tooling.md) for ELF inspection.
7. Read [Phase 4: OS compatibility](phase-4-os-compatibility.md) for the xv6 and
   Linux implementation plan.

## Core source layout

```text
src/
├── bin/main.rs       Host executable, CLI and boot setup
├── cpu/              Decoder, executor, CSR file, CPU step loop
├── dtb.rs            Flattened Device Tree generator
├── lib.rs            Public VM API, ELF loader, execution loop
├── mmu.rs            DRAM, CLINT, PLIC, UART and device bus
├── sbi.rs            Supervisor Binary Interface
├── traps.rs          Trap causes and interrupt routing
├── uart.rs           8250-style UART model
└── virtio.rs         VirtIO block transport model

kernel/
├── include/kernel.h  Kernel declarations and inline CSR access
├── src/              C kernel implementation
├── linker.ld         Kernel/linker layout
└── xv6-kernel        Binary or source reference supplied locally

tools/
├── elfdump.py        ELF display and DRAM-fit command
├── rv64elf.py        Little-endian ELF64 parser
└── tests/            Python unit tests

tests/
└── vm.rs             Rust VM integration tests
```
