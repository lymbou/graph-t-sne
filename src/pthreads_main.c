/* Learning step 4: POSIX threads with the common comparison/output driver. */
#include "parallel_cli.h"
#include "pthread_pool.h"
#include <stddef.h>

static int initialize(void *context, int threads, executor_t *executor) {
    return pthread_pool_create(threads,context,executor);
}
static int finish(void *context) {
    return pthread_pool_destroy(*(pthread_pool_t **)context);
}
int main(int argc, char **argv) {
    pthread_pool_t *pool=NULL;
    parallel_backend_t backend={4,"Pthreads","pthreads",&pool,initialize,finish};
    return parallel_cli(argc,argv,&backend);
}
