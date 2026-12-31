#ifndef INCLUDE_ELF_TRACE_H
#define INCLUDE_ELF_TRACE_H

#ifdef ZOS_TEST_TRACE
#include "types.h"

void check_elf_trace(void);
int trace_frame_busy(uint32_t phys);
void trace_event(const char *event, uint32_t frame);
#else
#define trace_event(event, frame) ((void)0)
#endif

#endif
