# Phase 4: OS Compatibility

Phase 4 is the milestone that turns RV64VM from a bare-metal emulator into a
platform capable of running reusable supervisor kernels and operating systems.

It is separate from CPU/device correctness. The work is large enough to require
defined milestones, conformance targets and a compatibility matrix.

## Compatibility target

The first target is an xv6-riscv build because it exercises:

- S-mode startup
- trap handling
- Sv39
- SBI or firmware services
- UART
- VirtIO block or disk fallback
- timer and external interrupts
- multiprocessing

The second target is Linux.

Linux adds:

- compressed kernel loading
- initramfs
- a more complete DTB
- SBI specification coverage
- PLIC and UART drivers
- VirtIO MMIO
- multiple harts
- SMP ordering
- more complete timing and interrupt behavior

## Milestone 4.1: RISC-V compressed instructions

Linux and modern toolchains compile with compressed instruction support.

### Deliverables

- decode 16-bit instruction fetch
- add `Inst::Compressed`
- decode quadrant 0, 1 and 2 encodings
- execute `C.ADDI4SPN`
- execute `C.LW/C.LD/C.SW/C.SD`
- execute `C.ADDI/C.J/C.JAL/C.LI/C.ADDI16SP/C.LUI`
- execute `C.SRLI/C.SRAI/C.ANDI/C.SUB/C.XOR/C.OR/C.AND`
- execute `C.JR/C.MV/C.EBREAK/C.JALR/C.ADD`
- decode `C.LWSP/C.LDSP/C.SDSP/C.SDSP`
- validate reserved encodings
- update PC increment from 2 or 4 bytes
- support instruction-address alignment

### Implementation detail

The CPU fetch path must distinguish 16-bit and 32-bit instructions.

RISC-V instruction lengths are determined by low bits:

- `11xx` is commonly 32 bits
- `00/01/10` are 16-bit encodings

The existing MMU fetch function reads 32 bits. It must instead perform a
16-bit fetch and promote valid instruction encodings into the executor.

A compressed instruction counts as one source instruction and can be
independent of guest PC increment.

### Acceptance tests

- encode/decode every RV64 C opcode family
- verify PC is incremented by 2
- verify compressed loads/stores respect alignment
- compare register results against a C-instruction reference
- execute a kernel compiled with `-march=rv64gc`

## Milestone 4.2: Complete interrupt and hart model

### Deliverables

- one CPU context per hart
- hart startup and stop states
- per-hart CLINT MSIP
- per-hart MTIMECMP
- per-hart counters
- per-hart S-mode trap state
- per-hart PLIC contexts
- SBI `hart_start`, `hart_stop`, `hart_status`
- IPI source propagation

### Host architecture

The current `Vm` owns one `Cpu`. The first multi-hart design should keep:

```text
Vm
  ├─ harts: Vec<Hart>
  ├─ shared Bus
  └─ scheduling policy

Hart
  ├─ Cpu
  └─ halted/stopped state
```

The bus should remain shared, with synchronized devices.

The straightforward host implementation is a round-robin step loop. Each hart
gets one guest step before switching. More advanced scheduling can come later.

### CLINT changes

The current CLINT fields need per-hart arrays:

- `mtime`
- `mtimecmp[N]`
- `msip[N]`

`mtime` is global and should increment according to the VM clock policy.

### PLIC changes

Each hart needs M and S contexts. PLIC claim and completion must depend on the
claiming context, not just a global pending mask.

### Acceptance tests

- start hart 1 from hart 0
- deliver software IPI
- stop and restart a hart
- verify independent PC/register/CSR state
- verify independent timer compare
- verify M/S PLIC context claims

## Milestone 4.3: SBI specification

The SBI implementation must evolve from a host convenience API into a
versioned, specification-style interface.

### Required extensions

#### BASE

- specification version
- implementation ID
- implementation version
- extension probe
- MVENDORID
- MARCHID
- MIMPID

#### TIME

- `set_timer(stime_value)`
- SSTC interaction

#### IPI

- `send_ipi(hart_mask, hart_mask_base)`
- clear IPIs on affected harts

#### RFENCE

- `remote_fence_i`
- `remote_sfence_vma`
- `remote_sfence_vma_asid`
- hart-mask semantics

#### HSM

- hart start
- hart stop
- hart status
- suspend

#### SRST

- system reset
- system shutdown
- return behavior

#### DBCN

- console write
- console read
- console write byte
- guest physical output buffers

### SBI result semantics

All SBI calls should return:

```rust
struct SbiResult {
    error: u64,
    value: u64,
}
```

For M-mode firmware emulation, distinguish:

- success
- unsupported extension
- invalid parameter
- denied
- already available

Guest pointer lengths must be checked by S-mode access methods or marked
invalid when crossing privilege boundaries.

### Hart-mask semantics

Hart masks cannot be treated as no-ops.

Use:

- mask value
- optional mask base
- a hart count
- per-hart pending state

For hart mask base `-1`, apply the mask to harts using the mask as a list.

### Acceptance tests

- SBI probe list
- base value conformance
- timer arbitration
- IPI delivery
- RFENCE PC/ASID behavior
- reset/halt
- DBCN block/non-block semantics

## Milestone 4.4: DTB and boot contract

The DTB generator must support the boot contract consumed by xv6 and Linux.

### DTB requirements

- valid reservation map
- compatible root
- model
- memory node
- CPU nodes
- CPU interrupt-controller nodes
- CLINT compatible node
- PLIC compatible node
- UART compatible node
- VirtIO compatible node
- bootargs
- initrd start/end
- stdout path
- chosen node
- timebase-frequency
- hart IDs

### Linux-specific metadata

- Linux kernel loaded at its expected physical address
- initrd loaded outside kernel and marked reserved
- bootargs identify console and root
- PLIC interrupt cells match Linux expectations
- UART clock and compatible values match the selected UART driver
- memory node excludes MMIO and reserved regions
- `/cpus/cpu@*` entries match hart count

### Boot contract

The VM should define a formal enum or struct instead of setting registers in
`main.rs` directly:

```text
HartBootInfo {
    hartid
    dtb_address
    entry
    mode
    sp
}
```

M-mode and S-mode boot setup should share this contract.

### Acceptance tests

- parse generated DTB with a real parser
- verify Linux and xv6 selected device paths
- verify initrd reservation
- verify one-hart and many-hart DTBs
- verify bootargs escaping

## Milestone 4.5: VirtIO compatibility

VirtIO MMIO needs more precise version 1 behavior.

### Required improvements

- complete status state machine
- device feature negotiation
- no device-features for unsupported options
- queue ready validation
- queue alignment
- ring wraparound
- descriptor next-chain cycles
- descriptor length bounds
- status descriptor length
- used ring flags
- queue notify
- interrupt status ACK
- interrupt source PLIC integration

### Block-device behavior

For xv6, implement the expected block request structures:

- request type
- reserved fields
- sector
- data buffer
- status

For Linux, preserve Linux VirtIO feature negotiation behavior and ensure guest
driver memory is read/written consistently.

### Persistence

Disk persistence already exists through `--disk`. OS compatibility work should:

- load sparse disk images
- preserve backing files
- support read-only disks
- flush writes on shutdown
- verify image length
- add disk CRC or test fixtures

### Acceptance tests

- descriptor chain across 16/32/64 byte boundaries
- invalid descriptor head
- ring wraparound
- out-of-bounds guest address
- read-only/flush unsupported request handling
- disk persistence across VM runs

## Milestone 4.6: xv6 boot

xv6-riscv is the first operating-system target.

### Required guest behavior

- `MRET` and S-mode boot handoff
- timer interrupts
- supervisor external interrupts
- Sv39 large-page and leaf-page behavior
- SFENCE.VMA
- FENCE.I
- PLIC UART/IRQ handling
- VirtIO block or an alternate disk model
- ECALL

### Boot phases

1. load xv6 kernel ELF
2. start hart 0 in S-mode
3. install `STVEC`
4. enable paging
5. initialize console
6. initialize VirtIO
7. initialize PLIC
8. initialize timer
9. enter scheduler
10. boot init process
11. run xv6 shell

### Acceptance criteria

- no interpreter trap on normal kernel startup
- UART shell appears
- process creation works
- page tables are modified correctly
- filesystem reads work
- timer preemption works
- `ls`, `cat`, and a simple process test execute

## Milestone 4.7: Linux boot

Linux is more demanding than xv6.

### Required implementation

- RV64GC decoding
- SSTC or legacy timer fallback
- SBI or firmware boot services
- complete Sv39 translation behavior
- PLIC Linux driver compatibility
- ns16550a UART compatibility
- VirtIO MMIO block or initrd support
- page-aligned initrd loading
- SMP support
- DTB compatible nodes

### Suggested boot path

Use Linux compressed kernel loading rather than ELF loading when required.

```text
host
  → load Image or gzip/Image
  → place in DRAM
  → load initramfs
  → construct DTB
  → start hart 0
  → pass DTB in a1
  → enter kernel
```

The boot contract should support:

- flat `Image`
- gzip-compressed Image
- optional ELF
- initramfs
- append bootargs

### Acceptance criteria

- Linux reaches uncompressed kernel entry
- DTB and memory setup succeeds
- SBI console works
- timer interrupt works
- PLIC external interrupts work
- UART console appears
- initramfs is reachable
- system reaches shell
- disk/virtio smoke test works

## Milestone 4.8: Conformance test infrastructure

For OS compatibility, unit tests are insufficient.

### Guest golden images

Create small RISC-V guest binaries that verify:

- compressed instruction behavior
- paging
- traps
- LR/SC
- AMO
- timer
- UART
- IPI
- PLIC
- VirtIO

### Differential reference

Use a reference emulator or selected official architecture tests:

- register state
- PC
- privilege state
- CSRs
- memory after instruction
- trap cause and trap value

### Golden trace format

Each trace entry should contain:

```text
PC
instruction
privilege
register changes
CSR changes
memory changes
trap
```

This makes bugs attributable to one architectural subsystem.

## Recommended implementation order

1. Compressed instructions
2. Trap value and exception conformance
3. PLIC/SBI timer behavior
4. Hart support
5. IPI and RFENCE
6. xv6 boot
7. VirtIO conformance
8. Linux DTB
9. Linux boot
10. SMP and initrd

## Exit criteria

Phase 4 is complete only when:

- xv6 boots and runs shell/process/filesystem tests
- Linux boots to an interactive shell
- multiple harts can be started and receive IPIs
- RV64GC instructions execute through conformance tests
- SBI calls have versioned, deterministic behavior
- DTB and device compatibility are documented
- disk I/O survives VM restarts
- OS boot is automated in a single test command
