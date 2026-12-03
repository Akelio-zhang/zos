#include "types.h"
#include "console.h"
#include "debug.h"
#include "gdt.h"
#include "idt.h"
#include "irq.h"
#include "pmm.h"

static void check_pmm(void)
{
    uint32_t a = pmm_alloc(), b = pmm_alloc(), c;

    assert(a && b && a != b, "Physical allocator did not return distinct pages");
    *(uint8_t *)a = 0xA5;
    pmm_free(a);
    c = pmm_alloc();
    assert(c == a && *(uint8_t *)c == 0, "Physical frame reuse failed");
    pmm_free(b);
    pmm_free(c);
    printk("PMM: allocate, free, reuse\n");
}

int kern_entry(void)
{
    gdt_init();
    init_debug();
    console_clear();
    idt_init();
    printk_color(rc_black, rc_green, "Hello, OS kernel!\n");
#ifdef ZOS_TEST_EXCEPTIONS
    asm volatile ("int3" : : : "memory");
    printk("Returned from breakpoint\n");
    /* Index 3 lies beyond our three-entry GDT. CPU raises #GP(0x18). */
    asm volatile ("movw $0x18, %%ax; movw %%ax, %%ds" : : : "ax", "memory");
    panic("Expected a general protection fault");
#endif
    pic_init();
    pit_init();
    irq_enable();
    while (pit_ticks() < 4)
        asm volatile ("hlt");
    irq_disable();
    printk("PIT: %u ticks\n", pit_ticks());
    pmm_init(glb_mboot_ptr);
    check_pmm();
    printk("ZOS ready\n");

    return 0;
}
