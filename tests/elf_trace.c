/* Test-only kernel. One CPU, interrupts masked, one ELF load at a time.
 * QEMU debugcon is independent of the VGA console and of the guest clock. */
#include "trace_output.h"
#include "test_frames.h"
#include "debug.h"
#include "elf_trace.h"
#include "elf_user.h"
#include "irq.h"
#include "vmm.h"

extern const uint8_t echo_elf_start[], echo_elf_end[];
extern const uint8_t counter_elf_start[], counter_elf_end[];

struct trial {
    unsigned int counter, budget, bad_arg;
};

static const struct trial trials[] = {
#include "cases.inc"
};

static const struct trial *running;
static struct address_space space;
static uint32_t pool[5], step;

int trace_running(void)
{
    return running != NULL;
}

void trace_event(const char *event, uint32_t frame)
{
    uint32_t i, cr3, mask = 0, clean = 1;

    if (!running)
        return;
    asm volatile ("mov %%cr3, %0" : "=r" (cr3));
    if (frame)
        for (i = 0; i < PAGE_SIZE; ++i)
            if (((const uint8_t *)frame)[i])
                clean = 0;

    emit("{\"trial\":[");
    number(running->counter);
    emit(",");
    number(running->budget);
    emit(",");
    number(running->bad_arg);
    emit("],\"step\":");
    number(++step);
    emit(",\"event\":\"");
    emit(event);
    emit("\",\"pool\":[");
    for (i = 0; i < running->budget; ++i) {
        if (i)
            emit(",");
        number(pool[i]);
        if (trace_frame_busy(pool[i]))
            mask |= 1U << i;
    }
    emit("],\"mask\":");
    number(mask);
    emit(",\"free\":");
    number(pmm_free_pages());
    emit(",\"frame\":");
    number(frame);
    emit(",\"clean\":");
    number(clean);
    emit(",\"dir\":");
    number((uint32_t)space.directory);
    emit(",\"cr3\":");
    number(cr3);
    emit(",\"active\":");
    number((uint32_t)address_space_current()->directory);
    emit(",\"masked\":");
    number(irq_disabled());
    emit("}\n");
}

static void run_trial(const struct trial *t)
{
    struct elf_entry entry;
    const char *args[] = {"test", "x"};
    const uint8_t *start = t->counter ? counter_elf_start : echo_elf_start;
    const uint8_t *end = t->counter ? counter_elf_end : echo_elf_end;

    if (t->bad_arg)
        args[1] = NULL;
    running = t;
    step = 0;
    trace_event("Begin", 0);
    if (elf_load(&space, &entry, start, end - start, 2, args) == 0) {
        trace_event("Publish", 0);
        trace_event("Release", 0);
        address_space_destroy(&space);
    }
    trace_event("Destroy", 0);
    running = NULL;
}

void check_elf_trace(void)
{
    uint32_t i, j, held = 0;

    pmm_init(glb_mboot_ptr);
    vmm_init();
    /* Use the real PMM to hold all but the selected number of frames. */
    hold_free_frames(&held);
    for (i = 0; i < sizeof(trials) / sizeof(trials[0]); ++i) {
        const struct trial *t = &trials[i];
        assert(t->budget <= sizeof(pool) / sizeof(pool[0]), "Invalid trace budget");
        for (j = t->budget; j; --j)
            pool[j - 1] = release_frame(&held);
        run_trial(t);
        hold_free_frames(&held);
    }
    outb(0xf4, 0); /* isa-debug-exit: host status 1 */
}
