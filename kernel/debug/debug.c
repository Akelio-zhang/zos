#include "debug.h"

static void print_stack_trace(void);
extern uint8_t stack_bottom[], stack_top[];

static elf_t kernel_elf;

void init_debug()
{
    // 从 GRUB 提供的信息中获取到内核符号表和代码地址信息
    kernel_elf = elf_from_multiboot(glb_mboot_ptr);
}

void print_cur_status()
{
    static int round = 0;
    uint16_t reg1, reg2, reg3, reg4;

    asm volatile (  "mov %%cs, %0;"
            "mov %%ds, %1;"
            "mov %%es, %2;"
            "mov %%ss, %3;"
            : "=m"(reg1), "=m"(reg2), "=m"(reg3), "=m"(reg4));

    // 打印当前的运行级别
    printk("%d: @ring %d\n", round, reg1 & 0x3);
    printk("%d:  cs = %x\n", round, reg1);
    printk("%d:  ds = %x\n", round, reg2);
    printk("%d:  es = %x\n", round, reg3);
    printk("%d:  ss = %x\n", round, reg4);
    ++round;
}

void panic(const char *msg)
{
    printk("*** System panic: %s\n", msg);
    print_stack_trace();
    printk("***\n");
    
    // 致命错误发生后打印栈信息后停止在这里
    for (;;)
        asm volatile ("cli; hlt");
}

static void print_stack_trace(void)
{
    uint32_t frame;

    asm volatile ("mov %%ebp, %0" : "=r" (frame));
    while (frame >= (uint32_t)stack_bottom &&
           frame <= (uint32_t)stack_top - 2 * sizeof(uint32_t) &&
           !(frame & 3)) {
        const uint32_t *words = (const uint32_t *)frame;
        const char *symbol = elf_lookup_symbol(words[1], &kernel_elf);

        printk("   [0x%x] %s\n", words[1], symbol ? symbol : "?");
        if (words[0] <= frame)
            break;
        frame = words[0];
    }
}
