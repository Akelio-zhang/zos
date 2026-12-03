#include "debug.h"
#include "gdt.h"
#include "idt.h"

#define CPU_EXCEPTION_COUNT 32
#define IDT_ENTRY_COUNT 256
#define INTERRUPT_GATE 0x8E  /* Present, DPL 0, 32-bit interrupt gate. */

struct idt_gate {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t zero;
    uint8_t flags;
    uint16_t offset_high;
} __attribute__((packed));

struct idtr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

/* Matches pushad, the normalized stub fields, and the same-ring CPU frame. */
struct exception_frame {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
    uint32_t vector, error, eip, cs, eflags;
};

static struct idt_gate idt[IDT_ENTRY_COUNT] __attribute__((aligned(8)));
extern void (*const exception_stubs[CPU_EXCEPTION_COUNT])(void);

void idt_init(void)
{
    const struct idtr ptr = {sizeof(idt) - 1, (uint32_t)idt};
    unsigned int i;

    for (i = 0; i < CPU_EXCEPTION_COUNT; i++) {
        uint32_t handler = (uint32_t)exception_stubs[i];

        idt[i].offset_low = handler;
        idt[i].selector = KERNEL_CS;
        idt[i].flags = INTERRUPT_GATE;
        idt[i].offset_high = handler >> 16;
    }

    asm volatile ("lidt %0" : : "m" (ptr) : "memory");
}

void exception_dispatch(const struct exception_frame *frame)
{
    printk("CPU exception %u: error=0x%x eip=0x%x\n",
           frame->vector, frame->error, frame->eip);

    /* INT3 saves the address after the instruction; all faults halt. */
    if (frame->vector != 3)
        panic("Unhandled CPU exception");
}
