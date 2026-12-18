#pragma once

#include <stddef.h>

/* Provided by string.c.  GCC may emit implicit calls to these even under
 * -ffreestanding (block moves, zero-initialisation). */
void *memset(void *s, int c, size_t n);
void *memcpy(void *dst, const void *src, size_t n);
