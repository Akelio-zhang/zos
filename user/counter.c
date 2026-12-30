#include "counter_probe.h"

static volatile unsigned int count;

int user_main(int argc, char **argv)
{
    volatile struct counter_probe *probe = (void *)COUNTER_VA;

    if (argc != 2 || argv[2] || count || probe->progress || probe->stop)
        return 1;
    while (!probe->stop)
        probe->progress = ++count;
    return count && count == probe->progress ? argv[1][0] : 2;
}
