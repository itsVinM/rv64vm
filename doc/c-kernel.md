# C Bare-Metal Kernel

## Purpose

The C kernel is a guest-side demonstration and development target. It does not
run on a real host OS.

It validates:

- S-mode boot
- DTB access
- 8250 UART
- SBI timer calls
- trap handling
- Sv39 setup
- heap allocation
- U-mode entry
- a small command shell

## Reset entry

`_start()` in `kernel/src/kernel.c` is in `.text.entry` and marked naked.

The reset sequence:

1. set the global pointer
2. set the stack pointer
3. call `kmain`
4. stop in `WFI` if `kmain` returns

This code is minimal because the Rust VM supplies `sp == 0` at reset and no
compiler-generated stack memory access is valid before `_start` initializes SP.

## `kmain`

`kmain(hartid, dtb)`:

1. clears `.bss`
2. writes the stack canary
3. installs `STVEC`
4. discovers UART from the DTB
5. initializes Sv39
6. initializes timer interrupts
7. runs self-tests
8. enables UART RX interrupts
9. enters the shell

## Linker layout

`kernel/linker.ld` places the executable at `0x80200000`.

It creates:

- `.text`
- `.rodata`
- `.data`
- `.bss`
- 64 KiB stack
- stack canary
- `_end`

The page-table frame arena starts after the kernel image and stack.

## Sv39 implementation

`kernel/src/mm.c` contains:

- a 64 KiB C heap
- a first-fit block list
- block splitting
- block coalescing
- a 1 MiB page-table frame arena
- three-level page-table construction

`mmu_init()` installs:

- gigapage entry 0 for low memory
- gigapage entry 2 for DRAM identity mapping
- `SATP.MODE = SV39`
- root PPN

User-mode demonstration pages are inserted into free root entries.

The kernel marks most demonstration mappings R/W/X/U and sets A/D, although
future work should separate executable, writable and user-readable permissions.

## Heap

The heap implementation is educational.

Strengths:

- 16-byte payload alignment
- first-fit policy
- splitting
- coalescing
- allocation counters

Missing safeguards:

- per-block guards
- corruption detection
- overflow-safe size arithmetic for all public callers
- a red-zone or debug allocator
- thread and interrupt synchronization

## Trap handling

`trap_handler()` is an S-mode interrupt/exception handler.

It handles:

- supervisor timer interrupts
- external interrupts
- U-mode ECALL
- unknown-exception panic

Timer interrupts:

1. increment a timer counter
2. read cycle/time
3. call SBI to re-arm
4. execute `SRET`

U-mode ECALL handling:

- reads A7, A0, A1 and A2
- implements `SYS_WRITE`
- implements `SYS_EXIT`
- advances `SEPC`
- executes `SRET`

## UART and shell

`kernel/src/io.c`:

- parses `/chosen/stdout-path`
- finds the UART node
- reads the DTB `reg` property
- implements polling TX/RX
- implements UART receive IRQ enable

The shell supports:

- `help`
- `regs`
- `ticks`
- `reboot`
- `shutdown`
- `usermode`
- `mem`

Shell input is line-oriented and backs off with `WFI` while no input is ready.

## SBI wrapper

`kernel/src/sbi.c` uses inline assembly ECALL instructions and passes:

- extension ID in A7
- function ID in A6
- arguments in A0/A1/A2

The wrapper currently covers:

- legacy PUTCHAR
- legacy GETCHAR
- legacy shutdown
- TIME
- IPI
- HSM
