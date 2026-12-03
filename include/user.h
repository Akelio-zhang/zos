#ifndef INCLUDE_USER_H_
#define INCLUDE_USER_H_

#include "types.h"

/* Enter one foreground task with IRQs off; return here on exit or fault. */
int user_enter(uint32_t pc, uint32_t sp);
void user_leave(int status) __attribute__((noreturn));

#endif
