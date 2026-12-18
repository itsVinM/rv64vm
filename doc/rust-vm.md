# Rust VM

## Public VM API

The public entry points are declared in `src/lib.rs`.

### `Vm`

`Vm::tick()` executes one guest step.

`Vm::run(max)` executes instructions until:

- the guest halts
- a breakpoint is reached
- the instruction limit is reached
- an execution trap requires stopping

The `Bus` API lets embedders replace the concrete `Mmu`.

### ELF loading

`load_binary()`:

1. detects ELF64 by header
2. validates RISC-V class, data encoding and machine fields
3. loads `PT_LOAD` segments into guest DRAM
4. falls back to raw binary loading

Raw binaries begin at `DRAM_BASE`. ELF binaries use the ELF entry address.

## CPU step loop

`Cpu::step()` in `src/cpu/mod.rs` is the architectural heart.

```text
1. bus.tick()
2. cycle++
3. publish timer/software/external pending interrupt state
4. select pending interrupt
5. verify PC alignment
6. translate instruction fetch
7. read 32-bit instruction
8. decode instruction
9. execute instruction
10. increment instret
11. take trap or update privilege/PC
```

## Decoder

The decoder maps each opcode to a typed structure.

Example categories:

- `Lui`, `Auipc`
- `Jal`, `Jalr`
- `Branch`
- `Load`, `Store`
- `IAlu`, `RR`
- `Amo`
- `Csr`
- `Mret`, `Sret`
- `Fence`, `FenceI`, `SfenceVma`, `Wfi`

The 32-bit opcode table dispatches by the low seven bits and format decoders
extract register and immediate fields.

## Executor

`execute()` computes a next PC and optional trap.

It normalizes:

- signed multiplication and division
- divide-by-zero behavior
- `x0` writes
- 32-bit word-operation sign extension
- load sign extension
- branch comparisons
- atomic operations

Memory operations use `mem_op`, which translates the virtual address and then
passes the physical address to the bus.

## Virtual memory

The Sv39 implementation in `src/cpu/executor.rs`:

- reads `SATP.MODE`
- reads the root PPN
- walks VPN[2], VPN[1], VPN[0]
- supports bare mode
- supports 1 GiB, 2 MiB and 4 KiB leaves
- checks R/W/X/U permissions
- checks SUM and MXR
- distinguishes fetch/load/store faults

M-mode bypasses address translation.

The implementation should continue to be tested against:

- gigapages
- megapages
- 4 KiB pages
- execute-only pages
- supervisor access to U-pages
- invalid PTE chains
- reserved PTE encodings

## CSR model

The CSR file in `src/cpu/csr.rs` is a dense 4096-entry array.

Important mappings include:

| CSR | Purpose |
|---|---|
| `mstatus` | global and previous privilege state |
| `mie/mip` | interrupt enable/pending |
| `medeleg/mideleg` | exception/interrupt delegation |
| `mtvec/stvec` | trap vector |
| `mepc/sepc` | exception return PC |
| `mcause/scause` | exception cause |
| `mtval/stval` | trap value |
| `satp` | Sv39 root page table |
| `stimecmp` | SSTC supervisor timer compare |

CSR writes are privilege-gated. S-mode sees masked supervisor views such as
`sstatus`, `sie`, `sip`, and `satp`.

## Traps

`TrapCause` contains both exceptions and interrupts.

For exceptions, the CPU:

1. writes EPC
2. writes cause
3. writes trap value
4. updates previous privilege state
5. selects `MTVEC` or `STVEC`

For interrupts, M-mode/S-mode routing considers:

- privilege level
- global interrupt enable
- source enable
- source pending
- delegation

## Atomic operations

LR/SC reservation state is kept by `Cpu`.

An LR instruction records the address. A matching SC succeeds and clears the
reservation. Other guest operations should invalidate reservations; the current
single-hart model uses a single address reservation.

AMO and LR/SC must be aligned and are currently limited by the supported
RV64 A subset.

## No_std boundary

The library can compile without `std`. It uses:

- `alloc`
- `hashbrown`
- no_host_console assumptions

The executable and debugger require `std`.
