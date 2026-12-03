#ifndef INCLUDE_VMM_H_
#define INCLUDE_VMM_H_

#include "pmm.h"

/* This teaching kernel uses a single, empty-on-exit 4 MiB user window. */
#define USER_BASE  0x40000000U
#define USER_LIMIT 0x40400000U

void vmm_init(void);
uint32_t vmm_map_user(uint32_t va, int writable);
int vmm_user_readable(uint32_t va, uint32_t bytes);
void vmm_clear_user(void);

#endif
