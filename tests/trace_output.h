#ifndef ZOS_TRACE_OUTPUT_H
#define ZOS_TRACE_OUTPUT_H

#include "common.h"

static void emit(const char *s)
{
    while (*s)
        outb(0xe9, *s++);
}

static inline void number(uint32_t n)
{
    if (n >= 10)
        number(n / 10);
    outb(0xe9, '0' + n % 10);
}

#endif
