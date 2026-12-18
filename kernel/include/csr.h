#pragma once

#include <stdint.h>

/*
 * RISC-V CSR numbers.
 */

enum csr {
    CSR_SSTATUS  = 0x100,
    CSR_STVEC    = 0x105,
    CSR_SIP      = 0x144,
    CSR_SATP     = 0x180,
    CSR_SEPC     = 0x141,
    CSR_SCAUSE   = 0x142,
    CSR_STVAL    = 0x143,
    CSR_MSTATUS  = 0x300,
    CSR_MTVEC    = 0x305,
    CSR_MSCRATCH = 0x340,
    CSR_MEPC     = 0x341,
    CSR_MCAUSE   = 0x342,
    CSR_MTVAL    = 0x343,
    CSR_MHARTID  = 0xF14,
};

/*
 * Bare CSR access primitives.  static inline so every call site compiles to
 * a single csr* instruction with no function-call overhead.
 */

static inline uint64_t csr_read(enum csr reg)
{
    uint64_t val;
    __asm__ volatile("csrr %0, %1" : "=r"(val) : "i"(reg));
    return val;
}

static inline void csr_write(enum csr reg, uint64_t val)
{
    __asm__ volatile("csrw %1, %0" :: "r"(val), "i"(reg) : "memory");
}

static inline void csr_set(enum csr reg, uint64_t bits)
{
    __asm__ volatile("csrs %1, %0" :: "r"(bits), "i"(reg) : "memory");
}

static inline void csr_clear(enum csr reg, uint64_t bits)
{
    __asm__ volatile("csrc %1, %0" :: "r"(bits), "i"(reg) : "memory");
}
