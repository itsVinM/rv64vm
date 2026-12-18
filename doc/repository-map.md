# Repository Map

## Top-level files

| Path | Responsibility |
|---|---|
| `Cargo.toml` | Rust package, library/binary targets, std/no_std features |
| `Cargo.lock` | Reproducible Rust dependency resolution |
| `rust-toolchain.toml` | Rust toolchain selection |
| `README.md` | Quick-start usage |
| `Dockerfile` | Reproducible build environment |
| `debug.png` | Debugger screenshot |
| `src/` | Rust virtual-machine implementation |
| `kernel/` | Freestanding C guest kernel |
| `tools/` | Python ELF host tooling |
| `tests/` | VM integration tests |
| `doc/` | Architecture and implementation documentation |

## Rust implementation

The Rust library target is `rv64vm_core`. It should remain independent of the
CLI wherever practical.

- `src/lib.rs`
  - exports the public VM API
  - owns the `Bus` abstraction
  - implements ELF loading
  - implements per-instruction interrupt synchronization
  - converts M-mode and S-mode ECALLs into SBI or host behavior
- `src/bin/main.rs`
  - argument parsing
  - sample M-mode programs
  - S-mode boot setup
  - DTB installation
  - interactive debugger
  - headless execution
  - optional VirtIO disk loading/persistence
- `src/cpu/mod.rs`
  - CPU registers
  - privilege state
  - PC
  - trap entry
  - instruction-step loop
- `src/cpu/decoder.rs`
  - extracts RISC-V fields
  - decodes immediate encodings
  - produces typed `Inst` values
- `src/cpu/executor.rs`
  - executes ALU, control, memory, CSR, atomic, and privilege operations
  - performs Sv39 translation
  - propagates traps
- `src/cpu/csr.rs`
  - CSR storage and access gates
  - S-mode/M-mode views
  - SSTC and counter enable state
- `src/mmu.rs`
  - guest physical-memory map
  - DRAM
  - CLINT
  - PLIC
  - UART dispatch
  - VirtIO dispatch
- `src/uart.rs`
  - 8250 register subset
  - TX output buffer
  - RX FIFO
  - receive interrupt state
- `src/virtio.rs`
  - VirtIO MMIO register subset
  - block descriptor and ring processing
  - 64 MiB guest disk
- `src/dtb.rs`
  - generated Flattened Device Tree blob
- `src/sbi.rs`
  - legacy and SBI v0.2 extension dispatch
- `src/traps.rs`
  - trap causes
  - cause numbers
  - machine/supervisor interrupt selection

## C kernel implementation

- `kernel/src/kernel.c`
  - naked reset entry
  - BSS and stack setup
  - Kmain initialization
  - heap, MMU and timer setup
  - shell
  - U-mode demonstration
- `kernel/src/mm.c`
  - heap allocator
  - Sv39 page-table construction
- `kernel/src/trap.c`
  - S-mode trap handler
  - timer interrupt handling
  - U-mode ECALL handling
- `kernel/src/platform.c`
  - platform initialization surface
- `kernel/src/io.c`
  - UART
  - FDT parser
  - formatting
  - string and panic helpers
- `kernel/src/sbi.c`
  - inline assembly SBI calls
- `kernel/include/kernel.h`
  - shared declarations
  - CSR wrappers
- `kernel/linker.ld`
  - kernel placement at `0x80200000`
  - stack and frame arena layout

## Python implementation

- `tools/rv64elf.py`
  - ELF header parser
  - program/section header parser
  - loadability and table-bound checks
- `tools/elfdump.py`
  - command-line display
  - optional fit check against VM DRAM
- `tools/tests/test_elf.py`
  - generated ELF fixtures
  - malformed-input and section-name tests
