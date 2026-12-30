#ifndef INCLUDE_THREAD_H_
#define INCLUDE_THREAD_H_

struct thread;
struct address_space;

void threads_init(void);
struct thread *thread_create(void (*fn)(void));
/* Boot creates and reaps with IRQs off. The caller owns the populated
 * space and must keep it alive until the user thread has been reaped. */
struct thread *thread_create_user(struct address_space *space,
                                  unsigned int pc, unsigned int sp);
unsigned int thread_user_preemptions(const struct thread *thread);
int thread_status(const struct thread *thread);
int thread_finished(const struct thread *thread);
void thread_reap(struct thread *thread);
void threads_on_tick(int from_user);

#endif
