#ifndef INCLUDE_PROCESS_H_
#define INCLUDE_PROCESS_H_

#include "vmm.h"

struct thread;

/* Zero-initialize and keep at a stable address until reap. The process
 * owns both resources. Its single thread borrows the embedded space. */
struct process {
    struct address_space space;
    struct thread *main_thread;
};

/* Boot only, IRQs off. Spawn returns 0 or -1 and never runs user code
 * inline. Reap a finished process once to collect its exit status. */
int process_spawn(struct process *p, const uint8_t *image, uint32_t size,
                  int argc, const char *const argv[]);
int process_finished(const struct process *p);
/* Wait and reap once. An empty handle returns -1. */
int process_wait(struct process *p);
int process_reap(struct process *p);

#endif
