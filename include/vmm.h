#ifndef INCLUDE_VMM_H_
#define INCLUDE_VMM_H_

#include "pmm.h"

/* Each address space has its own 4 MiB user window. */
#define USER_BASE  0x40000000U
#define USER_LIMIT 0x40400000U

/* Caller-owned, zero-initialized handle; do not copy a live handle.
 * The directory and user mappings are owned by this address space. */
struct address_space {
    uint32_t *directory;
};

void vmm_init(void);

/* Single CPU: create/map/switch/destroy with interrupts disabled.
 * Creation returns 0 on success, -1 on allocation failure.
 * NULL selects the permanent kernel-only address space. */
int address_space_create(struct address_space *space);
struct address_space *address_space_current(void);
void address_space_activate(struct address_space *space);
uint32_t address_space_map_user(struct address_space *space, uint32_t va,
                                int writable);
/* Switch away before destroying; resets the handle for reuse. */
void address_space_destroy(struct address_space *space);

/* Validate user pointers in the currently loaded address space. */
int vmm_user_readable(uint32_t va, uint32_t bytes);

#endif
