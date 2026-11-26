#include "openmp_executor.h"
#include <omp.h>
#include <stdio.h>

#ifndef _OPENMP
#error "Compile this source with OpenMP enabled."
#endif

static int dispatch(void *context, int64_t count, int64_t grain, work_fn fn, void *arg) {
    /* Nested calls would reuse private scratch IDs from an outer job. */
    if (omp_get_level()!=0) return -1;
    const int threads=((openmp_executor_t *)context)->threads;
    const int64_t jobs=1+(count-1)/grain;
    int failed=0, actual=0;
    #pragma omp parallel num_threads(threads) default(none) \
        firstprivate(threads,count,grain,jobs,fn,arg) shared(actual) reduction(|:failed)
    {
        #pragma omp single nowait
        actual=omp_get_num_threads();

        /* One loop iteration is one algorithmic chunk, just as in Pthreads.
           Only this thread touches scratch[worker]; output ranges are disjoint. */
        #pragma omp for schedule(dynamic,1) nowait
        for (int64_t job=0; job<jobs; ++job) {
            int worker=omp_get_thread_num();
            int64_t begin=job*grain;
            int64_t length=count-begin;
            if (length>grain) length=grain;
            if (worker>=threads || fn(arg,worker,begin,begin+length)) failed=1;
        }
        /* The end of the parallel region is the required completion barrier.
           Errors are reduced after all callbacks finish; no early return. */
    }
    if (actual!=threads) {
        fprintf(stderr,"OpenMP requested %d threads but used %d; check runtime limits.\n",threads,actual);
        return -1;
    }
    return failed ? -1 : 0;
}

int openmp_executor_init(int threads, openmp_executor_t *context, executor_t *executor) {
    if (!context || !executor || threads<1 || threads>256 || omp_get_level()!=0) return -1;
    *context=(openmp_executor_t){0}; *executor=(executor_t){0};
    /* The explicit command-line count takes priority over dynamic team resizing. */
    omp_set_dynamic(0);
    int actual=0;
    #pragma omp parallel num_threads(threads) default(none) shared(actual)
    {
        #pragma omp single
        actual=omp_get_num_threads();
    }
    if (actual!=threads) {
        fprintf(stderr,"OpenMP requested %d threads but started %d; check OMP_THREAD_LIMIT.\n",threads,actual);
        return -1;
    }
    context->threads=threads;
    *executor=(executor_t){.workers=threads,.context=context,.dispatch=dispatch};
    return 0;
}
