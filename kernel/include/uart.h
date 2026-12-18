#pragma once

#include <stddef.h>

#include "types.h"

void uart_init(void);
/* Parses the DTB for /chosen -> stdout-path, falls back to 0x10000000. */
void uart_init_from_dtb(const void *dtb);
void uart_putc(u8 c);
void uart_puts(const char *s);
