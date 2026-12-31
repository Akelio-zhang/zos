/* The test supplies only Boot operations. Ring 3, the PIT, the CPU's trap
 * frames and thread_switch are the real implementation, not a fake scheduler. */
#include "kernel_trace.h"
#include "trace_output.h"
#include "test_frames.h"
#include "counter_probe.h"
#include "debug.h"
#include "gdt.h"
#include "heap.h"
#include "irq.h"
#include "process.h"
#include "thread.h"

extern const uint8_t echo_elf_start[], echo_elf_end[];
extern const uint8_t counter_elf_start[], counter_elf_end[];
extern const uint8_t fault_elf_start[], fault_elf_end[];
extern uint8_t stack_bottom[], stack_top[];

enum operation { HeapFail, StackFail, BadArgs, Counter, Echo, Fault, Pulse, Reap };
struct command {
    enum operation op;
    unsigned int slot, ticks;
};
static const struct command plan[] = {
#include "plan.inc"
};

static struct process tasks[TRACE_PROCS + 1];
static volatile struct counter_probe *mailbox[TRACE_PROCS + 1];
static unsigned int step, command, pending_entry;

/* Boot is slot 0. Before publication the sole new ring node belongs to the
 * boot command in flight. Afterwards identity comes from the live handles. */
static unsigned int identify(const struct trace_node *node)
{
    unsigned int p;
    for (p = 1; p <= TRACE_PROCS; ++p) {
        if (tasks[p].main_thread == node->thread) {
            assert(node->space == &tasks[p].space, "Wrong borrowed space");
            return p;
        }
    }
    assert(!node->space, "Unowned initialized thread");
    return plan[command - 1].slot;
}

static void array(const char *key, const uint32_t *values, unsigned int count)
{
    unsigned int i;
    emit(key);
    emit("[");
    for (i = 0; i < count; ++i) {
        if (i)
            emit(",");
        number(values[i]);
    }
    emit("]");
}

void trace_kernel(const char *event, int value)
{
    struct trace_node nodes[TRACE_PROCS + 1];
    uint32_t ring[TRACE_PROCS + 1], stacks[TRACE_PROCS] = {0};
    uint32_t dirs[TRACE_PROCS], states[TRACE_PROCS], published[TRACE_PROCS];
    uint32_t esp, cr3, running = 99, owner = 99;
    unsigned int i, p, n = trace_queue(nodes);

    asm volatile ("mov %%esp, %0" : "=r" (esp));
    asm volatile ("mov %%cr3, %0" : "=r" (cr3));
    if (esp >= (uint32_t)stack_bottom && esp < (uint32_t)stack_top)
        owner = 0;
    for (p = 1; p <= TRACE_PROCS; ++p) {
        dirs[p - 1] = (uint32_t)tasks[p].space.directory;
        published[p - 1] = tasks[p].main_thread != NULL;
        states[p - 1] = 9; /* KernelTrace.cfg: Nil */
    }
    for (i = 0; i < n; ++i) {
        p = i ? identify(&nodes[i]) : 0;
        ring[i] = p;
        if (nodes[i].running)
            running = p;
        if (p) {
            assert(p <= TRACE_PROCS, "Invalid trace handle");
            stacks[p - 1] = nodes[i].stack;
            if (esp >= nodes[i].stack && esp < nodes[i].stack + PAGE_SIZE)
                owner = p;
            if (nodes[i].exited)
                states[p - 1] = nodes[i].status;
        }
    }
    emit("{\"step\":"); number(++step);
    emit(",\"command\":"); number(command);
    emit(",\"event\":\""); emit(event);
    emit("\",\"value\":"); number(value);
    emit(",\"tick\":"); number(pit_ticks());
    emit(",\"masked\":"); number(irq_disabled());
    emit(",\"current\":"); number(running);
    emit(",\"cpu\":"); number(owner);
    emit(",\"cr3\":"); number(cr3);
    emit(",\"active\":"); number((uint32_t)address_space_current()->directory);
    emit(",\"esp0\":"); number(gdt_get_esp0());
    array(",\"queue\":", ring, n);
    array(",\"dirs\":", dirs, TRACE_PROCS);
    array(",\"stacks\":", stacks, TRACE_PROCS);
    array(",\"published\":", published, TRACE_PROCS);
    array(",\"status\":", states, TRACE_PROCS);
    emit("}\n");
}

void trace_first_switch(void)
{
    trace_kernel("Switch", 0);
    pending_entry = 1;
}

/* The first trap proves that user_enter actually reached Ring 3. Sample
 * ESP0 here, before incrementing the PIT counter or handling the syscall. */
void trace_user_trap(void)
{
    if (pending_entry) {
        pending_entry = 0;
        trace_kernel("FirstEntry", 0);
    }
}

static void launch(enum operation op, unsigned int slot)
{
    struct process *p = &tasks[slot];
    const uint8_t *start = echo_elf_start, *end = echo_elf_end;
    const char *args[] = {"test", ""}; /* counter returns the zero tag */
    void *block = NULL;
    uint32_t held = 0, i;
    int rc;

    if (op == HeapFail) {
        block = kmalloc(PAGE_SIZE - 16);
        assert(block, "Could not exhaust heap");
    } else if (op == StackFail) {
        /* Exactly enough for echo's directory, text, table and user stack. */
        hold_free_frames(&held);
        for (i = 0; i < 4; ++i)
            release_frame(&held);
    } else if (op == BadArgs) {
        args[1] = NULL;
    } else if (op == Fault) {
        start = fault_elf_start;
        end = fault_elf_end;
    } else if (op == Counter) {
        start = counter_elf_start;
        end = counter_elf_end;
    }
    rc = process_spawn(p, start, end - start, 2, args);
    if (block)
        kfree(block);
    while (held)
        release_frame(&held);
    if (rc) {
        trace_kernel("Destroy", -rc);
        return;
    }
    trace_kernel("Publish", rc);
    if (op == Counter) {
        mailbox[slot] = (void *)address_space_map_user(&p->space, COUNTER_VA, 1);
        assert(mailbox[slot], "Counter mailbox missing");
    }
}

void check_kernel_trace(void)
{
    uint32_t i, before;
    void *block;

    pic_init();
    pmm_init(glb_mboot_ptr);
    vmm_init();
    heap_init();
    threads_init();
    before = pmm_free_pages();
    pit_init();
    for (command = 1; command <= sizeof(plan) / sizeof(plan[0]); ++command) {
        const struct command *c = &plan[command - 1];
        unsigned int slot = c->slot;
        assert(slot <= TRACE_PROCS, "Bad command slot");
        if (c->op == Pulse) {
            if (slot) {
                assert(mailbox[slot] && mailbox[slot]->progress, "No user progress");
                mailbox[slot]->stop = 1;
            }
            for (i = 0; i < c->ticks; ++i)
                asm volatile ("sti; hlt; cli" : : : "memory");
        } else if (c->op == Reap) {
            int result = process_reap(&tasks[slot]);
            mailbox[slot] = NULL;
            trace_kernel("Destroy", result);
        } else {
            launch(c->op, slot);
        }
    }
    assert(pmm_free_pages() == before, "Trace leaked frames");
    block = kmalloc(PAGE_SIZE - 16);
    assert(block, "Trace leaked heap");
    kfree(block);
    outb(0xf4, 0);
}
