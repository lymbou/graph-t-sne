#include "pthread_pool.h"
#include "solver.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#c); exit(1); } } while (0)

static void close_arrays(const double *a, const double *b, int64_t n) {
    double scale=0, difference=0;
    for (int64_t k=0; k<n; ++k) {
        CHECK(isfinite(a[k]) && isfinite(b[k]));
        scale=fmax(scale,fabs(a[k])); difference=fmax(difference,fabs(a[k]-b[k]));
    }
    CHECK(scale>0 ? difference/scale<1e-12 : difference==0);
}

static void compare_cells(const quadtree_t *a, int64_t ai, const quadtree_t *b, int64_t bi) {
    const quadcell_t *x=&a->cells[ai], *y=&b->cells[bi];
    CHECK(x->begin==y->begin && x->count==y->count && x->depth==y->depth && x->leaf==y->leaf);
    CHECK(x->cx==y->cx && x->cy==y->cy && x->half==y->half);
    CHECK(x->mean_x==y->mean_x && x->mean_y==y->mean_y);
    for (int q=0; q<4; ++q) {
        CHECK((x->child[q]<0)==(y->child[q]<0));
        if (x->child[q]>=0) compare_cells(a,x->child[q],b,y->child[q]);
    }
}

static void fixture(const executor_t *e, int n, int geometry, double theta) {
    graph_t W={.n=n};
    W.colptr=calloc((size_t)n+1,sizeof(*W.colptr));
    W.row=malloc((size_t)n*6*sizeof(*W.row));
    W.val=malloc((size_t)n*6*sizeof(*W.val));
    double *Y=malloc((size_t)n*2*sizeof(*Y));
    CHECK(W.colptr && W.row && W.val && Y);
    /* A weighted hub plus a ring: unequal row sizes and sorted symmetric CSC. */
    for (int i=0; i<n; ++i) {
        W.colptr[i]=W.nnz;
        for (int j=0; j<n; ++j) {
            int edge=i==0 || j==0 || abs(i-j)==1 ||
                     (i==1 && j==n-1) || (j==1 && i==n-1);
            if (i!=j && edge) {
                CHECK(W.nnz<6*n);
                W.row[W.nnz]=j; W.val[W.nnz++]=1+(i+j)*.003;
            }
        }
        Y[2*i]=((i*73)%257-128)*.25;
        Y[2*i+1]=((i*41)%251-125)*.5;
        if (geometry==1) { Y[2*i]=3; Y[2*i+1]=-7; }
        if (geometry==2) { Y[2*i]=ldexp(1.0,-i*5); Y[2*i+1]=0; }
    }
    W.colptr[n]=W.nnz;
    solution_t serial={0}, parallel={0};
    CHECK(solve_gradient(&W,Y,2.2,theta,4,NULL,&serial)==0);
    CHECK(solve_gradient(&W,Y,2.2,theta,4,e,&parallel)==0);
    close_arrays(serial.P.beta,parallel.P.beta,n);
    close_arrays(serial.P.conditional,parallel.P.conditional,W.nnz);
    close_arrays(serial.P.value,parallel.P.value,W.nnz);
    CHECK(serial.P.uniform_rows==parallel.P.uniform_rows && serial.P.capped_rows==parallel.P.capped_rows);
    close_arrays(serial.attraction,parallel.attraction,2*n);
    close_arrays(serial.repulsion,parallel.repulsion,2*n);
    close_arrays(serial.gradient,parallel.gradient,2*n);
    close_arrays(&serial.Z,&parallel.Z,1);
    CHECK(serial.tree.used==parallel.tree.used && serial.tree.leaves==parallel.tree.leaves);
    CHECK(serial.tree.max_depth==parallel.tree.max_depth);
    CHECK(serial.tree.oversized_leaves==parallel.tree.oversized_leaves);
    for (int i=0; i<n; ++i) {
        CHECK(serial.tree.order[i]==parallel.tree.order[i]);
        CHECK(serial.tree.rank[i]==parallel.tree.rank[i]);
    }
    compare_cells(&serial.tree,0,&parallel.tree,0);
    CHECK(serial.stats.visited_cells==parallel.stats.visited_cells);
    CHECK(serial.stats.accepted_cells==parallel.stats.accepted_cells);
    CHECK(serial.stats.direct_pairs==parallel.stats.direct_pairs);
    double *direct=malloc((size_t)n*2*sizeof(*direct)), *direct_parallel=malloc((size_t)n*2*sizeof(*direct_parallel));
    double Z1, Z2;
    CHECK(direct && direct_parallel);
    CHECK(repulsion_direct(Y,n,direct,&Z1)==0);
    CHECK(repulsion_direct_work(Y,n,direct_parallel,&Z2,e)==0);
    close_arrays(direct,direct_parallel,2*n); close_arrays(&Z1,&Z2,1);
    if (theta==0) { close_arrays(direct,parallel.repulsion,2*n); close_arrays(&Z1,&parallel.Z,1); }
    if (geometry==1) { CHECK(Z2==(double)n*(n-1)); for (int k=0; k<2*n; ++k) CHECK(parallel.repulsion[k]==0); }
    /* Invalid graph failure waits for all threads before freeing scratch. */
    W.val[0]=-1;
    probabilities_t invalid={0};
    CHECK(probabilities_build_work(&W,2.2,&invalid,e)==-1);
    CHECK(!invalid.beta && !invalid.value && !invalid.conditional);
    free(direct); free(direct_parallel); solution_free(&serial); solution_free(&parallel);
    free(W.colptr); free(W.row); free(W.val); free(Y);
}

typedef struct { int *values; int round, fail; } pool_job_t;
static int fill(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    pool_job_t *job=arg;
    for (int64_t i=begin; i<end; ++i) {
        if (job->fail && i==13) return -1;
        job->values[i]=job->round+(int)i;
    }
    return 0;
}

static void pool_stress(const executor_t *e) {
    int values[5003]={0};
    pool_job_t job={values,0,0};
    CHECK(work_run(e,0,1,fill,&job)==0);
    for (int round=0; round<40; ++round) {
        job.round=round;
        CHECK(work_run(e,5003,17,fill,&job)==0);
        for (int i=0; i<5003; ++i) CHECK(values[i]==round+i);
    }
    job.fail=1; CHECK(work_run(e,5003,3,fill,&job)==-1);
    job.fail=0; job.round=100;
    CHECK(work_run(e,5003,37,fill,&job)==0);
    for (int i=0; i<5003; ++i) CHECK(values[i]==100+i);
    CHECK(work_run(e,1,1,fill,&job)==0); /* More workers than jobs. */
}

static void normalization_blocks(const executor_t *e) {
    enum { N=5003 };
    double *row=malloc(N*sizeof(*row)), *a=malloc(2*N*sizeof(*a)), *b=malloc(2*N*sizeof(*b));
    CHECK(row && a && b);
    for (int i=0; i<N; ++i) {
        row[i]=1.0/(i+1); a[2*i]=b[2*i]=i*.1; a[2*i+1]=b[2*i+1]=-i*.2;
    }
    double Z1,Z2;
    CHECK(repulsion_normalize(N,a,row,&Z1)==0);
    CHECK(repulsion_normalize_work(N,b,row,&Z2,e)==0);
    close_arrays(a,b,2*N); close_arrays(&Z1,&Z2,1);
    row[2]=NAN;
    CHECK(repulsion_normalize_work(N,b,row,&Z2,e)==-1);
    free(row); free(a); free(b);
}

int main(void) {
    const int counts[]={1,2,4,8};
    for (int k=0; k<4; ++k) {
        pthread_pool_t *pool=NULL; executor_t e={0};
        CHECK(pthread_pool_create(counts[k],&pool,&e)==0);
        pool_stress(&e);
        fixture(&e,2,0,.5); fixture(&e,257,0,.5); fixture(&e,257,0,0);
        fixture(&e,65,1,.5); fixture(&e,129,2,.5);
        normalization_blocks(&e);
        CHECK(pthread_pool_destroy(pool)==0);
        printf("PASS: %d Pthreads workers; pool reuse/failure recovery, all phases, tree topology, direct sums, duplicates and reductions\n",counts[k]);
    }
    puts("All Pthreads tests passed.");
    return 0;
}
