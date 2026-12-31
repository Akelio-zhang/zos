#include "types.h"
#include "console.h"
#include "debug.h"
#include "gdt.h"
#include "idt.h"
#include "irq.h"
#include "pmm.h"
#include "vmm.h"
#include "heap.h"
#include "thread.h"
#include "string.h"
#include "user.h"
#include "elf_user.h"
#include "elf_trace.h"
#include "process.h"
#include "counter_probe.h"

static void check_pmm(void)
{
    uint32_t before = pmm_free_pages();
    uint32_t a = pmm_alloc(), b = pmm_alloc(), c, i;

    assert(a && b && a != b, "Physical allocator did not return distinct pages");
    assert(pmm_free_pages() == before - 2, "Physical frame accounting failed");
    for (i = 0; i < PAGE_SIZE; ++i)
        ((uint8_t *)a)[i] = 0xA5;
    pmm_free(a);
    c = pmm_alloc();
    assert(c == a, "Physical frame reuse failed");
    for (i = 0; i < PAGE_SIZE; ++i)
        assert(!((uint8_t *)c)[i], "Reused frame contains stale data");
    pmm_free(b);
    pmm_free(c);
    assert(pmm_free_pages() == before, "Physical frame count did not recover");
    printk("PMM: allocate, free, reuse\n");
}

static void check_vmm(void)
{
    struct address_space space = {0};
    uint32_t phys;

    assert(address_space_create(&space) == 0, "Cannot create address space");
    phys = address_space_map_user(&space, USER_BASE, 0);
    address_space_activate(&space);

    assert(phys && vmm_user_readable(USER_BASE, PAGE_SIZE), "User mapping failed");
    *(uint8_t *)phys = 0xB6;
    assert(*(volatile uint8_t *)USER_BASE == 0xB6, "Page translation failed");
    assert(!vmm_user_readable(USER_BASE, PAGE_SIZE + 1) &&
           !vmm_user_readable(0xB8000, 1), "Unmapped or kernel pointer accepted");
    address_space_activate(NULL);
    address_space_destroy(&space);
    assert(!vmm_user_readable(USER_BASE, 1), "User mapping survived teardown");
    printk("VMM: paging and user mappings\n");
}

static void check_heap(void)
{
    void *a = kmalloc(30), *b = kmalloc(35), *whole;

    assert(a && b && a != b, "Heap split failed");
    assert(!(((uint32_t)a | (uint32_t)b) & 15), "Unaligned heap blocks");
    kfree(a);
    kfree(b);
    whole = kmalloc(4000);
    assert(whole == a, "Heap coalescing failed");
    kfree(whole);
    printk("Heap: split and coalesce\n");
}

static volatile unsigned int thread_stage;

static void worker_a(void)
{
    thread_stage = 1;
    while (thread_stage != 2)
        asm volatile ("pause");
    thread_stage = 3;
}

static void worker_b(void)
{
    assert(thread_stage == 1, "Timer did not enter the first thread");
    thread_stage = 2;
}

static void check_threads(void)
{
    struct thread *a, *b;

    threads_init();
    a = thread_create(worker_a);
    b = thread_create(worker_b);
    assert(a && b, "Could not create threads");
    irq_enable();
    while (!thread_finished(a) || !thread_finished(b))
        asm volatile ("hlt");
    irq_disable();
    assert(thread_stage == 3, "First thread did not resume");
    thread_reap(a);
    thread_reap(b);
    printk("Threads: timer preemption and reap\n");
}

extern const uint8_t user_probe[], user_probe_end[];
extern const uint8_t user_fault_probe[], user_fault_probe_end[];
extern const uint8_t user_isolation_probe[], user_isolation_probe_end[];

static int run_probe(const uint8_t *code, uint32_t bytes)
{
    struct address_space space = {0};
    uint32_t before = pmm_free_pages(), page;
    int status;

    assert(address_space_create(&space) == 0, "Cannot create probe address space");
    page = address_space_map_user(&space, USER_BASE, 0);

    assert(page && bytes <= PAGE_SIZE, "Cannot map user probe");
    assert(address_space_map_user(&space, USER_LIMIT - PAGE_SIZE, 1),
           "Cannot map user stack");
    memcpy((uint8_t *)page, code, bytes);
    address_space_activate(&space);
    status = user_enter(USER_BASE, USER_LIMIT);
    address_space_activate(NULL);
    address_space_destroy(&space);
    assert(pmm_free_pages() == before, "User probe leaked frames");
    return status;
}

static void check_user(void)
{
    assert(run_probe(user_probe, user_probe_end - user_probe) == 0,
           "Failed user write or exit");
    assert(run_probe(user_fault_probe, user_fault_probe_end - user_fault_probe) == 142,
           "User page fault did not return to the kernel");
    printk("Ring 3: fault isolated\n");
}

/* Build two identical user virtual layouts while neither is active. */
static uint32_t probe_image(struct address_space *space, uint32_t value,
                            const uint8_t *image, uint32_t bytes)
{
    uint32_t code, data;

    assert(address_space_create(space) == 0, "Cannot create isolation space");
    code = address_space_map_user(space, USER_BASE, 0);
    data = address_space_map_user(space, USER_BASE + PAGE_SIZE, 1);
    assert(code && data && bytes <= PAGE_SIZE, "Cannot map isolation image");
    assert(address_space_map_user(space, USER_LIMIT - PAGE_SIZE, 1),
           "Cannot map isolation stack");
    memcpy((uint8_t *)code, image, bytes);
    *(uint32_t *)data = value;
    return data;
}

static void check_address_spaces(void)
{
    struct address_space a = {0}, b = {0};
    uint32_t before = pmm_free_pages(), kernel_cr3, cr3, i, pa, pb;
    uint32_t *kernel_directory;

    asm volatile ("mov %%cr3, %0" : "=r" (kernel_cr3));
    kernel_directory = (uint32_t *)kernel_cr3;
    pa = probe_image(&a, 0x11, user_isolation_probe,
                     user_isolation_probe_end - user_isolation_probe);
    pb = probe_image(&b, 0x22, user_isolation_probe,
                     user_isolation_probe_end - user_isolation_probe);
    assert(a.directory != b.directory && pa != pb, "User frames are shared");
    /* The accessed bit can change, but the kernel table addresses must match. */
    for (i = 0; i < PHYS_LIMIT / (PAGE_SIZE * 1024U); i++)
        assert((a.directory[i] & ~0xFFFU) == (kernel_directory[i] & ~0xFFFU) &&
               (b.directory[i] & ~0xFFFU) == (kernel_directory[i] & ~0xFFFU) &&
               !(a.directory[i] & 4) && !(b.directory[i] & 4),
               "Kernel page tables are not shared supervisor mappings");
    assert(address_space_map_user(&b, USER_BASE + 2 * PAGE_SIZE, 1),
           "Cannot map B-only page");
    assert(pmm_free_pages() == before - 11, "Wrong private frame count");
    assert(!address_space_map_user(&a, USER_BASE, 1) &&
           !address_space_map_user(&a, USER_LIMIT, 1) &&
           !address_space_map_user(&a, USER_BASE + 1, 1) &&
           pmm_free_pages() == before - 11, "Invalid map allocated frames");
    assert(!vmm_user_readable(USER_BASE, 1), "Kernel has user mappings");

    address_space_activate(&a);
    asm volatile ("mov %%cr3, %0" : "=r" (cr3));
    assert(cr3 == (uint32_t)a.directory &&
           !vmm_user_readable(USER_BASE + 2 * PAGE_SIZE, 1),
           "Wrong active address space A");
    assert(user_enter(USER_BASE, USER_LIMIT) == 0x11, "Wrong Ring 3 data in A");
    assert(*(volatile uint32_t *)(USER_BASE + PAGE_SIZE) == 0x12,
           "Ring 3 write in A failed");

    address_space_activate(&b);
    asm volatile ("mov %%cr3, %0" : "=r" (cr3));
    assert(cr3 == (uint32_t)b.directory &&
           vmm_user_readable(USER_BASE + 2 * PAGE_SIZE, 1),
           "Wrong active address space B");
    assert(user_enter(USER_BASE, USER_LIMIT) == 0x22, "Wrong Ring 3 data in B");

    address_space_activate(&a);
    assert(user_enter(USER_BASE, USER_LIMIT) == 0x12 &&
           *(volatile uint32_t *)pb == 0x23,
           "Address spaces did not retain independent data");
    /* Reclaim an inactive space without disturbing the active one. */
    address_space_destroy(&b);
    assert(!b.directory && pmm_free_pages() == before - 5 &&
           *(volatile uint32_t *)(USER_BASE + PAGE_SIZE) == 0x13,
           "Destroying B disturbed A or leaked frames");
    printk("Address spaces: Ring 3 data isolated\n");

    address_space_activate(NULL);
    asm volatile ("mov %%cr3, %0" : "=r" (cr3));
    assert(cr3 == kernel_cr3 && !vmm_user_readable(USER_BASE, 1),
           "Did not restore kernel address space");
    address_space_destroy(&a);
    assert(!a.directory && pmm_free_pages() == before,
           "Address space frames leaked");
    assert(address_space_create(&a) == 0, "Cannot recreate address space");
    pa = address_space_map_user(&a, USER_BASE + PAGE_SIZE, 1);
    assert(pa && *(uint32_t *)pa == 0, "Recycled user frame not zeroed");
    address_space_destroy(&a);
    assert(pmm_free_pages() == before, "Recreated address space leaked");
    printk("Address spaces: frames reclaimed\n");
}

extern const uint8_t echo_elf_start[], echo_elf_end[];

extern const uint8_t user_spin[], user_spin_end[];

struct spin_data {
    uint32_t tag, count, command;
};

static void check_user_preemption(void)
{
    struct address_space a = {0}, b = {0};
    struct thread *ta, *tb;
    volatile struct spin_data *da, *db;
    uint32_t before = pmm_free_pages(), bytes = user_spin_end - user_spin;
    uint32_t ca, cb, kernel_cr3, cr3;

    asm volatile ("mov %%cr3, %0" : "=r" (kernel_cr3));
    da = (void *)probe_image(&a, 0x31, user_spin, bytes);
    db = (void *)probe_image(&b, 0x42, user_spin, bytes);
    assert(da != db && a.directory != b.directory, "Shared spin task memory");
    ta = thread_create_user(&a, USER_BASE, USER_LIMIT);
    tb = thread_create_user(&b, USER_BASE, USER_LIMIT);
    assert(ta && tb, "Cannot create user threads");

    /* Boot samples the private physical aliases between time slices. */
    irq_enable();
    while (thread_user_preemptions(ta) < 1 || thread_user_preemptions(tb) < 1)
        asm volatile ("hlt");
    ca = da->count;
    cb = db->count;
    while (thread_user_preemptions(ta) < 2 || thread_user_preemptions(tb) < 2 ||
           da->count == ca || db->count == cb)
        asm volatile ("hlt");
    da->command = 1;
    while (!thread_finished(ta))
        asm volatile ("hlt");
    assert(thread_status(ta) == 142 && !thread_finished(tb), "Fault escaped A");
    cb = db->count;
    while (db->count == cb)
        asm volatile ("hlt");
    db->command = 2;
    while (!thread_finished(tb))
        asm volatile ("hlt");
    irq_disable();

    asm volatile ("mov %%cr3, %0" : "=r" (cr3));
    assert(cr3 == kernel_cr3 && thread_status(tb) == 0x42 &&
           da->tag == 0x31 && db->tag == 0x42, "User context corrupted");
    thread_reap(ta);
    thread_reap(tb);
    address_space_destroy(&a);
    address_space_destroy(&b);
    assert(pmm_free_pages() == before, "User task frames leaked");
    printk("User tasks: preempted, resumed, fault isolated, frames reclaimed\n");
}

static void run_echo(void)
{
    const char *const first[] = {"echo", "hello", "ZOS"};
    const char *const second[] = {"echo", "again"};
    uint32_t size = echo_elf_end - echo_elf_start, before = pmm_free_pages();
    int status;

    /* Invalid argc fails after mapping ELF segments, before entering Ring 3. */
    assert(elf_run(echo_elf_start, size, 0, first) == -1 &&
           pmm_free_pages() == before, "Failed ELF load leaked frames");
    status = elf_run(echo_elf_start, size, 3, first);
    assert(status == 0 && pmm_free_pages() == before, "First echo failed or leaked");
    printk("echo: exit %d\n", status);

    status = elf_run(echo_elf_start, size, 2, second);
    assert(status == 0 && pmm_free_pages() == before, "Second echo failed or leaked");
    printk("echo: exit %d\n", status);
}

extern const uint8_t counter_elf_start[], counter_elf_end[];
extern const uint8_t fault_elf_start[], fault_elf_end[];

static volatile struct counter_probe *start_counter(struct process *p, const char *tag)
{
    const char *const args[] = {"counter", tag};
    uint32_t size = counter_elf_end - counter_elf_start;
    uint32_t page;

    assert(process_spawn(p, counter_elf_start, size, 2, args) == 0,
           "Cannot spawn counter");
    /* IRQs are still off: the new thread cannot run before this mapping. */
    page = address_space_map_user(&p->space, COUNTER_VA, 1);
    assert(page, "Cannot map counter mailbox");
    return (void *)page;
}

static void check_processes(void)
{
    struct process a = {0}, b = {0}, echo = {0}, fault = {0};
    const char *const args[] = {"echo", "concurrent", "ELF"};
    const char *const bad[] = {"fault"};
    volatile struct counter_probe *pa, *pb;
    uint32_t before = pmm_free_pages(), size = echo_elf_end - echo_elf_start;
    uint32_t round, ca, cb;
    void *block;

    /* Exhaust the one-page heap. ELF frames still come from the PMM,
     * so this fails at thread allocation after a successful load. */
    block = kmalloc(PAGE_SIZE - 16);
    assert(block, "Kernel heap not fully reclaimed");
    assert(process_spawn(&echo, echo_elf_start, size, 3, args) == -1 &&
           !echo.main_thread && !echo.space.directory &&
           pmm_free_pages() == before, "Thread allocation rollback failed");
    kfree(block);

    for (round = 0; round < 3; round++) {
        pa = start_counter(&a, "A");
        pb = start_counter(&b, "B");
        assert(pa != pb, "Shared counter mailboxes");
        if (!round) {
            assert(process_spawn(&echo, echo_elf_start, size, 3, args) == 0,
                   "Cannot spawn echo");
            assert(process_spawn(&fault, fault_elf_start,
                   fault_elf_end - fault_elf_start, 1, bad) == 0, "Cannot spawn fault");
            while (!process_finished(&echo) || !process_finished(&fault))
                asm volatile ("sti; hlt; cli" : : : "memory");
            assert(process_reap(&echo) == 0 && process_reap(&fault) == 142,
                   "Unexpected ELF exit or fault status");
        }
        /* Capture progress after the short-lived peers have been reaped. */
        ca = pa->progress;
        cb = pb->progress;
        while (thread_user_preemptions(a.main_thread) < 2 ||
               thread_user_preemptions(b.main_thread) < 2 ||
               pa->progress == ca || pb->progress == cb) {
            assert(!process_finished(&a) && !process_finished(&b), "Early counter exit");
            asm volatile ("sti; hlt; cli" : : : "memory");
        }
        pa->stop = 1;
        while (!process_finished(&a))
            asm volatile ("sti; hlt; cli" : : : "memory");
        assert(process_reap(&a) == 'A' && !process_finished(&b), "Counter A failed");
        cb = pb->progress;
        while (pb->progress == cb)
            asm volatile ("sti; hlt; cli" : : : "memory");
        pb->stop = 1;
        while (!process_finished(&b))
            asm volatile ("sti; hlt; cli" : : : "memory");
        assert(process_reap(&b) == 'B' && pmm_free_pages() == before,
               "Counter B failed or process frames leaked");
    }
    block = kmalloc(PAGE_SIZE - 16);
    assert(block, "Process teardown leaked kernel heap");
    kfree(block);
    printk("ELF: concurrent execution, rollback and reap verified\n");
}

#ifdef ZOS_TEST_PRESSURE
/* Hold idle frames in an intrusive list using the supervisor identity map.
 * This exercises real PMM exhaustion without an allocator failure hook. */
static void release_frame(uint32_t *held)
{
    uint32_t frame = *held;
    assert(frame, "Too few frames for pressure check");
    *held = *(uint32_t *)frame;
    pmm_free(frame);
}

static void check_pressure(void)
{
    const char *const args[] = {"counter", "P"};
    const char *const bad[] = {"counter", NULL};
    struct process p = {0};
    struct address_space *kernel = address_space_current();
    volatile struct counter_probe *probe;
    uint32_t size = counter_elf_end - counter_elf_start;
    uint32_t before = pmm_free_pages(), held = 0, frame, budget, cr3;
    void *block;

    while ((frame = pmm_alloc()) != 0) {
        *(uint32_t *)frame = held;
        held = frame;
    }
    /* counter: directory, text, page table, BSS, user stack, kernel stack. */
    for (budget = 0; budget < 6; ++budget) {
        assert(pmm_free_pages() == budget, "Incorrect frame budget");
        assert(process_spawn(&p, counter_elf_start, size, 2, args) == -1,
               "Spawn succeeded without enough frames");
        asm volatile ("mov %%cr3, %0" : "=r" (cr3));
        assert(!p.main_thread && !p.space.directory && pmm_free_pages() == budget,
               "Failed spawn retained resources");
        assert(address_space_current() == kernel && cr3 == (uint32_t)kernel->directory,
               "Failed spawn changed the active space");
        release_frame(&held);
    }
    /* A bad argv element fails after the user stack is mapped. */
    assert(process_spawn(&p, counter_elf_start, size, 2, bad) == -1 &&
           !p.main_thread && !p.space.directory && pmm_free_pages() == 6,
           "Argument rollback leaked resources");
    block = kmalloc(PAGE_SIZE - 16);
    assert(block, "Failed spawn leaked a thread object");
    kfree(block);

    assert(process_spawn(&p, counter_elf_start, size, 2, args) == 0 &&
           !pmm_free_pages(), "Exact-budget retry failed");
    release_frame(&held);
    probe = (void *)address_space_map_user(&p.space, COUNTER_VA, 1);
    assert(probe && !probe->progress && !probe->stop, "Dirty counter mailbox");
    while (!probe->progress) {
        assert(!process_finished(&p), "Pressure counter failed before progress");
        asm volatile ("sti; hlt; cli" : : : "memory");
    }
    probe->stop = 1;
    while (!process_finished(&p))
        asm volatile ("sti; hlt; cli" : : : "memory");
    assert(process_reap(&p) == 'P' && pmm_free_pages() == 7,
           "Pressure counter teardown failed");
    while (held)
        release_frame(&held);
    assert(pmm_free_pages() == before, "Pressure test leaked frames");
    printk("Pressure: six allocation failures, rollback and retry verified\n");
}
#endif

int kern_entry(void)
{
    gdt_init();
    init_debug();
    console_clear();
    idt_init();
#ifdef ZOS_TEST_TRACE
    check_elf_trace();
    return 0;
#endif
    printk_color(rc_black, rc_green, "Hello, OS kernel!\n");
#ifdef ZOS_TEST_EXCEPTIONS
    asm volatile ("int3" : : : "memory");
    printk("Returned from breakpoint\n");
    /* Index 6 lies beyond our six-entry GDT. CPU raises #GP(0x30). */
    asm volatile ("movw $0x30, %%ax; movw %%ax, %%ds" : : : "ax", "memory");
    panic("Expected a general protection fault");
#endif
    pic_init();
    pit_init();
    irq_enable();
    while (pit_ticks() < 4)
        asm volatile ("hlt");
    irq_disable();
    printk("PIT: %u ticks\n", pit_ticks());
    pmm_init(glb_mboot_ptr);
    check_pmm();
    vmm_init();
    check_vmm();
    heap_init();
    check_heap();
    check_threads();
#ifdef ZOS_TEST_PRESSURE
    check_pressure();
    return 0;
#endif
    check_address_spaces();
    check_user();
    check_user_preemption();
    run_echo();
    check_processes();
    printk("ZOS ready\n");

    return 0;
}
