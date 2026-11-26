/* Installation check only: this is not the homework implementation. */
#include <stdio.h>
#include <stdlib.h>

#if defined(USE_PTHREADS)
#include <pthread.h>
typedef struct { int begin, end; long long sum; } chunk_t;
static void *sum_chunk(void *arg) {
    chunk_t *chunk = (chunk_t *)arg;
    for (int i = chunk->begin; i < chunk->end; ++i) chunk->sum += i;
    return NULL;
}
#elif defined(USE_OPENMP)
#include <omp.h>
#elif defined(USE_CILK)
#include <cilk/cilk.h>
#include <cilk/cilk_api.h>
#endif

int main(void) {
    const int n = 100000;
    const long long expected = (long long)n * (n + 1) / 2;
    long long sum = 0;
    int workers = 1;
    const char *model = "sequential";
#if defined(USE_PTHREADS)
    model = "pthreads";
    workers = 4;
    pthread_t threads[4];
    chunk_t chunks[4];
    for (int t = 0; t < 4; ++t) {
        chunks[t].begin = 1 + t * n / 4;
        chunks[t].end = 1 + (t + 1) * n / 4;
        chunks[t].sum = 0;
        if (pthread_create(&threads[t], NULL, sum_chunk, &chunks[t])) return 2;
    }
    for (int t = 0; t < 4; ++t) {
        if (pthread_join(threads[t], NULL)) return 2;
        sum += chunks[t].sum;
    }
#elif defined(USE_OPENMP)
    model = "openmp";
    #pragma omp parallel reduction(+:sum)
    {
        #pragma omp single
        workers = omp_get_num_threads();
        #pragma omp for
        for (int i = 1; i <= n; ++i) sum += i;
    }
#elif defined(USE_CILK)
    model = "opencilk";
    workers = __cilkrts_get_nworkers();
    long long *values = (long long *)malloc((size_t)n * sizeof(*values));
    if (!values) return 2;
    cilk_for (int i = 0; i < n; ++i) values[i] = i + 1;
    for (int i = 0; i < n; ++i) sum += values[i];
    free(values);
#else
    for (int i = 1; i <= n; ++i) sum += i;
#endif
    printf("%s: workers=%d sum=%lld expected=%lld %s\n",
           model, workers, sum, expected, sum == expected ? "PASS" : "FAIL");
    return sum == expected ? 0 : 1;
}
