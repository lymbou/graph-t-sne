#ifndef HW1_PTHREAD_POOL_H
#define HW1_PTHREAD_POOL_H
#include "work.h"

typedef struct pthread_pool pthread_pool_t;
/* Create workers once, reuse for all phases; main coordinates, not a worker. */
int pthread_pool_create(int workers, pthread_pool_t **pool, executor_t *executor);
int pthread_pool_destroy(pthread_pool_t *pool);
#endif
