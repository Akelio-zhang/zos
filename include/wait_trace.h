#ifndef INCLUDE_WAIT_TRACE_H_
#define INCLUDE_WAIT_TRACE_H_
#ifdef ZOS_TEST_WAIT
void check_wait_trace(void);
void trace_wait(const char *event, unsigned int value);
#else
#define trace_wait(event, value) ((void)0)
#endif
#endif
