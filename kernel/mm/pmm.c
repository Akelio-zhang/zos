#include "pmm.h"
#include "elf_trace.h"
#include "debug.h"
#include "string.h"

#define PAGES (PHYS_LIMIT / PAGE_SIZE)
#define MB_MMAP (1U << 6)

extern uint8_t kernel_end[];
static uint8_t available[PAGES / 8], busy[PAGES / 8];

static unsigned int has(const uint8_t *bitmap, uint32_t page)
{
    return bitmap[page / 8] & (1U << (page % 8));
}

#ifdef ZOS_TEST_TRACE
int trace_frame_busy(uint32_t phys)
{
    return has(busy, phys / PAGE_SIZE);
}
#endif

static void mark(uint8_t *bitmap, uint32_t page, int set)
{
    if (set)
        bitmap[page / 8] |= 1U << (page % 8);
    else
        bitmap[page / 8] &= ~(1U << (page % 8));
}

/* Free only complete usable pages; reserve every page touched by a hole. */
static void span(uint64_t start, uint64_t length, int usable)
{
    uint64_t end;
    uint32_t first, last;

    if (!length || start >= PHYS_LIMIT)
        return;
    end = length > PHYS_LIMIT - start ? PHYS_LIMIT : start + length;
    first = ((uint32_t)start + (usable ? PAGE_SIZE - 1 : 0)) / PAGE_SIZE;
    last = ((uint32_t)end + (usable ? 0 : PAGE_SIZE - 1)) / PAGE_SIZE;
    for (; first < last; first++)
        mark(available, first, usable);
}

void pmm_init(const multiboot_t *boot)
{
    unsigned int pass;

    assert(boot && (boot->flags & MB_MMAP), "No Multiboot memory map");
    assert(!(boot->flags & (1U << 3)) || !boot->mods_count,
           "Boot modules are not supported");

    /* A reserved range wins even if it overlaps a usable entry. */
    for (pass = 0; pass < 2; pass++) {
        uint32_t offset = 0;
        while (offset < boot->mmap_length) {
            const uint32_t left = boot->mmap_length - offset;
            const mmap_entry_t *m = (const mmap_entry_t *)(boot->mmap_addr + offset);
            uint64_t start, length;

            assert(left >= sizeof(*m), "Truncated Multiboot memory map");
            assert(m->size >= sizeof(*m) - 4 && m->size <= left - 4,
                   "Bad Multiboot map entry");
            start = ((uint64_t)m->base_addr_high << 32) | m->base_addr_low;
            length = ((uint64_t)m->length_high << 32) | m->length_low;
            if ((m->type == 1) == (pass == 0))
                span(start, length, m->type == 1);
            offset += m->size + 4;
        }
    }

    span(0, (uint32_t)kernel_end, 0);
    span((uint32_t)boot, sizeof(*boot), 0);
    span(boot->mmap_addr, boot->mmap_length, 0);
    if ((boot->flags & MULTIBOOT_INFO_ELF) && boot->addr &&
        boot->size == sizeof(elf_section_header_t)) {
        const elf_section_header_t *sh = (const elf_section_header_t *)boot->addr;
        uint32_t i;
        span(boot->addr, (uint64_t)boot->num * boot->size, 0);
        for (i = 0; i < boot->num; i++)
            if (sh[i].addr)
                span(sh[i].addr, sh[i].size, 0);
    }
}

uint32_t pmm_alloc(void)
{
    uint32_t page;
    for (page = 0; page < PAGES; page++) {
        if (has(available, page) && !has(busy, page)) {
            uint32_t phys = page * PAGE_SIZE;
            mark(busy, page, 1);
            bzero((void *)phys, PAGE_SIZE);
            return phys;
        }
    }
    return 0;
}

void pmm_free(uint32_t phys)
{
    uint32_t page = phys / PAGE_SIZE;
    assert(!(phys & (PAGE_SIZE - 1)) && page < PAGES && has(busy, page),
           "Invalid physical page free");
    mark(busy, page, 0);
}

uint32_t pmm_free_pages(void)
{
    uint32_t page, count = 0;
    for (page = 0; page < PAGES; page++)
        if (has(available, page) && !has(busy, page))
            count++;
    return count;
}
