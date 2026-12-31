#include "thread.h"
#include "kernel_trace.h"
#include "vmm.h"
#include "gdt.h"
#include "user.h"
#include "types.h"
#include "pmm.h"
#include "heap.h"
#include "irq.h"
#include "debug.h"

struct thread {
    uint32_t sp;
    uint32_t stack;
    uint32_t esp0;
    struct address_space *space;
    uint32_t user_pc, user_sp;
    volatile uint32_t preemptions;
    int status;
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

#ifdef ZOS_TEST_SCHEDULE
/* Observe the actual ring, including the brief linked-but-unpublished node. */
unsigned int trace_queue(struct trace_node *nodes)
{
    const struct thread *t = &boot;
    unsigned int n = 0;
    do {
        assert(t && n <= TRACE_PROCS, "Invalid trace ring");
        nodes[n++] = (struct trace_node){t, t->space, t->stack,
                                         t == current, t->exited, t->status};
        t = t->next;
    } while (t != &boot);
    return n;
}
#endif

static struct thread *allocate_thread(void)
{
    struct thread *t;
    uint32_t *sp;
    struct thread *tail;

    /* The new node becomes visible before its entry context is filled. */
    assert(current == &boot && irq_disabled(), "Unsafe thread creation");
    t = kmalloc(sizeof(*t));
    trace_kernel(t ? "TCB" : "NoTCB", 0);
    if (!t)
        return NULL;
    *t = (struct thread){0};
    t->stack = pmm_alloc();
    if (!t->stack) {
        kfree(t);
        trace_kernel("NoStack", 0);
        return NULL;
    }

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
    trace_kernel("Linked", 0);
    return t;
}

struct thread *thread_create(void (*fn)(void))
{
    struct thread *t;

    if (!fn)
        return NULL;
    t = allocate_thread();
    if (t)
        t->fn = fn;
    return t;
}

struct thread *thread_create_user(struct address_space *space,
                                  uint32_t pc, uint32_t sp)
{
    struct thread *t;

    if (!space || !space->directory)
        return NULL;
    t = allocate_thread();
    if (t) {
        t->space = space;
        t->user_pc = pc;
        t->user_sp = sp;
    }
    return t;
}

unsigned int thread_user_preemptions(const struct thread *t)
{
    return t->preemptions;
}

int thread_status(const struct thread *t)
{
    assert(t->exited, "Reading live thread status");
    return t->status;
}

int thread_finished(const struct thread *t)
{
    return t->exited;
}

/* Create/reap run in the boot thread with IRQs disabled. */
void thread_reap(struct thread *t)
{
    struct thread *prev = &boot;
    assert(current == &boot && irq_disabled(), "Unsafe thread reap");
    assert(t != current && t != &boot && t->exited, "Reaping a running thread");
    while (prev->next != t && prev->next != &boot)
        prev = prev->next;
    assert(prev->next == t, "Unknown thread");
    prev->next = t->next;
    pmm_free(t->stack);
    kfree(t);
}

static void schedule(int from_user)
{
    struct thread *prev = current, *next = prev->next;

    assert(irq_disabled() && !boot.exited, "Unsafe scheduling state");
    while (next->exited)
        next = next->next;
    if (next == prev) {
        trace_kernel("Skip", 0);
        return;
    }
    /* Save the live directory too: boot may be running a foreground ELF.
     * IRQs stay off until the next trampoline or interrupt return. */
    if (prev == &boot || prev->fn)
        prev->space = address_space_current();
    else
        assert(prev->space == address_space_current(), "Wrong task address space");
    prev->esp0 = gdt_get_esp0();
    if (from_user) {
        uint32_t cr3;
        asm volatile ("mov %%cr3, %0" : "=r" (cr3));
        assert(cr3 == (uint32_t)prev->space->directory, "Wrong user CR3");
        assert(!prev->stack || (prev->esp0 > prev->stack &&
               prev->esp0 <= prev->stack + PAGE_SIZE), "Wrong user kernel stack");
        ++prev->preemptions;
    }
    current = next;
    trace_kernel("Schedule", 0);
    if (prev->space != next->space)
        address_space_activate(next->space);
    trace_kernel("Activate", 0);
    gdt_set_esp0(next->esp0);
    trace_kernel("Restore", 0);
    thread_switch(&prev->sp, next->sp);
    trace_kernel("Switch", 0);
    /* This call returns on prev's stack when a later switch resumes it. */
    assert(current == prev && !prev->exited && irq_disabled(),
           "Resumed wrong thread");
    assert(address_space_current() == prev->space && gdt_get_esp0() == prev->esp0,
           "Wrong address space or ESP0 on resume");
}

void threads_on_tick(int from_user)
{
    trace_kernel("Tick", from_user);
    if (current && pit_ticks() % 5 == 0)
        schedule(from_user);
}

void thread_run(void)
{
    trace_first_switch();
    if (current->fn) {
        irq_enable();
        current->fn();
        irq_disable();
    } else {
        assert(current->space == address_space_current() && irq_disabled(),
               "Invalid first user entry");
        current->status = user_enter(current->user_pc, current->user_sp);
    }
    current->exited = 1;
    trace_kernel("Leave", current->status);
    schedule(0);
    panic("Exited thread ran again");
}
