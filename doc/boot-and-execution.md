# Boot and Execution

## M-mode boot

The plain binary path is:

```text
load_binary()
  → Mmu::new()/Mmu::from_dram()
  → Cpu::new(entry)
  → privilege = M
  → SATP = bare
  → PC = entry or DRAM_BASE
  → SP = DRAM_END
```

The built-in machine-code Fibonacci demo uses this path.

M-mode guest ECALL `a7 = 93` halts the VM. This is an emulator convention,
not a full Linux exit ABI.

## S-mode boot

The S-mode boot path is:

```text
load ELF
  → copy PT_LOAD segments to DRAM
  → write generated DTB to 0x86000000
  → a0 = 0
  → a1 = 0x86000000
  → MEPC = ELF entry
  → MEDELEG = exception delegation mask
  → start CPU in S-mode
```

The guest starts at `0x80200000` for the supplied C kernel.

The Rust boot setup is intended to match a simple OpenSBI-like supervisor
handoff. In a real firmware design, M-mode firmware would perform hardware
discovery before starting S-mode.

## DTB handoff

The Rust DTB generator places:

- memory
- CPU
- CLINT
- PLIC
- UART
- boot arguments
- stdout path

The DTB is intentionally minimal. Linux or xv6 require a more complete,
version-specific platform description.

## Instruction fetch

Every step translates the guest PC through Sv39 unless the CPU is in M-mode or
SATP is bare.

A fetch fault becomes `InstructionPageFault` or an instruction access fault.

## Interrupt timing

Before decoding an instruction, `Cpu::step()` synchronizes:

- CLINT machine timer
- SSTC supervisor timer compare
- UART/Plic external interrupt
- CLINT software interrupt

This polling model makes the emulator easy to understand but is not real-time.

## Debugger

The debugger is host-side only.

It can:

- step
- run N instructions
- continue
- toggle breakpoints
- edit registers
- inspect memory
- inspect CSRs
- reset CPU state

Reset preserves guest DRAM and device state. It recreates CPU and CSR state.
