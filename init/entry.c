#include "types.h"
#include "console.h"
#include "debug.h"
#include "gdt.h"

int kern_entry()
{
    gdt_init();
    init_debug();
    console_clear();
    printk_color(rc_black, rc_green, "Hello, OS kernel!\n");

    return 0;
}
