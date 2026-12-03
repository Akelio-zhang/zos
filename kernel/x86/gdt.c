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
};

extern void gdt_load(const struct gdtr *ptr, uint32_t code, uint32_t data);

void gdt_init(void)
{
    const struct gdtr ptr = {sizeof(gdt) - 1, (uint32_t)gdt};
    gdt_load(&ptr, KERNEL_CS, KERNEL_DS);
}
