/* Learning step 6: independent Cilk tasks execute our shared numerical code. */
#include "parallel_cli.h"
#include "opencilk_executor.h"
#include <stddef.h>

static int initialize(void *context, int workers, executor_t *executor) {
    return opencilk_executor_init(workers,context,executor);
}

int main(int argc, char **argv) {
    opencilk_executor_t context={0};
    parallel_backend_t backend={6,"OpenCilk","opencilk",&context,initialize,NULL};
    return parallel_cli(argc,argv,&backend);
}
