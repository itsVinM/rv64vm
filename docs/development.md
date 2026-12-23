# rv64vm Development Guide

This guide is the contributor-facing map of the repository: how the pieces fit
together, where the code lives, how changes are verified in CI, and why the
Docker environment exists. The longer design notes in [`doc/`](../doc/README.md)
remain the reference for individual subsystems.

## Architecture

rv64vm is an interpreter, not a hardware virtual machine:

```text
CLI (src/bin/main.rs)
  ├─ loads a raw binary or ELF64 into guest DRAM
  ├─ optionally writes a generated DTB and boots at 0x80200000 in S-mode
  └─ runs Vm::tick()/run() until halt, trap, or --steps limit
        │
        ▼
Vm (src/lib.rs)
  ├─ synchronises timer, PLIC, UART and software interrupt bits
  ├─ calls Cpu::step()
  └─ handles M-mode ecall (SYS_EXIT) and S-mode ecall (SBI)
        │
        ▼
Cpu (src/cpu/) ── fetch/decode/execute ──► Bus trait
                                              │
                                              ▼
                              Mmu (src/mmu.rs): DRAM + CLINT + PLIC
                                                + UART + VirtIO MMIO
```

### Rust VM

- **`Vm` / `Bus` (`src/lib.rs`)** defines a `Bus` trait so the CPU can run
  against the concrete `Mmu` or a test substitute. `Vm` advances interrupt
  lines before each instruction, dispatches SBI calls, and exposes halt state.
  `load_binary` accepts raw bytes or an ELF64 RISC-V image and copies `PT_LOAD`
  segments into DRAM.
- **CPU pipeline (`src/cpu/`)**: `decoder.rs` turns instruction words into a
  typed `Inst`; `executor.rs` executes ALU, branch, load/store, CSR, atomic and
  privileged operations, including Sv39 translation and PMP checks;
  `cpu/mod.rs` owns architectural state, trap entry and PC updates;
  `cpu/csr.rs` stores CSRs and enforces privilege-dependent access.
- **Memory map and devices (`src/mmu.rs`)**: 128 MiB DRAM at `0x80000000`,
  CLINT, PLIC, an 8250-style UART (`src/uart.rs`), a VirtIO block device
  (`src/virtio.rs`), and the DTB at `0x86000000`. `src/dtb.rs` generates the
  flattened device tree. `src/traps.rs` defines trap causes and interrupt
  routing.
- **SBI (`src/sbi.rs`)**: implements legacy calls plus Base, Timer, IPI,
  RFENCE, HSM, SRST and DBCN extensions used by the S-mode guest.
- **CLI (`src/bin/main.rs`)**: parses `--sbi`, `--steps`/`--max`, and `--disk`;
  runs the built-in M-mode or S-mode demo when no image is supplied; copies the
  DTB into DRAM; and streams non-blocking stdin to UART RX. Output is drained to
  stdout after each tick.

### Guest C kernel (`kernel/`)

The guest is freestanding C11 with inline assembly and no libc. `_start`
(`kernel/src/kernel.c`) sets up the stack and calls `kmain`, which clears BSS,
installs `stvec`, discovers the UART from the DTB, enables Sv39 paging and
timer interrupts, runs self-tests, and starts the shell. `trap.c` contains the
S-mode trap trampoline and the U-mode `ecall` demo; `mm.c` has the heap and
page-table builder; `platform.c` parses the DTB and drives the UART; `sbi.c`
wraps SBI calls. The linker script places the image at `0x80200000`.

### Host tooling

`tools/rv64elf.py` is a stdlib-only ELF64 reader. `tools/elfdump.py` prints
headers, program headers and sections, and `--check` verifies that all loadable
segments fit the VM's DRAM window. These tools are independent of guest
execution.

### Current limits

Linux boot is not implemented; it needs a kernel/initramfs artifact. Execution
is single-hart (the HSM API tracks hart state but does not schedule multiple
harts), and the U-mode demo has no ELF loader or filesystem. See
[`doc/debugging.md`](../doc/debugging.md) for the debugging history.

## Code map

| Path | Responsibility |
|---|---|
| `src/bin/main.rs` | CLI, demo programs, S-mode boot setup, headless I/O |
| `src/lib.rs` | `Vm`, `Bus`, ELF/raw loading, interrupt sync, SBI dispatch |
| `src/cpu/` | CPU state, decoder, executor, CSR file, traps |
| `src/mmu.rs` | Guest physical address map and device bus |
| `src/uart.rs`, `src/virtio.rs` | MMIO device models |
| `src/dtb.rs`, `src/sbi.rs`, `src/traps.rs` | DTB generation, SBI, trap definitions |
| `kernel/src/` | Freestanding kernel; entry/linker layout in `kernel/CMakeLists.txt` and `kernel/linker.ld` |
| `tools/` | ELF64 parser, `elfdump.py`, Python unit tests |
| `tests/vm.rs` | Rust integration tests against the public VM API |
| `doc/` | Detailed subsystem and boot-flow documentation |

## Local development

Requirements: Rust stable, CMake ≥ 3.16, a RISC-V GCC (for example
`riscv64-elf-gcc` or `riscv64-linux-gnu-gcc`), Ninja if desired, and Python 3.

```sh
# Rust unit + integration tests (currently 48 unit + 5 integration)
cargo test --locked

# Python ELF-tool tests
python3 -m unittest discover -s tools -v

# Build, validate and boot the freestanding C kernel
cmake -S kernel -B kernel/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build kernel/build
python3 tools/elfdump.py --check kernel/build/kernel.elf
cargo run --release --locked -- --sbi --steps 300000 kernel/build/kernel.elf < /dev/null
```

The kernel is expected to print `kernel: all tests passed`; the CI boot job
greps for that marker. For interactive testing, pipe shell commands into the
VM (for example `printf 'usermode\nshutdown\n' | cargo run -- ...`).

## CI (`.github/workflows/ci.yml`)

CI runs on pushes to `main`, pull requests, and manual dispatch, with three
independent jobs:

1. **`rust`**: installs stable Rust, caches Cargo state, runs
   `cargo build --release --locked` and `cargo test --locked`.
2. **`python-tools`**: runs `python3 -m unittest discover -s tools -v` on
   Ubuntu with Python 3.
3. **`c-kernel`**: installs `gcc-riscv64-unknown-elf` and `binutils-riscv64-unknown-elf`,
   configures the kernel with CMake/Ninja, runs `elfdump.py --check`, then boots
   the kernel through the release VM with a 300,000-instruction cap and requires
   `kernel: all tests passed` in the log.

CI does not use the Dockerfile; it installs the needed toolchains directly on
the runner.

## Docker

The root `Dockerfile` is an optional reproducible development shell. It is not
used by CI and there is no Compose file.

- The base image is `rust:1.88-bookworm`, pinned by digest, with Rust 1.88.
- It installs `gcc-riscv64-linux-gnu`/`binutils-riscv64-linux-gnu` for the C
  kernel, `gdb-multiarch`, plus CMake, Ninja, clang and `file`. The Dockerfile
  header mentions C++20 tooling and guest debugging; the current repository has
  no C++ target and the live in-VM debugger was removed (see
  [`doc/debugging.md`](../doc/debugging.md)), so CMake/Ninja are present for
  the C kernel build.
- It adds `rustfmt` and `clippy`, creates a non-root `dev` user (UID/GID 1000
  by default), and sets `WORKDIR /workspace`.
- Source is not copied into the image. Bind-mount the checkout at `/workspace`
  at runtime:

```sh
docker build -t rv64vm-dev .
docker run --rm -it -v "$PWD":/workspace rv64vm-dev bash
```

Inside the container, run the same Cargo, CMake and Python commands listed
above. If your host UID/GID is not 1000, rebuild with
`--build-arg UID=$(id -u) --build-arg GID=$(id -g)` so files in the bind mount
remain owned by you. The Dockerfile comment mentions a named Cargo registry
volume, but the Dockerfile does not declare one; without an explicit volume,
dependency downloads repeat for each container. The `.dockerignore` excludes
build outputs and the checked-in `kernel/xv6-kernel` fixture; the bind mount
still provides that fixture to tests.

Why a container here: it keeps the Rust version, RISC-V cross compiler and
debugger in one reproducible environment across macOS/Linux hosts, without
making daily native builds depend on Docker.
