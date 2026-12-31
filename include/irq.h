#ifndef INCLUDE_IRQ_H_
#define INCLUDE_IRQ_H_

#include "types.h"

#define IRQ_BASE 32
#define PIT_HZ 100

void pic_init(void);
void pit_init(void);
uint32_t pit_ticks(void);
void irq_dispatch(unsigned int irq, int from_user);

static inline int irq_disabled(void)
{
    uint32_t flags;
    asm volatile ("pushfl; popl %0" : "=r" (flags) : : "memory");
    return !(flags & (1U << 9)); /* EFLAGS.IF */
}

static inline void irq_enable(void)
{
    asm volatile ("sti" : : : "memory");
}

static inline void irq_disable(void)
{
    asm volatile ("cli" : : : "memory");
}

#endif
