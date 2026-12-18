#pragma once

#include <stddef.h>
#include <stdint.h>

#include "types.h"

struct page_table;

/*
 * Sv39 MMU driver: build a flat identity map and enable paging.
 */

void mmu_init(void);

/* Pointer to the active root page table. */
struct page_table *mmu_root(void);
