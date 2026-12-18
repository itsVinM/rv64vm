#include "kernel.h"

#include <stdarg.h>
#include <stdint.h>

/* ──────────────────────── printf ──────────────────────── */

static void putc(char c)
{
    uart_putc((u8)c);
}

static void print_u64(u64 v, unsigned base, int upper, int minw, char pad)
{
    char buf[65];
    int i = 0;

    if (v == 0)
        buf[i++] = '0';
    while (v) {
        const u64 d = v % base;
        v /= base;
        buf[i++] = (char)(d < 10 ? '0' + d : (upper ? 'A' : 'a') + (d - 10));
    }

    int n = i;
    while (n < minw) {
        putc(pad);
        ++n;
    }
    while (i)
        putc(buf[--i]);
}

static void print_int(long v, int minw, char pad)
{
    if (v < 0) {
        putc('-');
        v = -v;
    }
    print_u64((u64)v, 10, 0, minw, pad);
}

int kvprintf(const char *fmt, va_list ap)
{
    int count = 0;

    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            putc(*fmt);
            count++;
            continue;
        }
        fmt++;

        int minw = 0;
        char pad = ' ';
        if (*fmt == '0') {
            pad = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            minw = minw * 10 + (*fmt - '0');
            fmt++;
        }

        int is_long = 0;
        int is_size_t = 0;
        if (*fmt == 'z') {
            is_size_t = 1;
            fmt++;
        } else if (*fmt == 'l') {
            is_long = 1;
            fmt++;
            if (*fmt == 'l') {
                is_long = 2;
                fmt++;
            }
        }

        switch (*fmt) {
        case 'c':
            putc((char)va_arg(ap, int));
            count++;
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            while (*s) {
                putc(*s++);
                count++;
            }
            break;
        }
        case 'd':
        case 'i':
            if (is_long == 2)
                print_int(va_arg(ap, long long), minw, pad);
            else if (is_long)
                print_int(va_arg(ap, long), minw, pad);
            else
                print_int(va_arg(ap, int), minw, pad);
            count++;
            break;
        case 'u':
            if (is_size_t)
                print_u64(va_arg(ap, usize), 10, 0, minw, pad);
            else if (is_long == 2)
                print_u64(va_arg(ap, unsigned long long), 10, 0, minw, pad);
            else if (is_long)
                print_u64(va_arg(ap, unsigned long), 10, 0, minw, pad);
            else
                print_u64(va_arg(ap, unsigned), 10, 0, minw, pad);
            count++;
            break;
        case 'x':
            if (is_size_t)
                print_u64(va_arg(ap, usize), 16, 0, minw, pad);
            else if (is_long == 2)
                print_u64(va_arg(ap, unsigned long long), 16, 0, minw, pad);
            else if (is_long)
                print_u64(va_arg(ap, unsigned long), 16, 0, minw, pad);
            else
                print_u64(va_arg(ap, unsigned), 16, 0, minw, pad);
            count++;
            break;
        case 'X':
            if (is_size_t)
                print_u64(va_arg(ap, usize), 16, 1, minw, pad);
            else if (is_long == 2)
                print_u64(va_arg(ap, unsigned long long), 16, 1, minw, pad);
            else if (is_long)
                print_u64(va_arg(ap, unsigned long), 16, 1, minw, pad);
            else
                print_u64(va_arg(ap, unsigned), 16, 1, minw, pad);
            count++;
            break;
        case 'p':
            print_u64((u64)(uintptr_t)va_arg(ap, void *), 16, 0, 0, ' ');
            count++;
            break;
        case 'b':
            if (is_long == 2)
                print_u64(va_arg(ap, unsigned long long), 2, 0, minw, pad);
            else if (is_long)
                print_u64(va_arg(ap, unsigned long), 2, 0, minw, pad);
            else
                print_u64(va_arg(ap, unsigned), 2, 0, minw, pad);
            count++;
            break;
        case '%':
            putc('%');
            count++;
            break;
        default:
            putc('%');
            putc(*fmt);
            count += 2;
            break;
        }
    }

    return count;
}

int kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int ret = kvprintf(fmt, ap);
    va_end(ap);
    return ret;
}

/* ──────────────────────── panic ──────────────────────── */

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

/* ──────────────────────── string ──────────────────────── */

void *memset(void *s, int c, size_t n)
{
    unsigned char *p = (unsigned char *)s;

    /* align to word boundary */
    while (n && ((uintptr_t)p & 7)) {
        *p++ = (unsigned char)c;
        n--;
    }

    /* build a word filled with the target byte */
    uint64_t word = 0;
    for (int i = 0; i < 8; i++)
        word = (word << 8) | (uint8_t)c;

    /* store whole words */
    {
        uint64_t *wp = (uint64_t *)p;
        size_t words = n / 8;
        while (words--)
            *wp++ = word;
        p = (unsigned char *)wp;
    }

    /* store trailing bytes */
    n %= 8;
    while (n--)
        *p++ = (unsigned char)c;

    return s;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;

    /* align destination to word boundary */
    while (n && ((uintptr_t)d & 7)) {
        *d++ = *s++;
        n--;
    }

    /* copy whole words */
    {
        uint64_t *dw = (uint64_t *)d;
        const uint64_t *sw = (const uint64_t *)s;
        size_t words = n / 8;
        while (words--)
            *dw++ = *sw++;
        d = (unsigned char *)dw;
        s = (const unsigned char *)sw;
    }

    /* copy trailing bytes */
    n %= 8;
    while (n--)
        *d++ = *s++;

    return dst;
}
