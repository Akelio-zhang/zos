#include "syscall.h"

static int call(unsigned int nr, unsigned int a, unsigned int b, unsigned int c)
{
    int result;
    asm volatile ("int $0x80" : "=a" (result)
                  : "a" (nr), "b" (a), "c" (b), "d" (c) : "memory", "cc");
    return result;
}

void echo_main(int argc, char **argv)
{
    char output[256];
    unsigned int used = 0;
    int i, status = 1;

    for (i = 1; i < argc; i++) {
        const char *s = argv[i];
        if (i > 1) {
            if (used == sizeof(output) - 1)
                goto exit;
            output[used++] = ' ';
        }
        while (*s) {
            if (used == sizeof(output) - 1)
                goto exit;
            output[used++] = *s++;
        }
    }
    output[used++] = '\n';
    status = call(SYS_WRITE, STDOUT_FD, (unsigned int)output, used) != (int)used;
exit:
    call(SYS_EXIT, status, 0, 0);
}
