#ifndef HW1_OPENCILK_EXECUTOR_H
#define HW1_OPENCILK_EXECUTOR_H
#include "work.h"

/* More tasks than workers lets the runtime balance unequal amounts of work.
 * This is an initial scheduling choice, not a measured optimum. */
enum { CILK_TASKS_PER_WORKER=8, CILK_MAX_WORKERS=256 };
typedef struct {
    int tasks, busy;
    int failed[CILK_TASKS_PER_WORKER*CILK_MAX_WORKERS];
} opencilk_executor_t;

/* Set CILK_NWORKERS before launching the process. This verifies the pool size;
 * it does not attempt to resize an already initialized Cilk runtime. */
int opencilk_executor_init(int workers, opencilk_executor_t *context,
                           executor_t *executor);
#endif
