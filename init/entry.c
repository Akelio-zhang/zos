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

static void check_pmm(void)
{
    uint32_t before = pmm_free_pages();
    uint32_t a = pmm_alloc(), b = pmm_alloc(), c;

    assert(a && b && a != b, "Physical allocator did not return distinct pages");
    assert(pmm_free_pages() == before - 2, "Physical frame accounting failed");
    *(uint8_t *)a = 0xA5;
    pmm_free(a);
    c = pmm_alloc();
    assert(c == a && *(uint8_t *)c == 0, "Physical frame reuse failed");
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

static int run_probe(const uint8_t *code, uint32_t bytes)
{
    struct address_space space = {0};
    uint32_t page;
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

extern const uint8_t echo_elf_start[], echo_elf_end[];

static void run_echo(void)
{
    const char *const first[] = {"echo", "hello", "ZOS"};
    const char *const second[] = {"echo", "again"};
    uint32_t size = echo_elf_end - echo_elf_start;
    int status;

    status = elf_run(echo_elf_start, size, 3, first);
    assert(status == 0, "First echo failed");
    printk("echo: exit %d\n", status);

    status = elf_run(echo_elf_start, size, 2, second);
    assert(status == 0, "Second echo failed");
    printk("echo: exit %d\n", status);
}

int kern_entry(void)
{
    gdt_init();
    init_debug();
    console_clear();
    idt_init();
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
    check_user();
    run_echo();
    printk("ZOS ready\n");

    return 0;
}
