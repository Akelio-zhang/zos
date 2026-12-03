#include "thread.h"
#include "types.h"
#include "pmm.h"
#include "heap.h"
#include "irq.h"
#include "debug.h"

struct thread {
    uint32_t sp;
    uint32_t stack;
    void (*fn)(void);
    volatile int exited;
    struct thread *next;
};

static struct thread boot;
static struct thread *current;
extern void thread_switch(uint32_t *old_sp, uint32_t next_sp);
extern void thread_trampoline(void);

void threads_init(void)
{
    boot.next = &boot;
    current = &boot;
}

struct thread *thread_create(void (*fn)(void))
{
    struct thread *t = kmalloc(sizeof(*t));
    uint32_t *sp;
    struct thread *tail;

    if (!t)
        return NULL;
    t->stack = pmm_alloc();
    if (!t->stack) {
        kfree(t);
        return NULL;
    }
    t->fn = fn;
    t->exited = 0;

    sp = (uint32_t *)(t->stack + PAGE_SIZE);
    *--sp = (uint32_t)thread_trampoline;
    *--sp = 0; /* EBP */
    *--sp = 0; /* EBX */
    *--sp = 0; /* ESI */
    *--sp = 0; /* EDI */
    t->sp = (uint32_t)sp;

    for (tail = &boot; tail->next != &boot; tail = tail->next)
        ;
    t->next = &boot;
    tail->next = t;
    return t;
}

int thread_finished(const struct thread *t)
{
    return t->exited;
}

/* Create/reap run in the boot thread with IRQs disabled. */
void thread_reap(struct thread *t)
{
    struct thread *prev = &boot;
    assert(t != current && t != &boot && t->exited, "Reaping a running thread");
    while (prev->next != t && prev->next != &boot)
        prev = prev->next;
    assert(prev->next == t, "Unknown thread");
    prev->next = t->next;
    pmm_free(t->stack);
    kfree(t);
}

static void schedule(void)
{
    struct thread *prev = current, *next = prev->next;

    while (next->exited)
        next = next->next;
    if (next == prev)
        return;
    current = next;
    thread_switch(&prev->sp, next->sp);
}

void threads_on_tick(void)
{
    if (current && pit_ticks() % 5 == 0)
        schedule();
}

void thread_run(void)
{
    irq_enable();
    current->fn();
    irq_disable();
    current->exited = 1;
    schedule();
    panic("Exited thread ran again");
}
