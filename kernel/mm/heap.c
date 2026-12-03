#include "heap.h"
#include "pmm.h"
#include "debug.h"

struct block {
    uint32_t size;
    uint32_t free;
    struct block *next;
    uint32_t padding;  /* Keep payloads and split headers 16-byte aligned. */
};

static struct block *first;

void heap_init(void)
{
    first = (struct block *)pmm_alloc();
    assert(first, "No kernel heap page");
    first->size = PAGE_SIZE - sizeof(*first);
    first->free = 1;
}

/* Single-page, first-fit teaching heap. Call with IRQs disabled. */
void *kmalloc(uint32_t bytes)
{
    struct block *b;
    if (!bytes || bytes > PAGE_SIZE - sizeof(*first))
        return NULL;
    bytes = (bytes + 15) & ~15U;
    for (b = first; b; b = b->next) {
        if (!b->free || b->size < bytes)
            continue;
        if (b->size >= bytes + sizeof(*b) + 16) {
            struct block *tail = (struct block *)((uint8_t *)(b + 1) + bytes);
            tail->size = b->size - bytes - sizeof(*tail);
            tail->next = b->next;
            tail->free = 1;
            b->next = tail;
            b->size = bytes;
        }
        b->free = 0;
        return b + 1;
    }
    return NULL;
}

void kfree(void *ptr)
{
    struct block *b;
    if (!ptr)
        return;
    for (b = first; b && b + 1 != ptr; b = b->next)
        ;
    assert(b && !b->free, "Invalid kernel heap free");
    b->free = 1;
    for (b = first; b && b->next;) {
        if (b->free && b->next->free) {
            b->size += sizeof(*b) + b->next->size;
            b->next = b->next->next;
        } else {
            b = b->next;
        }
    }
}
