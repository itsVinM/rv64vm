#include "kernel.h"

/* ──────────────────────── 8250 UART ──────────────────────── */

enum {
    THR = 0,
    LSR = 5,
    LSR_TX_EMPTY = 1u << 5,
    LSR_DATA_READY = 1u << 0,
    DEFAULT_BASE = 0x10000000UL,
};

static volatile u8 *g_base = NULL;

void uart_init(void)
{
    if (!g_base)
        g_base = (volatile u8 *)(uintptr_t)DEFAULT_BASE;
}

void uart_init_from_dtb(const void *dtb)
{
    u64 addr = 0;

    if (dtb) {
        const u64 pa = (u64)(uintptr_t)dtb;
        struct dtb_addr found = dtb_find_uart(pa);
        if (found.valid)
            addr = found.addr;
    }

    g_base = (volatile u8 *)(uintptr_t)(addr ? addr : DEFAULT_BASE);
}

void uart_putc(u8 c)
{
    if (!g_base)
        uart_init();

    while (!(g_base[LSR] & LSR_TX_EMPTY))
        ;
    g_base[THR] = c;
}

void uart_puts(const char *s)
{
    while (*s)
        uart_putc((u8)*s++);
}

int uart_getc(void)
{
    if (!g_base)
        uart_init();

    if (!(g_base[LSR] & LSR_DATA_READY))
        return -1;

    return (int)g_base[THR];
}

void uart_irq_enable(void)
{
    if (!g_base)
        uart_init();
    /* Enable Received Data Available interrupt (IER bit 0) */
    g_base[1] = 0x01;
}

/* ──────────────────────── device tree ──────────────────────── */

enum {
    FDT_MAGIC      = 0xd00dfeed,
    FDT_BEGIN_NODE = 0x1,
    FDT_END_NODE   = 0x2,
    FDT_PROP       = 0x3,
    FDT_NOP        = 0x4,
    FDT_END        = 0x9,
};

struct fdt_header {
    u32 magic;
    u32 totalsize;
    u32 off_struct;
    u32 off_strings;
    u32 off_mem_rsvmap;
    u32 version;
    u32 last_comp_version;
    u32 boot_cpuid_phys;
    u32 size_dt_strings;
    u32 size_dt_struct;
};

static u32 be32(const void *p)
{
    const u8 *b = (const u8 *)p;
    return ((u32)b[0] << 24) | ((u32)b[1] << 16) |
           ((u32)b[2] << 8) | (u32)b[3];
}

static u64 be64(const void *p)
{
    const u8 *b = (const u8 *)p;
    return ((u64)be32(b) << 32) | be32(b + 4);
}

/* Advance past a length-padded blob, keeping 4-byte alignment. */
static const u8 *advance(const u8 *p, usize len)
{
    return (const u8 *)(((uintptr_t)p + len + 3) & ~(uintptr_t)3);
}

static int streq(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a++ != *b++)
            return 0;
    }
    return *a == *b;
}

static usize str_len(const char *s)
{
    usize n = 0;
    while (*s++)
        ++n;
    return n;
}

/* "/soc/serial@10000000" -> "serial@10000000" */
static const char *path_leaf(const char *path)
{
    const char *leaf = path;
    for (const char *s = path; *s; ++s) {
        if (*s == '/')
            leaf = s + 1;
    }
    return leaf;
}

struct dtb_addr dtb_find_uart(u64 dtb_pa)
{
    const u8 *base = (const u8 *)(uintptr_t)dtb_pa;
    const struct fdt_header *hdr = (const struct fdt_header *)base;

    if (be32(&hdr->magic) != FDT_MAGIC)
        return (struct dtb_addr){ 0, 0 };

    const u8 *structs = base + be32(&hdr->off_struct);
    const u8 *strings = base + be32(&hdr->off_strings);

    /* --- pass 1: read /chosen -> stdout-path ------------------------------ */
    char target[128] = { 0 };
    {
        int depth = 0;
        int chosen_depth = -1;
        const u8 *p = structs;

        for (;;) {
            const u32 tok = be32(p);
            p += 4;

            if (tok == FDT_END)
                break;

            switch (tok) {
            case FDT_BEGIN_NODE: {
                const char *name = (const char *)p;
                p = advance(p, str_len(name) + 1);
                ++depth;
                if (chosen_depth < 0 && streq(name, "chosen"))
                    chosen_depth = depth;
                break;
            }
            case FDT_END_NODE:
                if (depth == chosen_depth)
                    chosen_depth = -1;
                --depth;
                break;
            case FDT_PROP: {
                const u32 len = be32(p);
                const u32 nameoff = be32(p + 4);
                const char *pname = (const char *)(strings + nameoff);
                const u8 *val = p + 8;
                p = advance(p, 8 + len);

                if (depth == chosen_depth && streq(pname, "stdout-path")) {
                    const usize n = len < 127 ? len : 127;
                    for (usize i = 0; i < n; i++)
                        target[i] = (char)val[i];
                    target[n] = '\0';
                }
                break;
            }
            case FDT_NOP:
                break;
            default:
                return (struct dtb_addr){ 0, 0 }; /* malformed struct block */
            }
        }
    }

    if (target[0] == '\0')
        return (struct dtb_addr){ 0, 0 };

    /* strip ":115200"-style options suffix */
    for (char *t = target; *t; ++t) {
        if (*t == ':') {
            *t = '\0';
            break;
        }
    }

    const char *leaf = path_leaf(target);

    /* --- pass 2: find the node, read its "reg" property -------------------- */
    u64 addr = 0;
    {
        int depth = 0;
        int found_depth = -1;
        const u8 *p = structs;

        for (;;) {
            const u32 tok = be32(p);
            p += 4;

            if (tok == FDT_END)
                break;

            switch (tok) {
            case FDT_BEGIN_NODE: {
                const char *name = (const char *)p;
                p = advance(p, str_len(name) + 1);
                ++depth;
                if (found_depth < 0 && streq(name, leaf))
                    found_depth = depth;
                break;
            }
            case FDT_END_NODE:
                if (depth == found_depth)
                    found_depth = -1;
                --depth;
                break;
            case FDT_PROP: {
                const u32 len = be32(p);
                const u32 nameoff = be32(p + 4);
                const char *pname = (const char *)(strings + nameoff);
                const u8 *val = p + 8;
                p = advance(p, 8 + len);

                if (depth == found_depth && streq(pname, "reg")) {
                    /* #address-cells=2, #size-cells=2 on the virt root */
                    if (len >= 8)
                        addr = be64(val);
                    else if (len >= 4)
                        addr = be32(val);
                }
                break;
            }
            case FDT_NOP:
                break;
            default:
                return addr != 0 ? (struct dtb_addr){ 1, addr }
                                 : (struct dtb_addr){ 0, 0 };
            }
        }
    }

    if (addr == 0)
        return (struct dtb_addr){ 0, 0 };
    return (struct dtb_addr){ 1, addr };
}
