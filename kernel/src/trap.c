#include "kernel.h"

/* Saved register state on trap entry.  x[i] lives at byte offset i * 8;
 * x[0] is unused, x[2] holds the interrupted context's sp. */
struct trap_frame {
    u64 x[32];
};

/* trap_dispatch() return codes (a0 from the call in trap_entry). */
#define TRAP_RETURN        0u
#define TRAP_EXIT_TO_SHELL 1u

static volatile u64 g_timer_ticks = 0;

u64 timer_ticks(void)
{
    return g_timer_ticks;
}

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

/* Trap entry trampoline (installed in stvec).
 *
 * On entry from U-mode sscratch holds the kernel stack pointer; from S-mode
 * sscratch is 0.  Swap sp with sscratch to land on the kernel stack (or swap
 * straight back for an S-mode trap), save all GPRs into a trap_frame on the
 * kernel stack, and call the C dispatcher with a pointer to that frame.
 *
 * trap_dispatch returns TRAP_RETURN to resume the interrupted context, or
 * TRAP_EXIT_TO_SHELL after a U-mode SYS_EXIT.  The latter restores the S-mode
 * caller saved in the frame (sp/ra/s-registers) and jumps back into shell(). */
__attribute__((naked, aligned(4)))
void trap_entry(void)
{
    __asm__ volatile(
        "csrrw sp, sscratch, sp\n"
        "bnez sp, 1f\n"
        "csrrw sp, sscratch, sp\n"
        "1:\n"
        "addi sp, sp, -256\n"
        "sd x1, 8(sp)\n"
        "sd x3, 24(sp)\n"
        "sd x4, 32(sp)\n"
        "sd x5, 40(sp)\n"
        "sd x6, 48(sp)\n"
        "sd x7, 56(sp)\n"
        "sd x8, 64(sp)\n"
        "sd x9, 72(sp)\n"
        "sd x10, 80(sp)\n"
        "sd x11, 88(sp)\n"
        "sd x12, 96(sp)\n"
        "sd x13, 104(sp)\n"
        "sd x14, 112(sp)\n"
        "sd x15, 120(sp)\n"
        "sd x16, 128(sp)\n"
        "sd x17, 136(sp)\n"
        "sd x18, 144(sp)\n"
        "sd x19, 152(sp)\n"
        "sd x20, 160(sp)\n"
        "sd x21, 168(sp)\n"
        "sd x22, 176(sp)\n"
        "sd x23, 184(sp)\n"
        "sd x24, 192(sp)\n"
        "sd x25, 200(sp)\n"
        "sd x26, 208(sp)\n"
        "sd x27, 216(sp)\n"
        "sd x28, 224(sp)\n"
        "sd x29, 232(sp)\n"
        "sd x30, 240(sp)\n"
        "sd x31, 248(sp)\n"
        /* x2 (original sp): from sscratch for a U-mode trap, frame+256
         * for an S-mode trap (where the swap-back left sscratch == 0). */
        "csrr x4, sscratch\n"
        "bnez x4, 2f\n"
        "addi x4, sp, 256\n"
        "2:\n"
        "sd x4, 16(sp)\n"
        /* Save SPP in the unused x[0] slot: 0 = interrupted U-mode,
         * 1 = interrupted S-mode.  Use it instead of the live sstatus.SPP
         * so nested traps in the dispatcher cannot confuse the return path. */
        "csrr x4, sstatus\n"
        "andi x4, x4, 0x100\n"
        "sd x4, 0(sp)\n"
        /* sscratch tracks the kernel stack pointer only while in U-mode;
         * keep it 0 in S-mode so nested S-mode traps use the current stack. */
        "csrw sscratch, zero\n"
        "mv a0, sp\n"
        "call trap_dispatch\n"
        "bnez a0, 5f\n"
        /* Resume the interrupted context.  Set sscratch for the next trap:
         * U-mode needs the kernel stack pointer, S-mode expects 0. */
        "ld t0, 0(sp)\n"
        "bnez t0, 3f\n"
        "addi t0, sp, 256\n"
        "csrw sscratch, t0\n"
        "j 4f\n"
        "3:\n"
        "csrw sscratch, zero\n"
        "4:\n"
        "ld x1, 8(sp)\n"
        "ld x3, 24(sp)\n"
        "ld x4, 32(sp)\n"
        "ld x5, 40(sp)\n"
        "ld x6, 48(sp)\n"
        "ld x7, 56(sp)\n"
        "ld x8, 64(sp)\n"
        "ld x9, 72(sp)\n"
        "ld x10, 80(sp)\n"
        "ld x11, 88(sp)\n"
        "ld x12, 96(sp)\n"
        "ld x13, 104(sp)\n"
        "ld x14, 112(sp)\n"
        "ld x15, 120(sp)\n"
        "ld x16, 128(sp)\n"
        "ld x17, 136(sp)\n"
        "ld x18, 144(sp)\n"
        "ld x19, 152(sp)\n"
        "ld x20, 160(sp)\n"
        "ld x21, 168(sp)\n"
        "ld x22, 176(sp)\n"
        "ld x23, 184(sp)\n"
        "ld x24, 192(sp)\n"
        "ld x25, 200(sp)\n"
        "ld x26, 208(sp)\n"
        "ld x27, 216(sp)\n"
        "ld x28, 224(sp)\n"
        "ld x29, 232(sp)\n"
        "ld x30, 240(sp)\n"
        "ld x31, 248(sp)\n"
        "ld sp, 16(sp)\n"
        "sret\n"
        /* TRAP_EXIT_TO_SHELL: discard the frame and return to the S-mode
         * caller of enter_user_mode().  a/t registers are caller-saved. */
        "5:\n"
        "csrw sscratch, zero\n"
        /* take_s_trap cleared SIE on the U-mode ecall; re-enable S-mode
         * interrupts (timer/UART) before resuming the shell. */
        "li t0, 2\n"
        "csrs sstatus, t0\n"
        "ld x1, 8(sp)\n"
        "ld x8, 64(sp)\n"
        "ld x9, 72(sp)\n"
        "ld x18, 144(sp)\n"
        "ld x19, 152(sp)\n"
        "ld x20, 160(sp)\n"
        "ld x21, 168(sp)\n"
        "ld x22, 176(sp)\n"
        "ld x23, 184(sp)\n"
        "ld x24, 192(sp)\n"
        "ld x25, 200(sp)\n"
        "ld x26, 208(sp)\n"
        "ld x27, 216(sp)\n"
        "addi sp, sp, 256\n"
        "jr x1\n");
}

/* Handle U-mode ecall (syscall).  POSIX-style ABI:
 *   a7 = syscall number
 *   a0 = fd (SYS_WRITE) / exit code (SYS_EXIT)
 *   a1 = buffer address (SYS_WRITE)
 *   a2 = byte count (SYS_WRITE)
 * Returns TRAP_RETURN to sret back to U-mode, or TRAP_EXIT_TO_SHELL after
 * SYS_EXIT.  The return value is written into the saved a0 slot. */
static u64 handle_syscall(struct trap_frame *tf)
{
    const u64 nr = tf->x[17];   /* a7 */
    const u64 a0 = tf->x[10];   /* a0 */
    const u64 a1 = tf->x[11];   /* a1 */
    const u64 a2 = tf->x[12];   /* a2 */
    u64 ret = 0;

    if (nr == 93) {
        /* SYS_EXIT: caller (trap_entry) resumes the shell */
        kprintf("user exited with code %lu\n", a0);
        return TRAP_EXIT_TO_SHELL;
    } else if (nr == 64) {
        /* SYS_WRITE: write a2 bytes from buffer a1 to fd a0 (only fd=1) */
        if (a0 == 1) {
            const char *buf = (const char *)(uintptr_t)a1;
            for (u64 i = 0; i < a2; i++)
                uart_putc((u8)buf[i]);
            ret = a2;
        } else {
            kprintf("sys_write: bad fd %lu\n", a0);
            ret = (u64)-1;
        }
    } else {
        kprintf("unknown syscall %lu\n", nr);
        ret = (u64)-1;
    }

    tf->x[10] = ret;   /* return value in a0 */
    csr_write(CSR_SEPC, csr_read(CSR_SEPC) + 4);   /* skip the ecall */
    return TRAP_RETURN;
}

/* C trap dispatcher, called by trap_entry with the saved frame. */
u64 trap_dispatch(struct trap_frame *tf)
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
            return TRAP_RETURN;
        }
        if (cause_code == 11) {
            /* External interrupt (UART RX via PLIC IRQ 10)
             * Drain any pending UART RX bytes.  The shell polls uart_getc(),
             * so we just need to wake up — no explicit PLIC claim needed
             * for this simple VM. */
            return TRAP_RETURN;
        }
        kprintf("unhandled interrupt cause=%lu\n", cause_code);
        return TRAP_RETURN;
    }

    /* Exception: ecall from U-mode is a syscall. */
    if (cause_code == 8)
        return handle_syscall(tf);

    kprintf("exception: %s\n", trap_exception_name(cause_code));
    trap_dump_regs();
    panic("trap", 0, "cause=%lu epc=%p tval=%p",
          cause_code, (void *)(uintptr_t)epc, (void *)(uintptr_t)tval);
}

/* Enter U-mode: remember the kernel sp in sscratch for trap_entry, clear SPP
 * so sret drops to U-mode, set SPIE (bit 5) and SUM (bit 18), switch to the
 * user stack and sret to the user entry point.  Arguments arrive in a0/a1. */
__attribute__((naked))
void enter_user_mode(u64 entry, u64 sp)
{
    (void)entry;
    (void)sp;
    __asm__ volatile(
        "csrw sscratch, sp\n"    /* kernel stack pointer for the next U trap */
        "csrw sepc, a0\n"        /* user entry point */
        "csrr t0, sstatus\n"
        "li t1, -0x101\n"        /* clear SPP (bit 8) -> return to U-mode */
        "and t0, t0, t1\n"
        "li t1, 0x40020\n"       /* SPIE (bit 5) | SUM (bit 18) */
        "or t0, t0, t1\n"
        "csrw sstatus, t0\n"
        "mv sp, a1\n"            /* switch to the user stack */
        "sret\n");
}
