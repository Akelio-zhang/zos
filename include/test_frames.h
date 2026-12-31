#ifndef INCLUDE_TEST_FRAMES_H
#define INCLUDE_TEST_FRAMES_H

#include "debug.h"
#include "pmm.h"

/* Test kernels only: the supervisor identity map lets idle frames hold their
 * own links. No allocator failure hooks or additional heap space needed. */
static inline void hold_free_frames(uint32_t *held)
{
    uint32_t frame;
    while ((frame = pmm_alloc()) != 0) {
        *(uint32_t *)frame = *held;
        *held = frame;
    }
}

static inline uint32_t release_frame(uint32_t *held)
{
    uint32_t frame = *held;
    assert(frame, "Too few frames for test workload");
    *held = *(uint32_t *)frame;
    pmm_free(frame);
    return frame;
}

#endif
