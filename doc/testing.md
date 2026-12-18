# Testing and Validation

## Rust tests

The Rust suite includes unit tests in source modules and integration tests in
`tests/vm.rs`.

Run:

```sh
cargo test
```

Current coverage includes:

- decoder opcodes
- CSR views and access
- counter behavior
- SSTC
- privilege bits
- M-mode ECALL halt
- breakpoints
- UART output flushing
- plain-text/raw loading

Additional required coverage is listed in [Phase 4](phase-4-os-compatibility.md).

## Python tests

Run:

```sh
python3 -m unittest discover -s tools
```

Tests cover ELF parsing and malformed fixtures.

## C kernel build

Install a RISC-V bare-metal GCC toolchain, then:

```sh
cd kernel
cmake -B build
cmake --build build
python3 ../tools/elfdump.py --check build/kernel.elf
```

The CMake build disables host libc and sets:

- `-march=rv64ima_zicsr_zifencei`
- `-mabi=lp64`
- `-ffreestanding`
- `-fno-pie`
- `-Wall -Wextra -Werror`

## Kernel smoke test

```sh
cargo run -- --sbi --steps 100000 kernel/build/kernel.elf
```

Use the debugger for trap diagnosis:

```sh
cargo run -- --sbi --debug kernel/build/kernel.elf
```

Relevant debugger commands include `s`, `r`, `c`, `b`, `reg`, `mem`, `csr`,
and `reset`.

## Validation layers

A complete validation pyramid should contain:

1. **Rust unit tests**
   - individual instructions
   - CSR operations
   - page-table walks
2. **Rust integration tests**
   - M-mode and S-mode boot
   - device MMIO
   - ELF loading
   - SBI calls
3. **Cross-language golden tests**
   - a guest instruction trace
   - CSR and register snapshots
   - memory snapshots
4. **Differential tests**
   - reference emulator or Spike
   - selected QEMU tests
5. **Guest OS smoke tests**
   - xv6 boot
   - Linux boot
   - shell and disk I/O
6. **Fuzz tests**
   - ELF parser
   - DTB parser
   - guest page tables
   - VirtIO rings
