#pragma once

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/* ── basic types ────────────────────────────────────────────────── */

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

typedef size_t   usize;
typedef uintptr_t uptr;

typedef int8_t   i8;
typedef int16_t  i16;
typedef int32_t  i32;
typedef int64_t  i64;

typedef ptrdiff_t isize;
typedef intptr_t iptr;

/* ── RISC-V CSR access ──────────────────────────────────────────── */

enum csr {
    CSR_SSTATUS  = 0x100,
    CSR_SIE      = 0x104,   /* S-mode interrupt enable  */
    CSR_STVEC    = 0x105,
    CSR_SEPC     = 0x141,
    CSR_SCAUSE   = 0x142,
    CSR_STVAL    = 0x143,
    CSR_SIP      = 0x144,
    CSR_SATP     = 0x180,
    CSR_MSTATUS  = 0x300,
    CSR_MTVEC    = 0x305,
    CSR_MSCRATCH = 0x340,
    CSR_MEPC     = 0x341,
    CSR_MCAUSE   = 0x342,
    CSR_MTVAL    = 0x343,
    CSR_MHARTID  = 0xF14,
    CSR_TIME     = 0xC01,   /* time (read-only, = cycle count in this VM) */
    CSR_STIMECMP = 0x14D,   /* S-mode timer compare (SSTC) */
    CSR_MENVCFG  = 0x30A,   /* M-mode env config (STCE bit 63 enables SSTC) */
};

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

/* ── declarations ───────────────────────────────────────────────── */

void _start(void) __attribute__((section(".text.entry"), naked));
void kmain(u64 hartid, u64 dtb);

/* UART */
void uart_init(void);
void uart_init_from_dtb(const void *dtb);
void uart_putc(u8 c);
void uart_puts(const char *s);
/* Returns next received byte, or -1 if none available (non-blocking). */
int uart_getc(void);
/* Enable UART receive-data-available interrupt (IER bit 0). */
void uart_irq_enable(void);

/* Shell */
void shell(void);

/* device tree */
struct dtb_addr { int valid; u64 addr; };
struct dtb_addr dtb_find_uart(u64 dtb_pa);

/* printf */
int kprintf(const char *fmt, ...);
int kvprintf(const char *fmt, va_list ap);

/* panic */
void panic(const char *file, int line, const char *fmt, ...)
    __attribute__((noreturn));
#define KPANIC(...) panic(__FILE__, __LINE__, __VA_ARGS__)

/* string (global C linkage: gcc may emit implicit calls under -ffreestanding) */
void *memset(void *s, int c, size_t n);
void *memcpy(void *dst, const void *src, size_t n);

/* heap allocator */
void *kmalloc(usize n);
void *kzalloc(usize n);
void kfree(void *p);
usize mem_used(void);
usize mem_capacity(void);
usize mem_allocs(void);

/* Sv39 MMU */
struct page_table;
void mmu_init(void);
struct page_table *mmu_root(void);
void mmu_map_4k(struct page_table *root, u64 va, u64 pa, u64 flags);

/* SBI */
struct sbi_ret { u64 error; u64 value; };
struct sbi_ret sbi_call(u64 ext, u64 fid, u64 a0, u64 a1, u64 a2);
struct sbi_ret sbi_set_timer(u64 stime);
struct sbi_ret sbi_send_ipi(u64 hmask);
struct sbi_ret sbi_hart_start(u64 hartid, u64 entry, u64 priv);

/* Legacy SBI v0.1 (eid = 0x1) */
enum {
    SBI_EXT_LEGACY    = 0x1,
    SBI_FID_PUTCHAR   = 1,
    SBI_FID_GETCHAR   = 2,
    SBI_FID_CLEAR_IPI = 3,
    SBI_FID_SHUTDOWN  = 8,
};
struct sbi_ret sbi_putchar(u8 c);
struct sbi_ret sbi_getchar(void);
struct sbi_ret sbi_shutdown(void);
struct sbi_ret sbi_clear_ipi(void);

/* trap */
void trap_handler(void);
void trap_dump_regs(void);

/* timer */
void timer_init(void);
u64 timer_ticks(void);

/* User mode */
void enter_user_mode(u64 entry, u64 sp);

/* demo */
void guard_page_demo(void);
