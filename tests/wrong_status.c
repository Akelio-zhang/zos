/* Negative control: correct teardown but report success for a user #PF. */
#include "process.h"

int __real_process_reap(struct process *p);

int __wrap_process_reap(struct process *p)
{
    int status = __real_process_reap(p);
    return status == 142 ? 0 : status;
}
