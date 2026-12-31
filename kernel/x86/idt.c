#include "debug.h"
#include "gdt.h"
#include "idt.h"
#include "kernel_trace.h"
#include "irq.h"
#include "user.h"
#include "vmm.h"
#include "syscall.h"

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

/* A Ring-3 trap has two extra CPU words (old ESP and SS) after EFLAGS. */
struct trap_frame {
    uint32_t gs, fs, es, ds;
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
    uint32_t vector, error, eip, cs, eflags;
};

static struct idt_gate idt[IDT_ENTRY_COUNT] __attribute__((aligned(8)));
extern void (*const exception_stubs[CPU_EXCEPTION_COUNT])(void);
extern void (*const irq_stubs[16])(void);
extern void syscall_stub(void);

static void idt_set(unsigned int vector, void (*stub)(void), uint8_t flags)
{
    uint32_t handler = (uint32_t)stub;

    idt[vector].offset_low = handler;
    idt[vector].selector = KERNEL_CS;
    idt[vector].flags = flags;
    idt[vector].offset_high = handler >> 16;
}

void idt_init(void)
{
    const struct idtr ptr = {sizeof(idt) - 1, (uint32_t)idt};
    unsigned int i;

    for (i = 0; i < CPU_EXCEPTION_COUNT; i++)
        idt_set(i, exception_stubs[i], INTERRUPT_GATE);
    for (i = 0; i < 16; i++)
        idt_set(IRQ_BASE + i, irq_stubs[i], INTERRUPT_GATE);

    idt_set(0x80, syscall_stub, INTERRUPT_GATE | (3U << 5));

    asm volatile ("lidt %0" : : "m" (ptr) : "memory");
}

static void syscall_dispatch(struct trap_frame *frame)
{
    uint32_t i;
    const char *bytes;

    if (frame->eax == SYS_EXIT)
        user_leave((int)frame->ebx);
    if (frame->eax != SYS_WRITE || frame->ebx != STDOUT_FD ||
        frame->edx > 1024 || !vmm_user_readable(frame->ecx, frame->edx)) {
        frame->eax = (uint32_t)-1;
        return;
    }
    bytes = (const char *)frame->ecx;
    for (i = 0; i < frame->edx; i++)
        console_putc_color(bytes[i], rc_black, rc_white);
    frame->eax = frame->edx;
}

void trap_dispatch(struct trap_frame *frame)
{
#ifdef ZOS_TEST_SCHEDULE
    if ((frame->cs & 3) == 3)
        trace_user_trap();
#endif
    if (frame->vector >= IRQ_BASE && frame->vector < IRQ_BASE + 16) {
        irq_dispatch(frame->vector - IRQ_BASE, (frame->cs & 3) == 3);
        return;
    }

    if (frame->vector == 0x80) {
        assert((frame->cs & 3) == 3, "System call did not enter from Ring 3");
        syscall_dispatch(frame);
        return;
    }

    printk("CPU exception %u: error=0x%x eip=0x%x\n",
           frame->vector, frame->error, frame->eip);

    if ((frame->cs & 3) == 3)
        user_leave(128 + frame->vector);

    /* INT3 saves the address after the instruction; all faults halt. */
    if (frame->vector != 3)
        panic("Unhandled CPU exception");
}
