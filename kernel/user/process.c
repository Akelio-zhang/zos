#include "wait_trace.h"
#include "process.h"
#include "kernel_trace.h"
#include "elf_user.h"
#include "thread.h"
#include "irq.h"
#include "debug.h"

int process_spawn(struct process *p, const uint8_t *image, uint32_t size,
                  int argc, const char *const argv[])
{
    struct elf_entry entry;

    assert(irq_disabled(), "Process spawn with IRQs enabled");
    if (p->main_thread || p->space.directory)
        return -1;
    if (elf_load(&p->space, &entry, image, size, argc, argv) < 0)
        return -1;
    trace_kernel("Load", 0);
    p->main_thread = thread_create_user(&p->space, entry.pc, entry.sp);
    if (!p->main_thread) {
        address_space_destroy(&p->space);
        return -1;
    }
    return 0;
}

int process_finished(const struct process *p)
{
    return p->main_thread && thread_finished(p->main_thread);
}

int process_reap(struct process *p)
{
    int status;

    assert(irq_disabled(), "Process reap with IRQs enabled");
    assert(process_finished(p), "Reaping an unfinished process");
    status = thread_status(p->main_thread);
    trace_kernel("ReadStatus", status);
    thread_reap(p->main_thread);
    p->main_thread = NULL;
    trace_kernel("Unlink", 0);
    address_space_destroy(&p->space);
    return status;
}

int process_wait(struct process *p)
{
    int status;

    assert(irq_disabled(), "Wait with IRQs enabled");
    if (!p->main_thread)
        return -1;
    thread_wait_exit(p->main_thread);
    status = process_reap(p);
    trace_wait("Collect", status);
    return status;
}

/* Synchronous boot launches use the same scheduler and teardown path. */
int elf_run(const uint8_t *image, uint32_t size, int argc, const char *const argv[])
{
    struct process p = {0};

    if (process_spawn(&p, image, size, argc, argv) < 0)
        return -1;
    return process_wait(&p);
}
