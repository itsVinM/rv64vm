# Debugging

Each language in this repository has a different debugging boundary. Use the
tool closest to the defect rather than adding a debugger to every layer.

## Rust host debugging

The Rust executable is the host emulator. Use Rust tests, LLDB, backtraces, and
Clippy for VM implementation defects.

### Unit and integration tests

```sh
cargo test
cargo test cpu::decoder::tests -- --nocapture
cargo test vm_runs_program_to_halt -- --exact --nocapture
RUST_BACKTRACE=1 cargo test
```

Good test targets include:

- instruction decoding
- arithmetic edge cases
- SV39 translation
- trap cause and trap value
- SBI dispatch
- UART state
- PLIC state
- ELF loading

### LLDB

Build and start under LLDB:

```sh
cargo build
rust-lldb target/debug/riscv-vm
```

Useful LLDB commands:

```text
run --steps 1000 kernel/xv6-kernel
breakpoint set --name rv64vm_core::cpu::Cpu::step
breakpoint set --name rv64vm_core::cpu::executor::execute
breakpoint set --name rv64vm_core::sbi::handle_sbi
bt
frame variable
continue
step
finish
```

For source-only symbols, use a function name or source location:

```text
breakpoint set --file src/cpu/mod.rs --line 40
breakpoint set --file src/cpu/executor.rs --line 234
breakpoint set --file src/mmu.rs --line 307
```

Inspect Rust state with:

```text
frame variable cpu
frame variable bus
frame variable inst
frame variable addr
frame variable trap
```

LLDB is appropriate for:

- host panics
- memory-safety or slice bugs
- incorrect mutable borrowing
- unexpected Rust control flow
- SBI, MMIO or bus dispatch defects
- crashes in ELF or DTB parsing

### Backtraces

For the first investigation, prefer:

```sh
RUST_BACKTRACE=1 cargo run -- kernel/xv6-kernel
RUST_BACKTRACE=full cargo run -- --sbi --steps 100000 kernel/build/kernel.elf
```

A panic in the Rust VM is normally evidence of an invalid host implementation
assumption, not a guest trap. Guest faults should be represented as
`TrapCause`, not Rust panics.

### Clippy and formatting

```sh
cargo fmt --check
cargo fmt
cargo clippy --all-targets --all-features -- -D warnings
```

Clippy is useful for host API quality. It should not replace architecture tests
for instruction correctness.

## C guest debugging

The C kernel is guest supervisor-mode software. Use RISC-V GDB, compile-time
warnings and kernel panic/trap output.

### Build with debug symbols

The kernel CMake release configuration includes `-g`:

```sh
cd kernel
cmake -S . -B build
cmake --build build
python3 ../tools/elfdump.py --check build/kernel.elf
```

Find the cross-GDB executable:

```sh
command -v riscv64-unknown-elf-gdb
command -v riscv64-elf-gdb
```

Start GDB after selecting the matching executable:

```sh
riscv64-unknown-elf-gdb kernel/build/kernel.elf
```

Useful GDB commands:

```text
info functions kmain
break kmain
break trap_entry
break trap_dispatch
break enter_user_mode
continue
step
next
backtrace
info registers
print /x $sepc
print /x $scause
print /x $stval
```

For a source-line instruction:

```text
break kernel/src/trap.c:trap_dispatch
list
disassemble /r
```

### Remote GDB

The custom interactive debugger was removed, so source-line GDB is not wired
directly to the VM yet. A future GDB remote target would use the RISC-V register,
memory and execution APIs already represented by `Cpu` and `Bus`.

A remote target would need:

- packet-based register read/write
- memory read/write
- software breakpoints
- single-step support
- PC and privilege synchronization
- exception reporting

### C debugging substitutions

Until remote GDB exists, use:

- `kprintf`
- `trap_dump_regs`
- `panic`
- host LLDB around `Cpu::step`
- guest UART trace output
- host step-count limits

For page faults, inspect:

```text
SEPC
SCAUSE
STVAL
SATP
SSTATUS
```

For user-mode faults, also inspect:

- the PTE at the faulting page
- page flags
- `SUM`
- `MXR`
- `SPP`
- `SEPC`

For heap defects, inspect:

- allocation alignment
- block header
- `heap_used`
- `heap_allocs`
- next/previous block links

## Python debugging

Python owns ELF inspection and tests. Use Python's debugger and `unittest`
verbosity before changing Rust or C code.

### Unit test debugging

```sh
python3 -m unittest discover -s tools -v
python3 -m unittest tools.tests.test_elf.ElfReaderTests.test_bad_magic -v
python3 -m pdb tools/elfdump.py --check kernel/build/kernel.elf
```

When running tests from the `tools` directory, a module can be tested directly:

```sh
cd tools
python3 -m unittest tests.test_elf.ElfReaderTests.test_bad_magic -v
```

### PDB

Useful PDB commands:

```text
break rv64elf.py:66
break
continue
next
step
where
print ehdr
print off
print len(buf)
list
quit
```

PDB is appropriate for:

- table-boundary mistakes
- section-name offsets
- malformed ELF data
- incorrect load-segment ordering
- integer overflow assumptions
- false-positive DRAM-fit reports

### Tracebacks and logging

Run a parser or dump with the Python traceback:

```sh
python3 tools/elfdump.py --check kernel/build/kernel.elf
python3 -X dev tools/elfdump.py --check kernel/build/kernel.elf
```

Use a focused Python invocation for malformed bytes:

```sh
python3 - <<'PY'
from tools.rv64elf import Elf, ElfError

try:
    Elf.open(b"\x7fELF")
except ElfError as error:
    print(type(error).__name__, error)
PY
```

## Cross-language workflow

Use this order when diagnosing an OS boot problem:

1. **Python**
   - verify ELF headers
   - verify load segments
   - verify DRAM fit
2. **Rust LLDB**
   - inspect host crash or wrong CPU state
   - breakpoint `Cpu::step`, `execute`, `translate`
   - inspect `TrapCause`
3. **Rust tests**
   - reproduce the specific fault in isolation
   - add a golden register/memory snapshot
4. **C/GDB**
   - inspect guest source code and trap handler
   - inspect CSR and PTE state
5. **UART trace**
   - compare guest output across runs
   - assert on boot milestones rather than timing
