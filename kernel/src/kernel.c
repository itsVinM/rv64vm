#include "kernel.h"

extern char _bss_start[];
extern char _bss_end[];
extern char __global_pointer$[];
extern u64 _stack_canary[];

#define STACK_CANARY 0xDEADBEEFCAFEBABEULL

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

    /* 3. Install S-mode trap handler (trap_entry trampoline) */
    csr_write(CSR_STVEC, (u64)(uintptr_t)trap_entry);

    /* Check stack canary */
    if (_stack_canary[0] != STACK_CANARY)
        panic("kernel", __LINE__, "stack smashed");

    /* UART from DTB (falls back to 0x10000000 on parse failure) */
    uart_init_from_dtb((const void *)(uintptr_t)dtb);

    /* Enable Sv39 identity mapping */
    mmu_init();

    /* Initialize timer interrupts (enables SIE + STIE, arms first tick) */
    timer_init();

    kprintf("rv64vm C kernel: boot complete\n");
    kprintf("  hartid=%lu  dtb=0x%p\n", hartid, (void *)(uintptr_t)dtb);
    kprintf("  kernel @ 0x%p  dram 0x%p..0x%p\n",
            (void *)0x80200000UL, (void *)0x80000000UL, (void *)0x88000000UL);

    self_tests();

    kprintf("kernel: all tests passed\n");

    /* Enable UART RX interrupts for the shell */
    uart_irq_enable();

    /* Enter the kernel shell */
    shell();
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

    const uptr bits = (uptr)a | (uptr)b | (uptr)c;
    if ((bits & 15u) != 0)
        panic("kernel", __LINE__, "alignment check failed");
    kprintf("[self-test] alignment: ok\n");

    u32 *p = (u32 *)kmalloc(64);
    for (usize i = 0; i < 16; i++)
        p[i] = (u32)((u64)i * i * 2654435761ull);
    for (usize i = 0; i < 16; i++) {
        if (p[i] != (u32)((u64)i * i * 2654435761ull))
            panic("kernel", __LINE__, "dram readback failed at %u", (unsigned)i);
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
                panic("kernel", __LINE__, "memset failed at byte %u", (unsigned)i);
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
                panic("kernel", __LINE__, "memcpy failed at byte %u", (unsigned)i);
        }
        kprintf("ok");
    }
    kprintf("\n");
}

/* Simple string compare. */
static int streq(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a++ != *b++)
            return 0;
    }
    return *a == *b;
}

/* Parse a hex number from *pp, advancing pp past the digits.
 * Returns 0 if no hex digits found.  Accepts optional 0x/0X prefix. */
static u64 parse_hex(const char **pp)
{
    const char *p = *pp;
    /* Skip optional 0x / 0X prefix */
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
        p += 2;
    u64 v = 0;
    int got = 0;
    while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') ||
           (*p >= 'A' && *p <= 'F')) {
        int d;
        if (*p >= '0' && *p <= '9')
            d = *p - '0';
        else if (*p >= 'a' && *p <= 'f')
            d = *p - 'a' + 10;
        else
            d = *p - 'A' + 10;
        v = v * 16 + (u64)d;
        got = 1;
        p++;
    }
    *pp = p;
    return got ? v : 0;
}

/* Kernel shell: read commands over UART, echo, execute. */
void shell(void)
{
    char line[128];
    usize pos = 0;

    kprintf("\nrv64vm kernel shell\n");
    kprintf("Type 'help' for commands\n");

    for (;;) {
        kprintf("shell> ");

        pos = 0;
        for (;;) {
            int c = uart_getc();
            if (c < 0) {
                /* No data — wait for an interrupt (timer or UART RX) */
                __asm__ volatile("wfi");
                continue;
            }

            /* Echo */
            uart_putc((u8)c);

            /* Handle control characters */
            if (c == '\r' || c == '\n') {
                kprintf("\n");
                line[pos] = '\0';
                break;
            }
            if (c == 0x7f || c == 0x08) {
                /* Backspace */
                if (pos > 0) {
                    pos--;
                    uart_putc(' ');
                    uart_putc(0x08);
                }
                continue;
            }
            if (c < 0x20)
                continue; /* ignore other control characters */

            if (pos < sizeof(line) - 1) {
                line[pos++] = (char)c;
            }
        }

        /* Skip empty lines */
        if (pos == 0)
            continue;

        /* help */
        if (streq(line, "help")) {
            kprintf("Commands: help regs mem ticks reboot shutdown\n");
        }
        /* regs — show key S-mode CSRs */
        else if (streq(line, "regs")) {
            kprintf("  sstatus=0x%lx  sie=0x%lx  sip=0x%lx\n",
                    csr_read(CSR_SSTATUS), csr_read(CSR_SIE), csr_read(CSR_SIP));
            kprintf("  sepc =0x%lx  scause=0x%lx  stval =0x%lx\n",
                    csr_read(CSR_SEPC), csr_read(CSR_SCAUSE), csr_read(CSR_STVAL));
            kprintf("  satp =0x%lx  time =0x%lx\n",
                    csr_read(CSR_SATP), csr_read(CSR_TIME));
        }
        /* ticks — show timer tick count */
        else if (streq(line, "ticks")) {
            kprintf("  timer ticks: %lu\n", timer_ticks());
        }
        /* reboot / shutdown */
        else if (streq(line, "reboot") || streq(line, "shutdown")) {
            kprintf("  shutting down...\n");
            sbi_shutdown();
        }
        /* usermode — load and run a tiny U-mode program */
        else if (streq(line, "usermode")) {
            static const u32 user_code[] = {
                0x04000893, /* li a7, 64         (SYS_WRITE) */
                0x00100513, /* li a0, 1          (fd=stdout) */
                0xC00015B7, /* lui a1, 0xC0001   (sign-extends bit 31) */
                0x02059593, /* slli a1, a1, 32   (clear upper 32 bits) */
                0x0205D593, /* srli a1, a1, 32   (buf = 0xC0001000) */
                0x01300613, /* li a2, 19         (msg length) */
                0x00000073, /* ecall             (write) */
                0x05D00893, /* li a7, 93         (SYS_EXIT) */
                0x00000513, /* li a0, 0          (exit code) */
                0x00000073, /* ecall             (exit) */
            };
            static const char user_msg[] = "Hello from U-mode!\n";

            struct page_table *root = mmu_root();
            const u64 map_flags = (1ULL << 1) | (1ULL << 2) | (1ULL << 3) |
                                  (1ULL << 4) | /* PAGE_USER */
                                  (1ULL << 6) | (1ULL << 7);  /* ACCESSED | DIRTY */

            /* VA 0xC000_0000 → PA 0x8001_0000 (inside DRAM).
             * vpn2=3 (root entry [3] is free — not covered by gigapages).
             * Pages: 0 = code, 1 = message buffer, 2 = user stack. */
            mmu_map_4k(root, 0xC0000000ULL, 0x80010000ULL, map_flags);
            mmu_map_4k(root, 0xC0001000ULL, 0x80011000ULL, map_flags);
            mmu_map_4k(root, 0xC0002000ULL, 0x80012000ULL, map_flags);
            __asm__ volatile("sfence.vma zero, zero" ::: "memory");

            /* S-mode copies into (and syscalls read from) U pages require
             * sstatus.SUM; clear it again once we are back in S-mode. */
            csr_set(CSR_SSTATUS, 1ULL << 18);

            /* Copy user program to 0xC000_0000 */
            u8 *dst = (u8 *)(uintptr_t)0xC0000000ULL;
            for (int i = 0; i < (int)sizeof(user_code); i++)
                dst[i] = ((const u8 *)user_code)[i];
            /* Copy message to 0xC000_1000 */
            u8 *msg_dst = (u8 *)(uintptr_t)0xC0001000ULL;
            for (int i = 0; i < (int)sizeof(user_msg); i++)
                msg_dst[i] = user_msg[i];

            kprintf("  entering U-mode at 0xC0000000...\n");
            enter_user_mode(0xC0000000ULL, 0xC0003000ULL); /* sp = top of stack page */
            csr_clear(CSR_SSTATUS, 1ULL << 18);
            kprintf("  back from U-mode\n");
        }
        /* mem <addr> [n] — dump n 32-bit words from addr (hex) */
        else if (streq(line, "mem") ||
                 (line[0] == 'm' && line[1] == 'e' && line[2] == 'm' && line[3] == ' ')) {
            const char *arg = (streq(line, "mem")) ? line + 3 : line + 4;
            while (*arg == ' ')
                arg++;

            u64 addr = parse_hex(&arg);
            if (addr == 0 && *arg != '0') {
                kprintf("  bad address\n");
                continue;
            }

            int n = 8;
            while (*arg == ' ')
                arg++;
            if (*arg >= '0' && *arg <= '9') {
                n = 0;
                while (*arg >= '0' && *arg <= '9') {
                    n = n * 10 + (*arg - '0');
                    arg++;
                }
            }

            kprintf("  mem dump at 0x%lx:\n", addr);
            for (int i = 0; i < n; i++) {
                if (i % 4 == 0)
                    kprintf("  %08lx:  ", addr + (u64)i * 4);
                u32 v = *(volatile u32 *)(uintptr_t)(addr + (u64)i * 4);
                kprintf("%08x ", v);
                if (i % 4 == 3)
                    kprintf("\n");
            }
            if (n % 4 != 0)
                kprintf("\n");
        }
        else {
            kprintf("  unknown command: %s\n", line);
        }
    }
}
