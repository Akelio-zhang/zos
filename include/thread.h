#ifndef INCLUDE_THREAD_H_
#define INCLUDE_THREAD_H_

struct thread;
struct address_space;

/* Zero-init. Hold IRQs off across the condition check and thread_block.
 * Recheck on return. The queue must outlive all its waiters. */
struct wait_queue {
    struct thread *head, *tail;
};

/* All operations below through thread_wait_exit require IRQs off. */
void thread_block(struct wait_queue *queue);
struct thread *thread_wake_one(struct wait_queue *queue);
void thread_wake_all(struct wait_queue *queue);
void thread_sleep_ticks(unsigned int ticks);
void thread_wait_exit(struct thread *target);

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
