#ifndef INCLUDE_KERNEL_TRACE_H
#define INCLUDE_KERNEL_TRACE_H

#ifdef ZOS_TEST_SCHEDULE
#include "types.h"

#define TRACE_PROCS 3
struct trace_node {
    const struct thread *thread;
    const struct address_space *space;
    uint32_t stack;
    int running, exited, status;
};

unsigned int trace_queue(struct trace_node *nodes);
void check_kernel_trace(void);
void trace_first_switch(void);
void trace_user_trap(void);
void trace_kernel(const char *event, int value);
#else
#define trace_kernel(event, value) ((void)0)
#define trace_first_switch() ((void)0)
#define trace_user_trap() ((void)0)
#endif

#endif
