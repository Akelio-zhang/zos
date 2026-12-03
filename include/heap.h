#ifndef INCLUDE_HEAP_H_
#define INCLUDE_HEAP_H_

#include "types.h"

void heap_init(void);
void *kmalloc(uint32_t bytes);
void kfree(void *ptr);

#endif
