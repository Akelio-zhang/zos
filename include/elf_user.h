#ifndef INCLUDE_ELF_USER_H_
#define INCLUDE_ELF_USER_H_

#include "types.h"

/* One trusted ELF32/i386 executable at a time. Returns -1 on load failure. */
int elf_run(const uint8_t *image, uint32_t size, int argc, const char *const argv[]);

#endif
