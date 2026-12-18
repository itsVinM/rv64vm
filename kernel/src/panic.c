#include "panic.h"

#include <stdarg.h>

#include "printf.h"
#include "uart.h"

void panic(const char *file, int line, const char *fmt, ...)
{
    va_list ap;

    uart_puts("PANIC [");
    uart_puts(file);
    uart_putc(':');
    kprintf("%d", line);
    uart_puts("] ");

    va_start(ap, fmt);
    (void)kvprintf(fmt, ap);
    va_end(ap);

    uart_putc('\n');

    for (;;)
        __asm__ volatile("wfi");
}
