#include "opencilk_executor.h"
#include <cilk/cilk.h>
#include <cilk/cilk_api.h>
#include <stdio.h>

static int dispatch(void *argument, int64_t count, int64_t grain, work_fn fn, void *arg) {
    opencilk_executor_t *context=argument;
    /* This executor, like the other backends, allows only one outer dispatch.
       A nested dispatch would reuse the outer tasks' scratch slots. */
    if (context->busy) return -1;
    context->busy=1;
    const int64_t jobs=1+(count-1)/grain;
    const int tasks=jobs<context->tasks ? (int)jobs : context->tasks;
    const int64_t base=jobs/tasks, extra=jobs%tasks;
    for (int slot=0; slot<tasks; ++slot) context->failed[slot]=0;

    /* Each iteration owns ONE logical scratch slot throughout its lifetime.
       Never index scratch by __cilkrts_get_worker_number(): a worker is not a
       stable task identity. Cilk schedules/steals these independent tasks. */
    #pragma cilk grainsize 1
    cilk_for (int slot=0; slot<tasks; ++slot) {
        int64_t first=slot*base+(slot<extra ? slot : extra);
        int64_t limit=first+base+(slot<extra);
        for (int64_t job=first; job<limit; ++job) {
            int64_t begin=job*grain, length=count-begin;
            if (length>grain) length=grain;
            if (fn(arg,slot,begin,begin+length)) {
                context->failed[slot]=1;
                break; /* Other tasks must still finish before returning. */
            }
        }
    }
    /* cilk_for has an implicit sync: all output and scratch writes are done. */
    int failed=0;
    for (int slot=0; slot<tasks; ++slot) failed|=context->failed[slot];
    context->busy=0;
    return failed ? -1 : 0;
}

int opencilk_executor_init(int workers, opencilk_executor_t *context,
                           executor_t *executor) {
    if (!context || !executor || workers<1 || workers>CILK_MAX_WORKERS) return -1;
    *context=(opencilk_executor_t){0}; *executor=(executor_t){0};
    unsigned actual=__cilkrts_get_nworkers();
    if (actual!=(unsigned)workers) {
        fprintf(stderr,"OpenCilk requested %d workers but runtime has %u. "
                       "Launch with CILK_NWORKERS=%d.\n",workers,actual,workers);
        return -1;
    }
    /* Warm the runtime outside phase timings; volatile keeps the small loop
       present in optimized builds. No worker-ID-based shared counters. */
    volatile int warm[CILK_MAX_WORKERS];
    #pragma cilk grainsize 1
    cilk_for (int i=0; i<workers; ++i) warm[i]=i+1;
    for (int i=0; i<workers; ++i) if (warm[i]!=i+1) return -1;
    context->tasks=CILK_TASKS_PER_WORKER*workers;
    *executor=(executor_t){.workers=workers,.context=context,.dispatch=dispatch,
                           .scratch_slots=context->tasks};
    return 0;
}
