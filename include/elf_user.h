#ifndef INCLUDE_ELF_USER_H_
#define INCLUDE_ELF_USER_H_

#include "types.h"

struct address_space;

struct elf_entry {
    uint32_t pc, sp;
};

/* Load a trusted i386 image into an empty handle with IRQs off. On success
 * the caller owns the inactive space. Failure leaves the handle empty. */
int elf_load(struct address_space *space, struct elf_entry *entry,
             const uint8_t *image, uint32_t size, int argc, const char *const argv[]);

/* Synchronous compatibility entry point for boot. */
int elf_run(const uint8_t *image, uint32_t size, int argc, const char *const argv[]);

#endif
