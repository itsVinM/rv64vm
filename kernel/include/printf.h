#pragma once

#include <stdarg.h>

/* Supported conversions: %c %s %d %i %u %x %X %p %b %%
 * Length modifiers: z (size_t), l, ll
 */
int kprintf(const char *fmt, ...);
int kvprintf(const char *fmt, va_list ap);
