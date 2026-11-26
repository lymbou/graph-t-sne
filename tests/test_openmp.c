#include "openmp_executor.h"
#include "parallel_checks.h"
#include <omp.h>
#include <string.h>

typedef struct { const executor_t *executor; int *owners; } identity_job_t;
static int identify(void *argument, int worker, int64_t begin, int64_t end) {
    identity_job_t *job=argument;
    CHECK(omp_get_level()==1);
    CHECK(omp_get_num_threads()==job->executor->workers);
    CHECK(worker==omp_get_thread_num());
    for (int64_t i=begin; i<end; ++i) job->owners[i]=worker;
    return 0;
}
static int reject_nested(void *argument, int worker, int64_t begin, int64_t end) {
    (void)worker; (void)begin; (void)end;
    identity_job_t *job=argument;
    CHECK(work_run(job->executor,1,1,identify,job)==-1);
    return 0;
}

int main(int argc, char **argv) {
    if (argc==2 && strcmp(argv[1],"--expect-thread-limit")==0) {
        openmp_executor_t context={0}; executor_t e={0};
        CHECK(openmp_executor_init(4,&context,&e)==-1);
        CHECK(e.workers==0 && !e.dispatch);
        puts("PASS: runtime thread limit is reported instead of silently claiming four threads");
        return 0;
    }
    CHECK(argc==1);
    const int counts[]={1,2,4,8};
    for (int k=0; k<4; ++k) {
        openmp_executor_t context={0}; executor_t e={0};
        omp_set_dynamic(1);
        CHECK(openmp_executor_init(counts[k],&context,&e)==0);
        CHECK(omp_get_dynamic()==0);
        int owners[501];
        for (int i=0; i<501; ++i) owners[i]=-1;
        identity_job_t job={&e,owners};
        CHECK(work_run(&e,501,13,identify,&job)==0);
        for (int i=0; i<501; ++i) CHECK(owners[i]>=0 && owners[i]<counts[k]);
        CHECK(work_run(&e,1,1,reject_nested,&job)==0);
        executor_stress(&e);
        fixture(&e,2,0,.5); fixture(&e,257,0,.5); fixture(&e,257,0,0);
        fixture(&e,65,1,.5); fixture(&e,129,2,.5);
        normalization_blocks(&e);
        printf("PASS: %d OpenMP threads; real team/IDs, nested-call rejection, failure recovery, all phases, tree topology and reductions\n",counts[k]);
    }
    openmp_executor_t context={0}; executor_t e={0};
    CHECK(openmp_executor_init(0,&context,&e)==-1);
    CHECK(openmp_executor_init(257,&context,&e)==-1);
    puts("All OpenMP tests passed.");
    return 0;
}
