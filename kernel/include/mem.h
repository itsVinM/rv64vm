#pragma once

#include <stddef.h>

#include "types.h"

void *kmalloc(usize n);
void *kzalloc(usize n);
void kfree(void *p);

usize mem_used(void);
usize mem_capacity(void);
usize mem_allocs(void);
