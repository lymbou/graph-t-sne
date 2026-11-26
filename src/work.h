#ifndef HW1_WORK_H
#define HW1_WORK_H
#include <stdint.h>

/* A synchronous parallel loop. Each callback owns [begin,end) and a scratch
 * slot; concurrent callbacks NEVER share a slot. A slot is not necessarily a
 * physical worker ID (Cilk tasks may migrate). Return only after ALL callbacks
 * finish, including on failure. NULL means sequential. No nested dispatches. */
typedef int (*work_fn)(void *argument, int slot, int64_t begin, int64_t end);
typedef struct {
    int workers;
    void *context;
    int (*dispatch)(void *, int64_t, int64_t, work_fn, void *);
    int scratch_slots; /* 0 means one per worker; Cilk uses one per task. */
} executor_t;

static inline int work_slots(const executor_t *e) {
    return e ? (e->scratch_slots ? e->scratch_slots : e->workers) : 1;
}
static inline int work_run(const executor_t *e, int64_t count, int64_t grain,
                           work_fn fn, void *argument) {
    if (count<0 || grain<1 || !fn ||
        (e && (e->workers<1 || e->scratch_slots<0 || !e->dispatch))) return -1;
    if (!count) return 0;
    return e ? e->dispatch(e->context,count,grain,fn,argument) : fn(argument,0,0,count);
}
#endif
