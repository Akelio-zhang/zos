#include "gdt.h"
#include "types.h"

struct gdtr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

/* Each entry has base 0, limit 0xfffff, 4 KiB granularity and 32-bit size.
 * Access bytes 0x9a and 0x92 describe ring-0 code and writable data.
 */
static uint64_t gdt[] = {
    0,
    0x00cf9a000000ffffULL,
    0x00cf92000000ffffULL,
    0x00cffa000000ffffULL, /* Ring-3 code. */
    0x00cff2000000ffffULL, /* Ring-3 data. */
    0,                    /* TSS descriptor, filled at boot. */
};

/* The hardware uses SS0:ESP0 on transitions back to Ring 0.
 * No hardware task switching, and no user I/O permission bitmap.
 */
static struct {
    uint32_t prev, esp0, ss0, unused[22];
    uint16_t trap, iomap;
} __attribute__((packed)) tss;
void gdt_set_esp0(uint32_t sp)
{
    tss.esp0 = sp;
}

uint32_t gdt_get_esp0(void)
{
    return tss.esp0;
}

extern void gdt_load(const struct gdtr *ptr, uint32_t code, uint32_t data);

void gdt_init(void)
{
    const struct gdtr ptr = {sizeof(gdt) - 1, (uint32_t)gdt};
    const uint32_t base = (uint32_t)&tss;
    const uint16_t selector = TSS_SEL;

    tss.ss0 = KERNEL_DS;
    /* user_enter sets ESP0 before the first transition to Ring 3. */
    tss.iomap = sizeof(tss);
    gdt[5] = (sizeof(tss) - 1) | ((uint64_t)(base & 0xFFFFFF) << 16) |
             (0x89ULL << 40) | ((uint64_t)(base >> 24) << 56);
    gdt_load(&ptr, KERNEL_CS, KERNEL_DS);
    asm volatile ("ltr %0" : : "rm" (selector) : "memory");
}
