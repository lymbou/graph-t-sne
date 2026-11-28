#include "pthread_pool.h"
#include "pthread_batch_policy.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"queue test failed at %d: %s\n",__LINE__,#x);exit(1); } } while(0)
enum { N=4099 };
typedef struct { atomic_int visits[N],busy[8],bad; int workers,grain,fail; } job_t;
static int visit(void *arg,int slot,int64_t begin,int64_t end) {
    job_t *j=arg;
    if (slot<0 || slot>=j->workers || end-begin>j->grain || begin<0 || end>N) { atomic_store(&j->bad,1);return -1; }
    if (atomic_exchange(&j->busy[slot],1)) atomic_store(&j->bad,1);
    for (int64_t i=begin;i<end;++i) atomic_fetch_add(&j->visits[i],1);
    atomic_store(&j->busy[slot],0);
    return j->fail && begin<=13 && 13<end ? -1 : 0;
}
int main(void) {
    CHECK(queue_batch_jobs(1,1,8)==1);
    CHECK(queue_batch_jobs(64,1,8)==1);
    CHECK(queue_batch_jobs(4099,1,8)==32);
    CHECK(queue_batch_jobs(4099,32,8)==1);
    for (int p=1;p<=8;p*=2) {
        pthread_pool_t *pool=NULL;executor_t e={0};
        CHECK(!pthread_pool_create(p,&pool,&e));
        job_t *j=calloc(1,sizeof(*j));CHECK(j);
        j->workers=p;
        for (int i=0;i<N;++i) atomic_init(&j->visits[i],0);
        for (int i=0;i<8;++i) atomic_init(&j->busy[i],0);
        atomic_init(&j->bad,0);
        for (int round=0;round<30;++round) {
            j->grain=round%2 ? 1 : 17;j->fail=round%5==0;
            for (int i=0;i<N;++i) atomic_store(&j->visits[i],0);
            int rc=work_run(&e,N,j->grain,visit,j);
            CHECK(rc==(j->fail ? -1 : 0));CHECK(!atomic_load(&j->bad));
            for (int i=0;i<N;++i) CHECK(atomic_load(&j->visits[i])<=1);
            if (!j->fail) for (int i=0;i<N;++i) CHECK(atomic_load(&j->visits[i])==1);
            for (int i=0;i<8;++i) CHECK(!atomic_load(&j->busy[i]));
        }
        CHECK(!pthread_pool_destroy(pool));free(j);
    }
    puts("PASS: exactly-once coverage, original callback ranges, scratch exclusivity, partial batches, failure recovery and completion barriers");
}
