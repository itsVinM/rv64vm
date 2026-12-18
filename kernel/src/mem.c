#include "mem.h"

#include "printf.h"
#include "string.h"
#include "types.h"

#include <stdalign.h>

#define HeapSize (64u * 1024u)

struct block {
    usize size;   /* usable bytes (excludes header) */
    int free_;
    struct block *next;
    u8 _pad[8];   /* pad to 16-byte boundary */
};

enum {
    BlockHdrSize = sizeof(struct block),
};

static alignas(16) u8 heap_raw[HeapSize];
static struct block *heap_list = NULL;
static usize heap_used = 0;   /* tracks payload bytes allocated */
static usize heap_allocs = 0;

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

_Static_assert(BlockHdrSize % 16 == 0, "block header must be 16-byte aligned");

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
