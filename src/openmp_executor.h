#ifndef HW1_OPENMP_EXECUTOR_H
#define HW1_OPENMP_EXECUTOR_H
#include "work.h"

typedef struct { int threads; } openmp_executor_t;
/* Initialize outside any OpenMP region. Context must outlive the executor.
 * Warm the runtime and verify requested team size; no manual thread cleanup.
 * Each dispatch joins its entire OpenMP region before returning. */
int openmp_executor_init(int threads, openmp_executor_t *context, executor_t *executor);
#endif
