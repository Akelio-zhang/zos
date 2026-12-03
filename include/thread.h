#ifndef INCLUDE_THREAD_H_
#define INCLUDE_THREAD_H_

struct thread;

void threads_init(void);
struct thread *thread_create(void (*fn)(void));
int thread_finished(const struct thread *thread);
void thread_reap(struct thread *thread);
void threads_on_tick(void);

#endif
