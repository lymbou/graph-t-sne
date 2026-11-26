#include "opencilk_executor.h"
#include "parallel_checks.h"
#include <cilk/cilk_api.h>
#include <limits.h>
#include <string.h>

typedef struct { const executor_t *executor; int *owners, *per_slot; } identity_job_t;
static int identify(void *argument, int slot, int64_t begin, int64_t end) {
    identity_job_t *job=argument;
    CHECK(slot>=0 && slot<work_slots(job->executor));
    /* Ordinary, non-atomic accesses deliberately test exclusive slot ownership.
       Cilksan must see separate memory for all logically parallel tasks. */
    for (int64_t i=begin; i<end; ++i) {
        job->owners[i]=slot;
        ++job->per_slot[slot];
    }
    return 0;
}
static int reject_nested(void *argument, int slot, int64_t begin, int64_t end) {
    (void)slot; (void)begin; (void)end;
    identity_job_t *job=argument;
    CHECK(work_run(job->executor,1,1,identify,job)==-1);
    return 0;
}
/* Check chunk arithmetic near INT64_MAX without iterating over the elements. */
typedef struct { int64_t begin[2], end[2]; } limits_job_t;
static int limits(void *argument, int slot, int64_t begin, int64_t end) {
    limits_job_t *job=argument;
    CHECK(slot<2 && begin>=0 && begin<end);
    job->begin[slot]=begin; job->end[slot]=end;
    return 0;
}

int main(int argc, char **argv) {
    opencilk_executor_t context={0}; executor_t e={0};
    if (argc==2 && strcmp(argv[1],"--expect-worker-mismatch")==0) {
        CHECK(__cilkrts_get_nworkers()==2);
        CHECK(opencilk_executor_init(4,&context,&e)==-1);
        CHECK(e.workers==0 && !e.dispatch);
        puts("PASS: Cilk worker-count mismatch is reported, not silently ignored");
        return 0;
    }
    CHECK(argc==2);
    char *end=NULL;
    long requested=strtol(argv[1],&end,10);
    CHECK(*argv[1] && !*end && requested>=1 && requested<=CILK_MAX_WORKERS);
    int workers=(int)requested;
    CHECK(opencilk_executor_init(workers,&context,&e)==0);
    CHECK(e.workers==workers && __cilkrts_get_nworkers()==(unsigned)workers);
    CHECK(work_slots(&e)==CILK_TASKS_PER_WORKER*workers);
    int owners[5003], per_slot[CILK_TASKS_PER_WORKER*CILK_MAX_WORKERS]={0};
    for (int i=0; i<5003; ++i) owners[i]=-1;
    identity_job_t job={&e,owners,per_slot};
    CHECK(work_run(&e,5003,7,identify,&job)==0);
    int sum=0, used=0;
    for (int i=0; i<5003; ++i) CHECK(owners[i]>=0 && owners[i]<work_slots(&e));
    for (int slot=0; slot<work_slots(&e); ++slot) { sum+=per_slot[slot]; used+=per_slot[slot]>0; }
    CHECK(sum==5003 && used>workers); /* Task IDs really are not worker IDs. */
    CHECK(work_run(&e,501,13,reject_nested,&job)==0);
    executor_stress(&e);
    limits_job_t huge={0};
    CHECK(work_run(&e,INT64_MAX,INT64_MAX/2+1,limits,&huge)==0);
    CHECK(huge.begin[0]==0 && huge.end[0]==huge.begin[1] && huge.end[1]==INT64_MAX);
    fixture(&e,2,0,.5); fixture(&e,257,0,.5); fixture(&e,257,0,0);
    fixture(&e,65,1,.5); fixture(&e,129,2,.5);
    normalization_blocks(&e);
    CHECK(opencilk_executor_init(0,&context,&e)==-1);
    CHECK(opencilk_executor_init(257,&context,&e)==-1);
    printf("PASS: %d OpenCilk workers; private task slots, nested-call rejection, failure recovery, all phases, tree topology and reductions\n",workers);
    return 0;
}
