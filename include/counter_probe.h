#ifndef INCLUDE_COUNTER_PROBE_H_
#define INCLUDE_COUNTER_PROBE_H_

/* Test-only mailbox. Boot maps a separate zeroed page in each counter. */
#define COUNTER_VA 0x40300000U
struct counter_probe {
    unsigned int progress;
    unsigned int stop;
};

#endif
