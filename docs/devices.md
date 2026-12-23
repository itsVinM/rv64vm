# Devices

## Physical memory

The bus dispatches guest physical addresses to:

| Address range | Device |
|---|---|
| `0x02000000...0x020fffff` | CLINT |
| `0x0c000000...0x0fffffff` | PLIC |
| `0x10000000...0x10000fff` | UART |
| `0x10001000...0x10001fff` | VirtIO |
| `0x80000000...0x87ffffff` | DRAM |

## CLINT

The CLINT model provides:

- `mtime`
- `mtimecmp`
- MSIP

One host instruction advance maps to one guest `mtime` increment.

Machine timer interrupts are enabled by `MIE`/`MTIP`. SSTC timers also update
the supervisor timer compare state.

The implementation is a single-hart model. Multiple-hart support requires:

- one context per hart
- independent software interrupts
- independent timer compares
- startup/halt state per hart

## PLIC

The PLIC model supports:

- source priority
- source pending
- M/S enable masks
- M/S thresholds
- M/S claim registers
- completed/claim clearing

Sources include:

- UART receive: IRQ 10
- VirtIO block: IRQ 2

The PLIC implementation should maintain separate M and S claim contexts and
deny a claim below threshold or priority threshold.

## UART

The UART is an 8250-style subset.

Registers include:

- RHR/THR
- IER
- IIR
- LCR
- MCR
- LSR
- MSR

Host stdin is injected through `Uart::rx_write()`. Guest reads consume bytes
from the RX FIFO.

RX IRQ is active only when:

- IER bit 0 is set
- RX FIFO is not empty

Output is buffered and returned to the host via `Vm::read_uart()`.

## VirtIO block

The VirtIO block model uses:

- 64 MiB RAM-backed disk
- MMIO feature negotiation
- queue size
- descriptor table
- available ring
- used ring
- request header
- data buffer
- status byte

On queue notify:

1. read the available ring index
2. identify descriptor heads
3. validate guest addresses
4. read request header
5. read/modify the guest disk
6. write the used ring
7. set PLIC pending IRQ 2

Host persistence is available through `--disk`.

The implementation must continue to validate ring wraparound, queue bounds,
descriptor length, descriptor flags and guest memory boundaries.

## DTB

The Rust DTB writer is a minimal FDT builder.

It emits:

- root compatible/model
- `/chosen` boot arguments and stdout
- memory node
- CPU node
- interrupt controller
- CLINT
- PLIC
- UART

For Linux, the DTB must describe the platform more completely and must match
the kernel's expected compatible strings and interrupt layout.
