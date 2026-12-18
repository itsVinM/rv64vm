#include "trap.h"

#include "csr.h"
#include "panic.h"
#include "types.h"

const char *trap_exception_name(u64 code)
{
    switch (code) {
    case 0:  return "inst addr misaligned";
    case 1:  return "inst access fault";
    case 2:  return "illegal instruction";
    case 3:  return "breakpoint";
    case 4:  return "load addr misaligned";
    case 5:  return "load access fault";
    case 6:  return "store addr misaligned";
    case 7:  return "store access fault";
    case 8:  return "ecall from U-mode";
    case 9:  return "ecall from S-mode";
    case 11: return "ecall from M-mode";
    case 12: return "inst page fault";
    case 13: return "load page fault";
    case 15: return "store page fault";
    default: return "unknown";
    }
}

__attribute__((interrupt("supervisor")))
void trap_handler(void)
{
    const u64 cause = csr_read(CSR_SCAUSE);
    const u64 epc   = csr_read(CSR_SEPC);
    const u64 tval  = csr_read(CSR_STVAL);

    const u64 IntBit = (u64)1 << 63;

    const char *name = (cause & IntBit) ? "interrupt" : trap_exception_name(cause);

    panic("trap", 0, "%s cause=%lu epc=%p tval=%p",
          name, (unsigned long)(cause & ~IntBit),
          (void *)(uintptr_t)epc,
          (void *)(uintptr_t)tval);
}
