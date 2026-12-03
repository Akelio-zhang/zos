#include "types.h"
#include "console.h"
#include "debug.h"
#include "gdt.h"
#include "idt.h"

int kern_entry()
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
    printk("ZOS ready\n");

    return 0;
}
