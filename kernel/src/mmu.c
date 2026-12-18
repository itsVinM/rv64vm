#include "mmu.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "csr.h"
#include "panic.h"
#include "types.h"

extern unsigned char _end[];

/*
 * Sv39 MMU: flat identity map via two 1 GiB superpages in the root table.
 *
 *   vpn2 = 0 -> [0x0000000000000000 .. 0x000000003FFFFFFF] MMIO
 *   vpn2 = 2 -> [0x0000000080000000 .. 0x00000000BFFFFFFF] DRAM
 */

enum page_flags {
    PAGE_VALID    = 1ULL << 0,
    PAGE_READ     = 1ULL << 1,
    PAGE_WRITE    = 1ULL << 2,
    PAGE_EXECUTE  = 1ULL << 3,
    PAGE_USER     = 1ULL << 4,
    PAGE_GLOBAL   = 1ULL << 5,
    PAGE_ACCESSED = 1ULL << 6,
    PAGE_DIRTY    = 1ULL << 7,
};

enum {
    PageSize = 4096,
    SatpModeSv39 = 8ULL << 60,
};

struct page_table_entry {
    uint64_t value;
};

struct page_table {
    struct page_table_entry entries[512];
} __attribute__((aligned(PageSize)));

static struct page_table *s_root_table = NULL;

/* Bump allocator for page-table frames above the kernel image (_end). */
static usize s_bytes_used = 0;
enum { ArenaBytes = 1024 * 1024 };

static int pte_is_valid(const struct page_table_entry *e)
{
    return (e->value & PAGE_VALID) != 0;
}

static int __attribute__((unused)) pte_is_leaf(const struct page_table_entry *e)
{
    const uint64_t rwx = PAGE_READ | PAGE_WRITE | PAGE_EXECUTE;
    return (e->value & rwx) != 0;
}

static void pte_set(struct page_table_entry *e, uint64_t pa, uint64_t flags)
{
    e->value = ((pa >> 12) << 10) | flags | PAGE_VALID;
}

static uint64_t __attribute__((unused)) pte_address(const struct page_table_entry *e)
{
    return (e->value >> 10) << 12;
}

static struct page_table *pte_child_table(const struct page_table_entry *e)
{
    return (struct page_table *)((e->value >> 10) << 12);
}

static usize vpn2(u64 va) { return (usize)((va >> 30) & 0x1FF); }
static usize vpn1(u64 va) { return (usize)((va >> 21) & 0x1FF); }
static usize vpn0(u64 va) { return (usize)((va >> 12) & 0x1FF); }

static struct page_table *allocate_page_table(void)
{
    const uintptr_t base =
        ((uintptr_t)_end + PageSize - 1) & ~(uintptr_t)(PageSize - 1);

    if (s_bytes_used + PageSize > ArenaBytes)
        panic("mmu", __LINE__, "frame arena exhausted");

    struct page_table *ptr = (struct page_table *)(base + s_bytes_used);
    s_bytes_used += PageSize;

    memset(ptr, 0, sizeof(*ptr));
    return ptr;
}

/* Walks down a level, allocating the intermediate table if needed. */
static struct page_table *resolve_next_level(struct page_table_entry *entry)
{
    if (!pte_is_valid(entry)) {
        struct page_table *new_table = allocate_page_table();
        pte_set(entry, (uintptr_t)new_table, PAGE_VALID);
        return new_table;
    }
    return pte_child_table(entry);
}

static void __attribute__((unused)) map_page(struct page_table *root, u64 va, u64 pa, u64 flags)
{
    struct page_table *l1 = resolve_next_level(&root->entries[vpn2(va)]);
    struct page_table *l0 = resolve_next_level(&l1->entries[vpn1(va)]);

    pte_set(&l0->entries[vpn0(va)], pa,
            flags | PAGE_ACCESSED | PAGE_DIRTY);
}

void mmu_init(void)
{
    s_root_table = allocate_page_table();

    const u64 map_flags = PAGE_READ | PAGE_WRITE | PAGE_EXECUTE |
                          PAGE_GLOBAL | PAGE_ACCESSED | PAGE_DIRTY;

    pte_set(&s_root_table->entries[0], 0x00000000ULL, map_flags);
    pte_set(&s_root_table->entries[2], 0x80000000ULL, map_flags);

    const u64 satp = SatpModeSv39 | ((uintptr_t)s_root_table >> 12);

    csr_write(CSR_SATP, satp);
    __asm__ volatile("sfence.vma zero, zero" ::: "memory");
}

struct page_table *mmu_root(void)
{
    return s_root_table;
}
