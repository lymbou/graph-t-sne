/* Learning step 5: OpenMP shares the solver, not the Pthreads pool. */
#include "parallel_cli.h"
#include "openmp_executor.h"
#include <stddef.h>

static int initialize(void *context, int threads, executor_t *executor) {
    return openmp_executor_init(threads,context,executor);
}

int main(int argc, char **argv) {
    openmp_executor_t context={0};
    parallel_backend_t backend={5,"OpenMP","openmp",&context,initialize,NULL};
    return parallel_cli(argc,argv,&backend);
}
