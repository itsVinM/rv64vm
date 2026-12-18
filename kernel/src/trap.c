#include "kernel.h"

static volatile u64 g_timer_ticks = 0;

u64 timer_ticks(void)
{
    return g_timer_ticks;
}

/* Handle U-mode ecall (syscall). Forward-declared for trap_handler. */
static void handle_syscall(void);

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

/* Print the S-mode trap-related CSRs so you can see CPU state at fault time. */
void trap_dump_regs(void)
{
    kprintf("  sstatus=0x%lx  sie=0x%lx  sip=0x%lx\n",
            csr_read(CSR_SSTATUS), csr_read(CSR_SIE), csr_read(CSR_SIP));
    kprintf("  sepc =0x%lx  scause=0x%lx  stval =0x%lx\n",
            csr_read(CSR_SEPC), csr_read(CSR_SCAUSE), csr_read(CSR_STVAL));
}

/* Initialize timer interrupts: enable STIE in sie, SIE in sstatus,
 * and schedule the first timer interrupt via SBI set_timer. */
void timer_init(void)
{
    /* Timer interval: ~1 million cycles per tick */
    const u64 interval = 1000000ULL;
    const u64 now = csr_read(CSR_TIME);

    sbi_set_timer(now + interval);

    /* Enable supervisor timer interrupt */
    csr_set(CSR_SIE, 1ULL << 5);   /* STIE */
    csr_set(CSR_SSTATUS, 1ULL << 1); /* SIE */
}

__attribute__((interrupt("supervisor")))
void trap_handler(void)
{
    const u64 cause = csr_read(CSR_SCAUSE);
    const u64 epc   = csr_read(CSR_SEPC);
    const u64 tval  = csr_read(CSR_STVAL);

    const u64 IntBit = (u64)1 << 63;
    const u64 cause_code = cause & ~IntBit;

    if (cause & IntBit) {
        /* Interrupt */
        if (cause_code == 5 || cause_code == 7) {
            /* Supervisor timer interrupt */
            g_timer_ticks++;
            const u64 now = csr_read(CSR_TIME);
            kprintf("timer tick %lu at time=%lu (epc=%p)\n",
                    g_timer_ticks, now, (void *)(uintptr_t)epc);

            /* Re-arm the timer for the next tick */
            timer_init();

            /* Return to interrupted context */
            __asm__ volatile("sret" ::: "memory");
        }
        if (cause_code == 11) {
            /* External interrupt (UART RX via PLIC IRQ 10)
             * Drain any pending UART RX bytes.  The shell polls uart_getc(),
             * so we just need to wake up — no explicit PLIC claim needed
             * for this simple VM. */
            __asm__ volatile("sret" ::: "memory");
        }
        kprintf("unhandled interrupt cause=%lu\n", cause_code);
    } else {
        kprintf("exception: %s\n", trap_exception_name(cause_code));

        /* Handle U-mode ecall (syscall) */
        if (cause_code == 8) {
            handle_syscall();
            /* sepc already advanced by handle_syscall, sret to U-mode */
            __asm__ volatile("sret" ::: "memory");
        }
    }

    trap_dump_regs();
    panic("trap", 0, "cause=%lu epc=%p tval=%p",
          cause_code, (void *)(uintptr_t)epc, (void *)(uintptr_t)tval);
}

/* Enter U-mode: set sepc, set SPP=0 in sstatus, sret. */
__attribute__((naked))
void enter_user_mode(u64 entry, u64 sp)
{
    __asm__ volatile(
        "mv sp, %1\n"            /* user stack pointer */
        "csrr t0, sstatus\n"     /* read sstatus */
        "andi t0, t0, ~(1 << 8)\n" /* clear SPP → U-mode */
        "ori t0, t0, (1 << 7)\n"    /* set SPIE → enable interrupts on sret */
        "csrw sstatus, t0\n"     /* write back */
        "csrw sepc, %0\n"        /* user entry point */
        "sret\n"
        : : "r"(entry), "r"(sp)
        : "t0"
    );
}

/* Handle U-mode ecall (syscall).  Convention:
 *   a7 = syscall number
 *   a0, a1, a2 = arguments
 *   Return value in a0.
 *   Advances sepc by 4 so sret returns past the ecall. */
static void handle_syscall(void)
{
    u64 a7, a0, a1, a2;
    __asm__ volatile("mv %0, a7" : "=r"(a7));
    __asm__ volatile("mv %0, a0" : "=r"(a0));
    __asm__ volatile("mv %0, a1" : "=r"(a1));
    __asm__ volatile("mv %0, a2" : "=r"(a2));

    u64 ret = 0;

    if (a7 == 93) {
        /* SYS_EXIT: return to kernel shell with exit code in a0 */
        kprintf("user exited with code %lu\n", a0);
        ret = 0;
    } else if (a7 == 64) {
        /* SYS_WRITE: write a0 bytes from buffer a1 to fd a2 (only fd=1) */
        if (a2 == 1) {
            const char *buf = (const char *)(uintptr_t)a1;
            for (u64 i = 0; i < a0; i++)
                uart_putc((u8)buf[i]);
        }
        ret = a0;
    } else {
        kprintf("unknown syscall %lu\n", a7);
        ret = (u64)-1;
    }

    /* Set return value in a0 */
    __asm__ volatile("mv a0, %0" : : "r"(ret));

    /* Advance sepc past the ecall instruction */
    u64 sepc = csr_read(CSR_SEPC);
    csr_write(CSR_SEPC, sepc + 4);
}
