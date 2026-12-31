/* Linked only into the negative control. Keep total usage, zeroing and
 * teardown correct but violate first-fit when two free frames remain. */
#include "pmm.h"

int trace_running(void);
uint32_t __real_pmm_alloc(void);

uint32_t __wrap_pmm_alloc(void)
{
    uint32_t first, second;

    if (!trace_running() || pmm_free_pages() != 2)
        return __real_pmm_alloc();
    first = __real_pmm_alloc();
    second = __real_pmm_alloc();
    pmm_free(first);
    return second;
}
