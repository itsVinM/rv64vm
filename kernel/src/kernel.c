#include "types.h"

#include "csr.h"
#include "mem.h"
#include "mmu.h"
#include "panic.h"
#include "printf.h"
#include "sbi.h"
#include "string.h"
#include "trap.h"
#include "uart.h"

extern char _bss_start[];
extern char _bss_end[];
extern char __global_pointer$[];
extern u64 _stack_canary[];

#define STACK_CANARY 0xDEADBEEFCAFEBABEULL

void kmain(u64 hartid, u64 dtb);
static void self_tests(void);

/*
 * Reset entry point.  The VM boots us in S-mode at 0x80200000.
 * a0 = hartid, a1 = dtb physical address.
 *
 * Naked: the VM gives us sp == 0, so not a single compiler-generated
 * instruction may touch memory until we point sp at the real stack.
 */
__attribute__((section(".text.entry"), naked))
void _start(void)
{
    __asm__ volatile(
        ".option push\n"
        ".option norelax\n"
        "   la      gp, __global_pointer$\n"
        ".option pop\n"
        ".option push\n"
        ".option norelax\n"
        "   la      sp, _stack_top\n"
        ".option pop\n"
        "   call    kmain\n"
        "1: wfi\n"
        "   j       1b\n");
}

void kmain(u64 hartid, u64 dtb)
{
    /* 1. Zero BSS before anything touches globals */
    for (char *p = _bss_start; p < _bss_end; ++p)
        *p = 0;

    /* 2. Write stack canary */
    _stack_canary[0] = STACK_CANARY;

    /* 3. Install S-mode trap handler */
    csr_write(CSR_STVEC, (u64)(uintptr_t)trap_handler);

    /* Check stack canary */
    if (_stack_canary[0] != STACK_CANARY)
        panic("kernel", __LINE__, "stack smashed");

    /* UART from DTB (falls back to 0x10000000 on parse failure) */
    uart_init_from_dtb((const void *)(uintptr_t)dtb);

    /* Enable Sv39 identity mapping */
    mmu_init();

    kprintf("rv64vm C kernel: boot complete\n");
    kprintf("  hartid=%lu  dtb=0x%p\n", hartid,
            (void *)(uintptr_t)dtb);
    kprintf("  kernel @ 0x%p  dram 0x%p..0x%p\n",
            (void *)0x80200000UL,
            (void *)0x80000000UL,
            (void *)0x88000000UL);

    self_tests();

    kprintf("kernel: all tests passed\n");
    kprintf("kernel: spinning forever (no SBI scheduler)\n");
    for (;;)
        __asm__ volatile("wfi");
}

static void self_tests(void)
{
    const u64 v = 0xdeadbeefULL;

    kprintf("[self-test] arithmetic: 3*7=%d  84/5=%d  84%%5=%d  1<<24=%lu\n",
            3 * 7, 84 / 5, 84 % 5, (unsigned long)(1u << 24));
    kprintf("[self-test] bitops: 0xdead^0xbeef=0x%x  ~0u=0x%lx  v&0xf=0x%x\n",
            (unsigned)(0xdeadu ^ 0xbeefu), (unsigned long)~0ul,
            (unsigned)(v & 0xf));

    void *a = kzalloc(32);
    void *b = kmalloc(1024);
    void *c = kmalloc(4096);
    kprintf("[self-test] kmalloc: a=0x%p b=0x%p c=0x%p\n", a, b, c);
    kprintf("[self-test] heap: %zu/%zu bytes used across %zu allocs\n",
            mem_used(), mem_capacity(), mem_allocs());

    const uptr bits =
        (uptr)a | (uptr)b | (uptr)c;
    if ((bits & 15u) != 0)
        panic("kernel", __LINE__, "alignment check failed");
    kprintf("[self-test] alignment: ok\n");

    u32 *p = (u32 *)kmalloc(64);
    for (usize i = 0; i < 16; i++)
        p[i] = (u32)((u64)i * i * 2654435761ull);
    for (usize i = 0; i < 16; i++) {
        if (p[i] != (u32)((u64)i * i * 2654435761ull))
            panic("kernel", __LINE__, "dram readback failed at %u",
                  (unsigned)i);
    }
    kprintf("[self-test] dram readback: ok\n");

    /* test kfree + coalescing */
    kfree(b);
    void *d = kmalloc(512);
    kprintf("[self-test] kfree: freed b=%p, new d=%p\n", b, d);

    kprintf("[self-test] memset: ");
    {
        u8 *m = (u8 *)kmalloc(128);
        memset(m, 0xAB, 128);
        for (usize i = 0; i < 128; i++) {
            if (m[i] != 0xAB)
                panic("kernel", __LINE__, "memset failed at byte %u",
                      (unsigned)i);
        }
        kprintf("ok");
    }
    kprintf("\n[self-test] memcpy: ");
    {
        u8 src[64], dst[64];
        for (usize i = 0; i < 64; i++)
            src[i] = (u8)(i * 3 + 7);
        memcpy(dst, src, 64);
        for (usize i = 0; i < 64; i++) {
            if (dst[i] != src[i])
                panic("kernel", __LINE__, "memcpy failed at byte %u",
                      (unsigned)i);
        }
        kprintf("ok");
    }
    kprintf("\n");
}
