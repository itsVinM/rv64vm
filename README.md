# rv64vm

Minimal **RV64IMA** RISC-V virtual machine in pure Rust, a freestanding **C11** bare-metal
kernel, and Python host tooling. The VM boots S-mode kernels (xv6, Linux, `kernel/`) via an
in-hypervisor SBI, or plain M-mode binaries.

```
rv64vm/
├── src/            # Rust VM: CPU core, MMU, devices
├── kernel/         # Freestanding C11 kernel (no assembly, no libc)
│   ├── include/    #   headers (.h)
│   ├── src/        #   sources (.c)
│   └── linker.ld   #   linked at 0x80200000
└── tools/          # Python host tooling (ELF inspection)
```

## Quick start

Requirements: Rust (stable), CMake ≥ 3.16, a RISC-V bare-metal GCC
(`riscv64-elf-gcc`), and Python 3 for the host tools.

```sh
# Build the freestanding C11 kernel (produces kernel/build/kernel.elf)
cd kernel && cmake -B build && cmake --build build && cd ..

# Boot it in the VM: S-mode with DTB + SBI
cargo run -- --sbi kernel/build/kernel.elf

# Host-side tests
cargo test                                # Rust unit + integration tests
python3 -m unittest discover -s tools     # Python ELF-tool tests
```

## Virtual machine

```sh
cargo run                                     # fib(10) demo
cargo run -- program.bin                      # M-mode binary
cargo run -- --sbi kernel/build/kernel.elf    # S-mode kernel (C11)
```

| Flag | Description |
|------|-------------|
| `--sbi` / `-s` | Boot S-mode with DTB + SBI |
| `--max` / `--steps` `<n>` | Headless run capped at n instructions |
| `--disk` `<image>` | Load and persist a 64 MiB VirtIO disk image |

Boot contract for S-mode kernels: PC starts at `0x80200000` in S-mode with
`a0 = hartid`, `a1 = DTB physical address`.

### Memory map

| Region | Base | Size |
|--------|------|------|
| CLINT | `0x02000000` | 1 MB |
| PLIC | `0x0C000000` | 64 MB |
| UART | `0x10000000` | 256 B |
| VIRTIO | `0x10001000` | 4 KB |
| DTB | `0x86000000` | — |
| DRAM | `0x80000000` | 128 MB |

### SBI support

Legacy v0.1 (putchar, getchar, shutdown), Base, Timer, IPI, RFENCE, HSM, SRST, DBCN.

## Kernel (`kernel/`, C11)

Freestanding RV64IMA_Zicsr kernel written in C11 (`-ffreestanding`, `-nostdlib`;
no libc, no assembly files — inline asm only). On boot it:

1. Clears BSS, writes the stack canary, and installs the S-mode trap vector
2. Finds the UART through the device tree (`/chosen` → `stdout-path` → `reg`)
3. Enables Sv39 paging with a flat identity map (MMIO + DRAM gigapage leaves)
4. Enables supervisor timer interrupts (SBI timer; the handler rearms and `sret`s back)
5. Runs self-tests (heap allocator, DRAM readback, string ops) over UART
6. Enables UART RX interrupts and enters a command shell (`help`, `regs`, `mem`,
   `ticks`, `reboot`/`shutdown`)
7. Provides a U-mode `ecall` demo (`usermode`): a tiny user program calls
   `SYS_WRITE` and `SYS_EXIT`, traps through the S-mode handler, and returns
   to the shell

The kernel is plain C11, one module per concern: CSR access helpers (`enum csr`
plus inline-asm `csr_read`/`csr_write` in `kernel.h`), Sv39 MMU and first-fit
heap allocator (`mm.c`), device-tree parser and 8250 UART driver (`platform.c`),
printf-style formatting and `panic` (`io.c`), trap trampoline/dispatch, timer
interrupts and U-mode entry (`trap.c`), SBI call wrappers (`sbi.c`), and
`_start`/`kmain`/shell (`kernel.c`).

Build (requires CMake ≥ 3.16 and a RISC-V gcc cross-toolchain,
e.g. `brew install riscv64-elf-gcc`):

```sh
cd kernel
cmake -B build        # configure — auto-detects the cross gcc
cmake --build build   # produces build/kernel.elf
```

### Boot demo

```sh
cargo run -- --sbi --steps 300000 kernel/build/kernel.elf
```

```text
rv64vm C kernel: boot complete
  hartid=0  dtb=0x86000000
  kernel @ 0x80200000  dram 0x80000000..0x88000000
[self-test] arithmetic: 3*7=21  84/5=16  84%5=4  1<<24=16777216
[self-test] bitops: 0xdead^0xbeef=0x6042  ~0u=0xffffffffffffffff  v&0xf=0xf
[self-test] kmalloc: a=0x80202dc0 b=0x80202e00 c=0x80203220
[self-test] heap: 5152/65536 bytes used across 3 allocs
[self-test] alignment: ok
[self-test] dram readback: ok
[self-test] kfree: freed b=80202e00, new d=80202e00
[self-test] memset: ok
[self-test] memcpy: ok
kernel: all tests passed

rv64vm kernel shell
Type 'help' for commands
shell>
```

The shell accepts `help`, `regs`, `mem <addr> [n]`, `ticks`, `reboot`, and
`shutdown`, plus the `usermode` U-mode syscall demo:

```sh
printf 'usermode\nshutdown\n' | cargo run -- --sbi --steps 3000000 kernel/build/kernel.elf
```

```text
shell> usermode

  entering U-mode at 0xC0000000...
Hello from U-mode!
user exited with code 0
  back from U-mode
shell> shutdown

  shutting down...
```

## Host tooling (`tools/`, Python 3)

```sh
python3 tools/elfdump.py kernel/build/kernel.elf           # dump header/phdrs/sections
python3 tools/elfdump.py --check kernel/build/kernel.elf   # + verify it fits VM DRAM
python3 -m unittest discover -s tools                      # unit tests
```

`tools/rv64elf.py` is a small stdlib-only ELF64 reader used by `elfdump`.

## Testing

```sh
cargo test                                       # 48 unit + 5 integration tests
python3 -m unittest discover -s tools            # Python ELF tools
python3 tools/elfdump.py --check kernel/build/kernel.elf   # ELF fits VM DRAM
```

Kernel boot smoke test (after building the kernel):

```sh
cargo run -- --sbi --steps 300000 kernel/build/kernel.elf | grep "all tests passed"
```

U-mode smoke test (bytes out, `SYS_EXIT`, then back to the shell):

```sh
printf 'usermode\nshutdown\n' | cargo run -- --sbi --steps 3000000 kernel/build/kernel.elf
```

## Limitations / current status

- **xv6** boots through the SBI path (covered by an integration test).
- **Linux boot** is not done yet; it needs a kernel/initramfs artifact
  (see the [Phase 4 plan](doc/phase-4-os-compatibility.md)).
- **Multiple harts** exist as state/API only; execution is still single-hart.
- **U-mode demo** (`usermode`) runs one fixed, in-memory user program mapped at
  `0xC0000000` (code/data/stack pages); there is no ELF loader or filesystem
  for U-mode yet. `sstatus.SUM` is enabled while the demo runs and cleared on
  return so S-mode can load the program and service `SYS_WRITE`.
- The live debugger was removed; see the [debugging guide](doc/debugging.md)
  for the current workflow.

## Architecture documentation

See the [documentation index](doc/README.md) for subsystem descriptions,
architecture decisions, boot flows, testing guidance, and the detailed
[Phase 4 OS compatibility plan](doc/phase-4-os-compatibility.md).

