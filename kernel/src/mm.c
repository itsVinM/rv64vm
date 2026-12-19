#include "kernel.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

extern unsigned char _end[];

/* ──────────────────────── heap allocator ──────────────────────── */

#define HeapSize (64u * 1024u)

struct block {
    usize size;   /* usable bytes (excludes header) */
    int free_;
    struct block *next;
    u8 _pad[8];   /* pad to 16-byte boundary */
};

enum { BlockHdrSize = sizeof(struct block) };

static alignas(16) u8 heap_raw[HeapSize];
static struct block *heap_list = NULL;
static usize heap_used = 0;   /* tracks payload bytes allocated */
static usize heap_allocs = 0;

_Static_assert(BlockHdrSize % 16 == 0, "block header must be 16-byte aligned");

static void heap_init(void)
{
    struct block *list = (struct block *)heap_raw;
    list->size = HeapSize - BlockHdrSize;
    list->free_ = 1;
    list->next = NULL;
    heap_list = list;
    heap_used = 0;
    heap_allocs = 0;
}

void *kmalloc(usize n)
{
    if (!heap_list)
        heap_init();

    if (n == 0)
        n = 1;
    n = (n + 15) & ~(usize)15;

    for (struct block *cur = heap_list; cur; cur = cur->next) {
        if (cur->free_ && cur->size >= n) {
            /* split if remainder is large enough for another block + payload */
            if (cur->size >= n + BlockHdrSize + 16) {
                struct block *split =
                    (struct block *)((u8 *)cur + BlockHdrSize + n);
                split->size = cur->size - n - BlockHdrSize;
                split->free_ = 1;
                split->next = cur->next;
                cur->next = split;
                cur->size = n;
            }
            cur->free_ = 0;
            heap_used += cur->size;
            heap_allocs++;
            return cur + 1;
        }
    }

    kprintf("kmalloc: out of memory (%zu bytes requested)\n", n);
    return NULL;
}

void *kzalloc(usize n)
{
    void *p = kmalloc(n);
    if (p)
        memset(p, 0, n);
    return p;
}

void kfree(void *p)
{
    if (!p)
        return;

    struct block *blk = ((struct block *)p) - 1;
    blk->free_ = 1;
    heap_used -= blk->size;

    /* coalesce with next */
    while (blk->next && blk->next->free_) {
        blk->size += BlockHdrSize + blk->next->size;
        blk->next = blk->next->next;
    }

    /* coalesce with previous */
    struct block *prev = NULL;
    for (struct block *cur = heap_list; cur && cur != blk; cur = cur->next)
        prev = cur;

    if (prev && prev->free_) {
        prev->size += BlockHdrSize + blk->size;
        prev->next = blk->next;
    }
}

usize mem_used(void)
{
    return heap_used;
}

usize mem_capacity(void)
{
    return HeapSize;
}

usize mem_allocs(void)
{
    return heap_allocs;
}

/* ──────────────────────── Sv39 MMU ──────────────────────── */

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

static uint64_t __attribute__((unused)) pte_address(const struct page_table_entry *e)
{
    return (e->value >> 10) << 12;
}

static void pte_set(struct page_table_entry *e, uint64_t pa, uint64_t flags)
{
    e->value = ((pa >> 12) << 10) | flags | PAGE_VALID;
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

/* Walks down all 3 Sv39 levels, allocating intermediate tables as needed,
 * and installs a leaf PTE for a single 4 KiB page. */
void mmu_map_4k(struct page_table *root, u64 va, u64 pa, u64 flags)
{
    struct page_table *l1 = resolve_next_level(&root->entries[vpn2(va)]);
    struct page_table *l0 = resolve_next_level(&l1->entries[vpn1(va)]);

    pte_set(&l0->entries[vpn0(va)], pa,
            flags | PAGE_ACCESSED | PAGE_DIRTY);
}

void mmu_init(void)
{
    s_root_table = allocate_page_table();

    /* S-mode identity map — no PAGE_USER: S-mode cannot access U pages
     * unless SUM is set, and kernel code/data should not be U-accessible. */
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

/* Guard page demo: map one 4K page, write to it (OK), then fault on the
 * next unmapped page.  The fault traps to trap_handler which panics with
 * a register dump — this is the expected outcome.
 *
 * We map at 0xC000_0000 because root entries [0] and [2] are already used
 * by the 1 GiB gigapages in mmu_init(); entries [3..511] are free. */
void guard_page_demo(void)
{
    struct page_table *root = mmu_root();
    const u64 map_flags = PAGE_READ | PAGE_WRITE | PAGE_EXECUTE |
                          PAGE_GLOBAL | PAGE_ACCESSED | PAGE_DIRTY;

    /* Map a single 4K page at 0xC000_0000 (not covered by gigapages). */
    const u64 page_va = 0xC0000000ULL;
    const u64 page_pa = 0x80000000ULL; /* identity-ish: map to start of DRAM */
    mmu_map_4k(root, page_va, page_pa, map_flags);
    __asm__ volatile("sfence.vma zero, zero" ::: "memory");

    kprintf("guard page demo: mapped 4K page 0x%lx -> 0x%lx\n", page_va, page_pa);

    /* Write to the mapped page — should succeed. */
    volatile u8 *p = (volatile u8 *)(uintptr_t)page_va;
    p[0] = 0x42;
    if (p[0] != 0x42)
        panic("guard", __LINE__, "mapped page write failed");
    kprintf("guard page demo: write to mapped page OK\n");

    /* Write to the next page (0xC000_1000) — intentionally unmapped.
     * Root entry [3] is invalid → store page fault → trap handler → panic. */
    kprintf("guard page demo: faulting on unmapped page at 0x%lx...\n",
            page_va + PageSize);
    volatile u8 *q = (volatile u8 *)(uintptr_t)(page_va + PageSize);
    *q = 0x43;
    kprintf("guard page demo: UNEXPECTED — unmapped write succeeded\n");
}
