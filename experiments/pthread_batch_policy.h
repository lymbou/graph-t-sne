#ifndef HW1_PTHREAD_BATCH_POLICY_H
#define HW1_PTHREAD_BATCH_POLICY_H
#include <stdint.h>
/* Keep at least about eight reservations per worker when batching is useful.
 * Cap at 32 jobs, retain grain=1 near the root, leave other grains unchanged. */
static inline int64_t queue_batch_jobs(int64_t count, int64_t grain, int workers) {
    if (grain!=1) return 1;
    int64_t jobs=count/(8*(int64_t)workers);
    return jobs<1 ? 1 : jobs>32 ? 32 : jobs;
}
#endif
