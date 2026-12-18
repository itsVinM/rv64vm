use crate::traps::TrapCause;
use std::cell::Cell;

pub const UART_BASE: u64 = 0x1000_0000;
pub const UART_END: u64 = 0x1000_0FFF;

// 8250 UART register offsets (DLAB=0)
const THR: u64 = 0; // TX (write) / RX (read)
const IER: u64 = 1; // Interrupt Enable
const IIR: u64 = 2; // Interrupt Identification (read)
const FCR: u64 = 2; // FIFO Control (write)
const LCR: u64 = 3; // Line Control
const MCR: u64 = 4; // Modem Control
const LSR: u64 = 5; // Line Status
const MSR: u64 = 6; // Modem Status

const UART_LSR_TX_EMPTY: u8 = 1 << 5;
const UART_LSR_TX_EMPTY_ALL: u8 = 1 << 6;
const UART_LSR_DATA_READY: u8 = 1 << 0;

const UART_IIR_RDA: u8 = 0x04; // Received Data Available interrupt

const RX_BUF_SIZE: usize = 256;

pub struct Uart {
    out_buf: [u8; 4096],
    out_len: usize,
    ier: u8,
    lcr: u8,
    mcr: u8,
    // Receive path
    rx_buf: [u8; RX_BUF_SIZE],
    rx_head: usize, // write index (host injects here)
    rx_tail: Cell<usize>, // read index (kernel reads RHR here)
}

impl Uart {
    pub fn new() -> Self {
        Self {
            out_buf: [0; 4096],
            out_len: 0,
            ier: 0,
            lcr: 0,
            mcr: 0,
            rx_buf: [0; RX_BUF_SIZE],
            rx_head: 0,
            rx_tail: Cell::new(0),
        }
    }

    pub fn read8(&self, offset: u64) -> Result<u8, TrapCause> {
        match offset {
            THR => self.rhr_read(),
            IER => Ok(self.ier),
            IIR => Ok(self.iir_read()),
            LCR => Ok(self.lcr),
            MCR => Ok(self.mcr),
            LSR => Ok(self.lsr_read()),
            MSR => Ok(0xF0), // DCDC +RI + DSR + CTS asserted
            _ => Ok(0),
        }
    }
    pub fn flush(&mut self) -> &str {
        if self.out_len == 0 {
            return "";
        }
        let s = core::str::from_utf8(&self.out_buf[..self.out_len]).unwrap_or("");
        self.out_len = 0;
        s
    }
    pub fn write8(&mut self, offset: u64, value: u8) -> Result<(), TrapCause> {
        match offset {
            THR => self.thr_write(value),
            IER => self.ier_write(value),
            LCR => self.lcr_write(value),
            MCR => self.mcr_write(value),
            FCR => Ok(()), // ignore FIFO control
            _ => Ok(()),
        }
    }
    /// Host injects a received byte into the UART RX FIFO.
    /// Called from main.rs when stdin has input available.
    pub fn rx_write(&mut self, byte: u8) {
        let next = (self.rx_head + 1) % RX_BUF_SIZE;
        if next != self.rx_tail.get() {
            // room in buffer
            self.rx_buf[self.rx_head] = byte;
            self.rx_head = next;
        }
        // else: buffer full, drop byte (overrun)
    }
    pub fn rx_pending(&self) -> bool {
        self.rx_head != self.rx_tail.get()
    }

    fn rhr_read(&self) -> Result<u8, TrapCause> {
        if self.rx_head == self.rx_tail.get() {
            Ok(0)
        } else {
            let byte = self.rx_buf[self.rx_tail.get()];
            // Advance tail on read — read8 takes &self, so we use Cell for interior mutability.
            self.rx_tail.set((self.rx_tail.get() + 1) % RX_BUF_SIZE);
            Ok(byte)
        }
    }

    /// Advance RX tail after kernel has consumed the byte from RHR.
    #[allow(dead_code)]
    pub fn rx_consume(&mut self) {
        if self.rx_head != self.rx_tail.get() {
            self.rx_tail.set((self.rx_tail.get() + 1) % RX_BUF_SIZE);
        }
    }

    fn iir_read(&self) -> u8 {
        if (self.ier & 0x01) != 0 && self.rx_pending() {
            UART_IIR_RDA // Received Data Available
        } else {
            0x01 // No interrupt pending
        }
    }

    fn lsr_read(&self) -> u8 {
        let mut lsr = UART_LSR_TX_EMPTY | UART_LSR_TX_EMPTY_ALL;
        if self.rx_pending() {
            lsr |= UART_LSR_DATA_READY;
        }
        lsr
    }

    #[allow(dead_code)]
    fn thr_read(&self) -> Result<u8, TrapCause> {
        // Reads THR when DLAB=0 — actually RHR.  Kept for compatibility.
        self.rhr_read()
    }

    fn thr_write(&mut self, value: u8) -> Result<(), TrapCause> {
        if self.out_len < self.out_buf.len() {
            self.out_buf[self.out_len] = value;
            self.out_len += 1;
        }
        Ok(())
    }

    fn ier_write(&mut self, value: u8) -> Result<(), TrapCause> {
        self.ier = value & 0x0F; // only lower 4 bits are valid
        Ok(())
    }

    fn lcr_write(&mut self, value: u8) -> Result<(), TrapCause> {
        self.lcr = value;
        Ok(())
    }

    fn mcr_write(&mut self, value: u8) -> Result<(), TrapCause> {
        self.mcr = value & 0x1F; // only lower 5 bits are valid
        Ok(())
    }

    /// Returns true if a receive-data-available interrupt should be signaled to the CPU.
    pub fn rx_irq_pending(&self) -> bool {
        (self.ier & 0x01) != 0 && self.rx_pending()
    }
}
