#ifndef INCLUDE_PMM_H_
#define INCLUDE_PMM_H_

#include "multiboot.h"

#define PAGE_SIZE 4096U
#define PHYS_LIMIT (64U * 1024 * 1024)

void pmm_init(const multiboot_t *boot);
uint32_t pmm_alloc(void);  /* Zeroed physical page, or 0 on exhaustion. */
void pmm_free(uint32_t phys);
uint32_t pmm_free_pages(void); /* Count allocatable, currently idle frames. */

#endif
