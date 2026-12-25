# rv64vm

[![CI](https://github.com/itsVinM/rv64vm/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/itsVinM/rv64vm/actions/workflows/ci.yml)
![Rust](https://img.shields.io/badge/Rust-stable-000000?style=flat&logo=rust&logoColor=white)
![C11](https://img.shields.io/badge/C-11-00599C?style=flat&logo=c&logoColor=white)
![Python](https://img.shields.io/badge/Python-3-3776AB?style=flat&logo=python&logoColor=white)

An **RV64IMA** RISC-V virtual machine in pure Rust, with a freestanding **C11** S-mode kernel and Python ELF tooling. The VM runs M-mode binaries and boots xv6 and the custom kernel through an in-hypervisor SBI. Linux boot is planned but not implemented yet.

## Quick start

Requirements: Rust stable, CMake ≥ 3.16, a RISC-V bare-metal GCC (for example `riscv64-elf-gcc`), and Python 3.

```sh
# Build the C11 kernel and boot it in S-mode
cd kernel && cmake -B build && cmake --build build && cd ..
cargo run -- --sbi kernel/build/kernel.elf

# Other entry points
cargo run                                  # fib(10) demo
cargo run -- program.bin                   # M-mode binary
cargo test                                 # 48 unit + 5 integration tests
python3 -m unittest discover -s tools      # Python ELF-tool tests
python3 tools/run_riscv_tests.py           # 87/87 riscv-tests ISA checks
```

## VM overview

| Flag | Purpose |
|---|---|
| `--sbi` / `-s` | Boot S-mode with a device tree and SBI |
| `--max` / `--steps <n>` | Headless run capped at `n` instructions |
| `--tohost <addr>` | Stop when the HTIF `tohost` word at `addr` becomes nonzero (`1` = pass) |
| `--disk <image>` | Load and persist a 64 MiB VirtIO disk image |

S-mode starts at `0x80200000` with `a0 = hartid` and `a1 = DTB address`. SBI support includes legacy v0.1, Base, Timer, IPI, RFENCE, HSM, SRST, and DBCN. The memory map covers DRAM at `0x80000000` (128 MiB), UART, CLINT, PLIC, VirtIO, and a DTB at `0x86000000`.

## C11 kernel

Freestanding C11 with inline asm only and no libc. On boot it clears BSS, finds the UART through the device tree, enables Sv39 paging and timer interrupts, runs heap/string/DRAM self-tests, then starts an interactive shell (`help`, `regs`, `mem`, `ticks`, `reboot`, `shutdown`). The `usermode` command runs a small U-mode `ecall` demo.

```sh
cargo run -- --sbi --steps 300000 kernel/build/kernel.elf
printf 'usermode\nshutdown\n' | cargo run -- --sbi --steps 3000000 kernel/build/kernel.elf
```

## Host tooling and verification

```sh
python3 tools/elfdump.py kernel/build/kernel.elf           # header, phdrs, sections
python3 tools/elfdump.py --check kernel/build/kernel.elf   # verify it fits VM DRAM
cargo run -- --sbi --steps 300000 kernel/build/kernel.elf | grep "all tests passed"
```

`tools/rv64elf.py` is a stdlib-only ELF64 reader used by `elfdump.py`.

## RISC-V ISA tests

The upstream [riscv-tests](https://github.com/riscv-software-src/riscv-tests)
physical-memory ISA suite passes **87/87** against rv64vm (riscv-tests
`d11abcf4`):

| ISA group | Passed | Total |
| :--- | ---: | ---: |
| `rv64ui-p` (RV64I) | 55 | 55 |
| `rv64um-p` (RV64M) | 13 | 13 |
| `rv64ua-p` (RV64A) | 19 | 19 |
| **Total** | **87** | **87** |

```sh
python3 tools/run_riscv_tests.py                                  # run all 87
python3 tools/run_riscv_tests.py --json target/riscv-tests.json   # machine-readable
```

The runner checks out riscv-tests at the pinned commit if needed, builds the
tests with a RISC-V GCC (`riscv64-unknown-elf-gcc` or `riscv64-elf-gcc`),
builds the release VM, locates each ELF's `.tohost` section, and runs it with
`--tohost`. It exits non-zero on any failure and runs in CI.

## Current limitations

- Linux boot is not complete; it needs a kernel/initramfs artifact.
- Execution is single-hart; multiple harts exist as state/API only.
- The U-mode demo runs one fixed in-memory program and has no ELF loader or filesystem.
- The live debugger was removed; see the [debugging guide](docs/debugging.md).

More architecture notes, boot flows, and testing details are in [docs/README.md](docs/README.md).
