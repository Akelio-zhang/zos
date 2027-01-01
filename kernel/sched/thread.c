#include "wait_trace.h"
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

enum state { RUNNABLE, RUNNING, BLOCKED, EXITED };

struct thread {
    uint32_t sp;
    uint32_t stack;
    uint32_t esp0;
    struct address_space *space;
    uint32_t user_pc, user_sp;
    volatile uint32_t preemptions;
    int status;
    void (*fn)(void);
    volatile enum state state;
    struct wait_queue completion;
    struct thread *wait_next;
    uint32_t remaining;
    struct thread *next;
};

static struct thread boot, idle;
static uint32_t idle_stack[PAGE_SIZE / sizeof(uint32_t)] __attribute__((aligned(16)));
static unsigned int sleepers;
static struct thread *current;
extern void thread_switch(uint32_t *old_sp, uint32_t next_sp);
extern void thread_trampoline(void);

static void prepare_stack(struct thread *t)
{
    uint32_t *sp = (uint32_t *)(t->stack + PAGE_SIZE);
    *--sp = (uint32_t)thread_trampoline;
    *--sp = 0; /* EBP */
    *--sp = 0; /* EBX */
    *--sp = 0; /* ESI */
    *--sp = 0; /* EDI */
    t->sp = (uint32_t)sp;
}

static void idle_loop(void)
{
    for (;;)
        asm volatile ("hlt" : : : "memory");
}

void threads_init(void)
{
    boot.state = RUNNING;
    boot.next = &boot;
    /* Permanent fallback outside the ring, even under PMM pressure. */
    idle.stack = (uint32_t)idle_stack;
    idle.fn = idle_loop;
    idle.space = address_space_current();
    prepare_stack(&idle);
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
                                         t == current, t->state == EXITED, t->status};
        t = t->next;
    } while (t != &boot);
    return n;
}
#endif

static struct thread *allocate_thread(void)
{
    struct thread *t;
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

    prepare_stack(t);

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
    assert(t->state == EXITED, "Reading live thread status");
    return t->status;
}

int thread_finished(const struct thread *t)
{
    return t->state == EXITED;
}

/* Create/reap run in the boot thread with IRQs disabled. */
void thread_reap(struct thread *t)
{
    struct thread *prev = &boot;
    assert(current == &boot && irq_disabled(), "Unsafe thread reap");
    assert(t != current && t != &boot && t->state == EXITED, "Reaping a running thread");
    while (prev->next != t && prev->next != &boot)
        prev = prev->next;
    assert(prev->next == t, "Unknown thread");
    prev->next = t->next;
    pmm_free(t->stack);
    kfree(t);
}

#ifdef ZOS_TEST_WAIT
#include "trace_output.h"

static unsigned int wait_id(const struct thread *target)
{
    const struct thread *t = &boot;
    unsigned int i = 0;
    if (target == &idle)
        return 3;
    while (t != target) {
        t = t->next;
        ++i;
        assert(t != &boot && i < 3, "Unknown wait trace thread");
    }
    return i;
}

void trace_wait(const char *event, unsigned int value)
{
    struct thread *t = &boot;
    unsigned int mask = 0;
    assert(irq_disabled(), "Exposed wait transition");
    do {
        if (t->state == BLOCKED)
            mask |= 1U << wait_id(t);
        t = t->next;
    } while (t != &boot);
    emit("{\"event\":\""); emit(event);
    emit("\",\"v\":"); number(value);
    emit(",\"cpu\":"); number(wait_id(current));
    emit(",\"blocked\":"); number(mask);
    emit("}\n");
}
#endif

static void schedule(int from_user)
{
    struct thread *prev = current;
    struct thread *start = prev == &idle ? &boot : prev->next;
    struct thread *next = start;

    assert(irq_disabled() && boot.state != EXITED, "Unsafe scheduling state");
    if (prev->state == RUNNING)
        prev->state = RUNNABLE;
    while (next->state != RUNNABLE) {
        next = next->next;
        if (next == start) {
            next = &idle;
            break;
        }
    }
    next->state = RUNNING;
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
    trace_wait("Dispatch", wait_id(next));
    trace_kernel("Schedule", 0);
    if (prev->space != next->space)
        address_space_activate(next->space);
    trace_kernel("Activate", 0);
    gdt_set_esp0(next->esp0);
    trace_kernel("Restore", 0);
    thread_switch(&prev->sp, next->sp);
    trace_kernel("Switch", 0);
    /* This call returns on prev's stack when a later switch resumes it. */
    assert(current == prev && prev->state == RUNNING && irq_disabled(),
           "Resumed wrong thread");
    assert(address_space_current() == prev->space && gdt_get_esp0() == prev->esp0,
           "Wrong address space or ESP0 on resume");
}

static void park(void)
{
    assert(current != &idle && current->state == RUNNING, "Invalid park");
    current->state = BLOCKED;
    trace_wait("Block", 0);
    schedule(0);
}

static void wake(struct thread *t)
{
    assert(t->state == BLOCKED && !t->remaining && !t->wait_next, "Invalid wake");
    t->state = RUNNABLE;
    trace_wait("Wake", wait_id(t));
}

void thread_block(struct wait_queue *q)
{
    assert(irq_disabled() && !current->wait_next, "Unsafe wait");
    if (q->tail)
        q->tail->wait_next = current;
    else
        q->head = current;
    q->tail = current;
    trace_wait("Register", 0);
    park();
}

struct thread *thread_wake_one(struct wait_queue *q)
{
    struct thread *t;

    assert(irq_disabled(), "Unsafe wake");
    t = q->head;
    if (t) {
        q->head = t->wait_next;
        if (!q->head)
            q->tail = NULL;
        t->wait_next = NULL;
        wake(t);
    }
    return t;
}

void thread_wake_all(struct wait_queue *q)
{
    while (thread_wake_one(q))
        ;
}

void thread_wait_exit(struct thread *target)
{
    assert(current == &boot && target != current && irq_disabled(), "Unsafe join");
    while (!thread_finished(target)) {
        trace_wait("Check", 0);
        thread_block(&target->completion);
    }
}

void thread_sleep_ticks(uint32_t ticks)
{
    assert(irq_disabled(), "Unsafe sleep");
    if (!ticks)
        return;
    current->remaining = ticks;
    ++sleepers;
    trace_wait("Sleep", ticks);
    park();
}

void threads_on_tick(int from_user)
{
    struct thread *t;

    trace_kernel("Tick", from_user);
    /* Relative countdowns avoid deadline ordering at PIT counter wrap. */
    if (sleepers) {
        trace_wait("Pulse", 0);
        t = &boot;
        do {
            if (t->remaining && !--t->remaining) {
                --sleepers;
                wake(t);
            }
            t = t->next;
        } while (t != &boot);
    }
    if (current && (current == &idle || pit_ticks() % 5 == 0))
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
    current->state = EXITED;
    trace_wait("Exit", current->status);
    thread_wake_all(&current->completion);
    trace_kernel("Leave", current->status);
    schedule(0);
    panic("Exited thread ran again");
}
