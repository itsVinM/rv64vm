#include "uart.h"

#include "dtb.h"
#include "types.h"

enum {
    /* 8250 UART on the virt platform, MMIO only. */
    THR = 0,
    LSR = 5,
    LSR_TX_EMPTY = 1u << 5,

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
