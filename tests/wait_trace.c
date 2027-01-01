#include "wait_trace.h"
#include "trace_output.h"
#include "debug.h"
#include "heap.h"
#include "irq.h"
#include "pmm.h"
#include "process.h"
#include "thread.h"

extern const uint8_t echo_elf_start[], echo_elf_end[];
extern const uint8_t fault_elf_start[], fault_elf_end[];
static struct wait_queue gate;
static struct thread *a, *b;
static volatile unsigned int released, entered, resumed;

static void tick(void)
{
    asm volatile ("sti; hlt; cli" : : : "memory");
}

static void waiter(void)
{
    volatile uint32_t cookie = 0x1234abcd;
    irq_disable();
    ++entered;
    while (!released)
        thread_block(&gate);
    assert(irq_disabled() && cookie == 0x1234abcd, "Wait context lost");
    ++resumed;
}

static void sender(void)
{
    uint32_t start = pit_ticks();
    while (pit_ticks() - start < 12)
        asm volatile ("hlt");
    irq_disable();
    assert(entered == 1 && !resumed, "Waiter ran before notification");
    released = 1;
    assert(thread_wake_one(&gate) == a, "Wrong waiter");
}

static void workers(int pair)
{
    emit("{\"mode\":\"Gate\"}\n");
    entered = released = resumed = 0;
    a = thread_create(waiter);
    b = thread_create(pair ? waiter : sender);
    assert(a && b, "Worker creation failed");
    if (pair) {
        while (entered != 2)
            tick();
        assert(gate.head == a && gate.tail == b, "Unexpected FIFO order");
        /* Wake A without granting the condition. It must rejoin behind B. */
        assert(thread_wake_one(&gate) == a, "FIFO violation");
        while (gate.tail != a)
            tick();
        assert(!resumed && gate.head == b, "Waiter failed to recheck");
        released = 1;
        thread_wake_all(&gate);
    }
    while (!thread_finished(a) || !thread_finished(b))
        tick();
    assert(resumed == 1U + pair && !gate.head && !gate.tail &&
           !thread_wake_one(&gate), "Wait queue leak");
    thread_reap(a);
    thread_reap(b);
}

static void join(int fault, int late)
{
    struct process p = {0};
    const char *args[] = {fault ? "fault" : "echo"};
    const uint8_t *start = fault ? fault_elf_start : echo_elf_start;
    const uint8_t *end = fault ? fault_elf_end : echo_elf_end;

    emit("{\"mode\":\"Join\"}\n");
    assert(process_spawn(&p, start, end - start, 1, args) == 0, "Spawn failed");
    while (late && !process_finished(&p))
        tick();
    assert(process_wait(&p) == (fault ? 142 : 0), "Wrong wait status");
    assert(!p.main_thread && !p.space.directory && process_wait(&p) == -1,
           "Repeated wait collected a stale handle");
}

static void short_sleep(void)
{
    uint32_t start;

    irq_disable();
    start = pit_ticks();
    thread_sleep_ticks(2);
    assert(pit_ticks() - start >= 2, "Early timer wake");
}

static void shared_deadline(void)
{
    emit("{\"mode\":\"Timers\"}\n");
    a = thread_create(short_sleep);
    b = thread_create(short_sleep);
    assert(a && b, "Timer workers missing");
    thread_sleep_ticks(3);
    while (!thread_finished(a) || !thread_finished(b))
        tick();
    thread_reap(a);
    thread_reap(b);
}

void check_wait_trace(void)
{
    uint32_t before, start;
    void *block;

    pic_init();
    pmm_init(glb_mboot_ptr);
    vmm_init();
    heap_init();
    threads_init();
    pit_init();
    before = pmm_free_pages();
    workers(0);
    workers(1);
    join(0, 0);
    join(1, 0);
    join(1, 1);
    emit("{\"mode\":\"Sleep\"}\n");
    start = pit_ticks();
    thread_sleep_ticks(0);
    assert(pit_ticks() == start, "Zero sleep blocked");
    thread_sleep_ticks(3);
    assert(pit_ticks() - start == 3 && irq_disabled(), "Wrong wake tick");
    shared_deadline();
    assert(pmm_free_pages() == before, "Wait leaked frames");
    block = kmalloc(PAGE_SIZE - 16);
    assert(block, "Wait leaked heap");
    kfree(block);
    outb(0xf4, 0);
}
