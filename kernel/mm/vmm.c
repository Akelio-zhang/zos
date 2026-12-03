#include "vmm.h"
#include "debug.h"

#define ENTRIES 1024U
#define PRESENT 1U
#define WRITE   2U
#define USER    4U
#define ADDR(e) ((e) & ~(PAGE_SIZE - 1))
#define DIRECTORY(va) ((va) >> 22)
#define TABLE(va) (((va) >> 12) & (ENTRIES - 1))

static uint32_t *directory;

static void flush_address_space(void)
{
    asm volatile ("mov %0, %%cr3" : : "r" (directory) : "memory");
}

void vmm_init(void)
{
    uint32_t base, cr0;
    directory = (uint32_t *)pmm_alloc();
    assert(directory, "No page directory");

    /* Kernel aliases physical addresses; only Ring 0 can access them. */
    for (base = 0; base < PHYS_LIMIT; base += PAGE_SIZE * ENTRIES) {
        uint32_t page, *table = (uint32_t *)pmm_alloc();
        assert(table, "No kernel page table");
        directory[DIRECTORY(base)] = (uint32_t)table | PRESENT | WRITE;
        for (page = 0; page < ENTRIES; page++) {
            uint32_t phys = base + page * PAGE_SIZE;
            if (phys)                 /* Leave the null page unmapped. */
                table[page] = phys | PRESENT | WRITE;
        }
    }
    flush_address_space();
    asm volatile ("mov %%cr0, %0" : "=r" (cr0));
    cr0 |= 0x80010000U; /* PG and WP: honor read-only pages in Ring 0 too. */
    asm volatile ("mov %0, %%cr0" : : "r" (cr0) : "memory");
}

uint32_t vmm_map_user(uint32_t va, int writable)
{
    uint32_t *table, phys, index;

    if (va < USER_BASE || va >= USER_LIMIT || (va & (PAGE_SIZE - 1)))
        return 0;
    index = DIRECTORY(va);
    table = (uint32_t *)ADDR(directory[index]);
    if (!table) {
        table = (uint32_t *)pmm_alloc();
        if (!table)
            return 0;
        directory[index] = (uint32_t)table | PRESENT | WRITE | USER;
    }
    if (table[TABLE(va)] & PRESENT)
        return 0;
    phys = pmm_alloc();
    if (!phys)
        return 0;
    table[TABLE(va)] = phys | PRESENT | USER | (writable ? WRITE : 0);
    asm volatile ("invlpg (%0)" : : "r" (va) : "memory");
    return phys; /* Fill read-only user pages through their kernel alias. */
}

int vmm_user_readable(uint32_t va, uint32_t bytes)
{
    uint32_t *table, page, last;
    uint32_t entry = directory[DIRECTORY(USER_BASE)];
    const uint32_t flags = PRESENT | USER;

    if (va < USER_BASE || va >= USER_LIMIT || bytes > USER_LIMIT - va)
        return 0;
    if (!bytes)
        return 1;
    if ((entry & flags) != flags)
        return 0;
    table = (uint32_t *)ADDR(entry);
    page = TABLE(va);
    last = TABLE(va + bytes - 1);
    for (; page <= last; page++)
        if ((table[page] & flags) != flags)
            return 0;
    return 1;
}

void vmm_clear_user(void)
{
    const uint32_t index = DIRECTORY(USER_BASE);
    uint32_t i, *table = (uint32_t *)ADDR(directory[index]);

    if (!table)
        return;
    directory[index] = 0;
    flush_address_space();
    for (i = 0; i < ENTRIES; i++)
        if (table[i] & PRESENT)
            pmm_free(ADDR(table[i]));
    pmm_free((uint32_t)table);
}
