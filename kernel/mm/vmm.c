#include "vmm.h"
#include "elf_trace.h"
#include "kernel_trace.h"
#include "irq.h"
#include "debug.h"

#define ENTRIES 1024U
#define PRESENT 1U
#define WRITE   2U
#define USER    4U
#define ADDR(e) ((e) & ~(PAGE_SIZE - 1))
#define DIRECTORY(va) ((va) >> 22)
#define TABLE(va) (((va) >> 12) & (ENTRIES - 1))

static struct address_space kernel_space;
static struct address_space *current;

struct address_space *address_space_current(void)
{
    return current;
}

void address_space_activate(struct address_space *space)
{
    uint32_t cr3;

    assert(irq_disabled(), "Address space switch with IRQs enabled");
    if (!space)
        space = &kernel_space;
    assert(space->directory, "Activating an empty address space");
    /* The identity mapping keeps kernel code, stacks and page tables
     * accessible across the switch. Reloading CR3 also flushes the TLB. */
    asm volatile ("mov %0, %%cr3" : : "r" (space->directory) : "memory");
    current = space;
    asm volatile ("mov %%cr3, %0" : "=r" (cr3));
    assert(cr3 == (uint32_t)current->directory, "Stale CR3 after activation");
}

void vmm_init(void)
{
    uint32_t base, cr0;
    kernel_space.directory = (uint32_t *)pmm_alloc();
    assert(kernel_space.directory, "No page directory");

    /* Kernel aliases physical addresses; only Ring 0 can access them. */
    for (base = 0; base < PHYS_LIMIT; base += PAGE_SIZE * ENTRIES) {
        uint32_t page, *table = (uint32_t *)pmm_alloc();
        assert(table, "No kernel page table");
        kernel_space.directory[DIRECTORY(base)] = (uint32_t)table | PRESENT | WRITE;
        for (page = 0; page < ENTRIES; page++) {
            uint32_t phys = base + page * PAGE_SIZE;
            if (phys)                 /* Leave the null page unmapped. */
                table[page] = phys | PRESENT | WRITE;
        }
    }
    address_space_activate(NULL);
    asm volatile ("mov %%cr0, %0" : "=r" (cr0));
    cr0 |= 0x80010000U; /* PG and WP: honor read-only pages in Ring 0 too. */
    asm volatile ("mov %0, %%cr0" : : "r" (cr0) : "memory");
}

int address_space_create(struct address_space *space)
{
    uint32_t i;

    assert(space && !space->directory, "Address space already initialized");
    space->directory = (uint32_t *)pmm_alloc();
    trace_event(space->directory ? "Directory" : "Abort", (uint32_t)space->directory);
    if (!space->directory)
        return -1;

    /* Copy only kernel PDEs, NOT their page tables. The kernel owns these
     * supervisor-only tables permanently; all other entries start empty. */
    for (i = 0; i < DIRECTORY(PHYS_LIMIT); i++)
        space->directory[i] = kernel_space.directory[i];
    trace_kernel("Spawn", 0);
    return 0;
}

uint32_t address_space_map_user(struct address_space *space, uint32_t va,
                                int writable)
{
    uint32_t *table, phys, index;

    assert(space && space != &kernel_space && space->directory,
           "Mapping into an invalid user address space");
    if (va < USER_BASE || va >= USER_LIMIT || (va & (PAGE_SIZE - 1)))
        return 0;
    index = DIRECTORY(va);
    table = (uint32_t *)ADDR(space->directory[index]);
    if (table && (table[TABLE(va)] & PRESENT))
        return 0;

    phys = pmm_alloc();
    if (!phys)
        return 0;
    trace_event(va == USER_BASE ? "Text" :
                va == USER_LIMIT - PAGE_SIZE ? "Stack" : "Data", phys);
    if (!table) {
        table = (uint32_t *)pmm_alloc();
        if (!table) {
            pmm_free(phys);
            return 0;
        }
        trace_event("Table", (uint32_t)table);
        space->directory[index] = (uint32_t)table | PRESENT | WRITE | USER;
    }
    table[TABLE(va)] = phys | PRESENT | USER | (writable ? WRITE : 0);
    if (space == current)
        asm volatile ("invlpg (%0)" : : "r" (va) : "memory");
    return phys; /* Fill read-only user pages through their kernel alias. */
}

int vmm_user_readable(uint32_t va, uint32_t bytes)
{
    uint32_t *table, page, last;
    uint32_t entry = current->directory[DIRECTORY(USER_BASE)];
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

void address_space_destroy(struct address_space *space)
{
    const uint32_t index = DIRECTORY(USER_BASE);
    uint32_t i, *table;

    assert(irq_disabled(), "Address space teardown with IRQs enabled");
    assert(space && space != &kernel_space && space != current &&
           space->directory, "Destroying an invalid or active address space");
    table = (uint32_t *)ADDR(space->directory[index]);
    if (table) {
        for (i = 0; i < ENTRIES; i++)
            if (table[i] & PRESENT)
                pmm_free(ADDR(table[i]));
        pmm_free((uint32_t)table);
    }
    /* Shared kernel page tables are not owned by this address space. */
    pmm_free((uint32_t)space->directory);
    space->directory = NULL;
}
