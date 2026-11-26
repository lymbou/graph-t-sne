#include "pthread_pool.h"
#include "parallel_checks.h"

int main(void) {
    const int counts[]={1,2,4,8};
    for (int k=0; k<4; ++k) {
        pthread_pool_t *pool=NULL; executor_t e={0};
        CHECK(pthread_pool_create(counts[k],&pool,&e)==0);
        executor_stress(&e);
        fixture(&e,2,0,.5); fixture(&e,257,0,.5); fixture(&e,257,0,0);
        fixture(&e,65,1,.5); fixture(&e,129,2,.5);
        normalization_blocks(&e);
        CHECK(pthread_pool_destroy(pool)==0);
        printf("PASS: %d Pthreads workers; pool reuse/failure recovery, all phases, tree topology, direct sums, duplicates and reductions\n",counts[k]);
    }
    puts("All Pthreads tests passed.");
    return 0;
}
