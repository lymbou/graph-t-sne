/* Paired full-gradient measurements: unchanged pool versus batched queue.
 * Both persistent pools exist; the unused pool sleeps on its condition variable.
 * I/O, warm-up, validation, topology checks and output are outside phase timers. */
#include "pthread_pool.h"
#include "pthread_batch_policy.h"
#include "solver.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int pthread_pool_create_batched(int, pthread_pool_t **, executor_t *);
int pthread_pool_destroy_batched(pthread_pool_t *);

static int number(const char *s, int max) {
    char *end; errno=0; long n=strtol(s,&end,10);
    return errno || end==s || *end || n<1 || n>max ? -1 : (int)n;
}
static double error(const double *a, const double *b, int64_t n) {
    double scale=0,delta=0;
    for (int64_t i=0;i<n;++i) {
        if (!isfinite(a[i]) || !isfinite(b[i])) return INFINITY;
        scale=fmax(scale,fabs(b[i]));delta=fmax(delta,fabs(a[i]-b[i]));
    }
    return scale ? delta/scale : delta;
}
static int check(const solution_t *s, const solution_t *oracle, const graph_t *w,
                 const ref_t *r, double *serial, double *rep, double *z) {
    double values[]={error(s->P.beta,oracle->P.beta,w->n),
        error(s->P.conditional,oracle->P.conditional,w->nnz),
        error(s->P.value,oracle->P.value,w->nnz),
        error(s->attraction,oracle->attraction,2*w->n),
        error(s->repulsion,oracle->repulsion,2*w->n),
        error(s->gradient,oracle->gradient,2*w->n),error(&s->Z,&oracle->Z,1)};
    *serial=0;
    for (int i=0;i<7;++i) *serial=fmax(*serial,values[i]);
    *rep=error(s->repulsion,r->Frep,2*w->n);*z=error(&s->Z,&r->Z,1);
    double tol=s->P.uniform_rows==w->n ? 1e-12 : 1e-4;
    return *serial<=1e-12 && *rep<=.01 && *z<=.01 &&
        error(s->P.beta,r->beta,w->n)<=tol && error(s->attraction,r->Fattr,2*w->n)<=tol &&
        s->tree.used==oracle->tree.used && s->tree.leaves==oracle->tree.leaves &&
        s->tree.max_depth==oracle->tree.max_depth && s->tree.oversized_leaves==oracle->tree.oversized_leaves &&
        s->stats.visited_cells==oracle->stats.visited_cells &&
        s->stats.accepted_cells==oracle->stats.accepted_cells &&
        s->stats.direct_pairs==oracle->stats.direct_pairs;
}
static int same_tree(const quadtree_t *a,const quadtree_t *b) {
    if (a->n!=b->n || a->used!=b->used || a->max_depth!=b->max_depth ||
        a->leaves!=b->leaves || a->oversized_leaves!=b->oversized_leaves ||
        memcmp(a->order,b->order,(size_t)a->n*sizeof(*a->order)) ||
        memcmp(a->rank,b->rank,(size_t)a->n*sizeof(*a->rank)) ||
        memcmp(a->level_begin,b->level_begin,sizeof a->level_begin)) return 0;
    for (int64_t i=0;i<a->used;++i) {
        const quadcell_t *x=&a->cells[i],*y=&b->cells[i];
        if (x->cx!=y->cx || x->cy!=y->cy || x->half!=y->half ||
            x->mean_x!=y->mean_x || x->mean_y!=y->mean_y ||
            x->begin!=y->begin || x->count!=y->count || x->depth!=y->depth ||
            x->leaf!=y->leaf || memcmp(x->child,y->child,sizeof x->child)) return 0;
    }
    return 1;
}
static int64_t ceildiv(int64_t a,int64_t b) { return a ? 1+(a-1)/b : 0; }
static void counts(const quadtree_t *t,int workers,int variant,int64_t *jobs,int64_t *claims) {
    /* Exact number of successful queue reservations implied by the dispatch
       sizes and policy for this successful solve, NOT measured mutex wait time. */
    *jobs=*claims=2*ceildiv(t->n,1024); /* Bounds and inverse order. */
    for (int d=0;d<=t->max_depth;++d) {
        int64_t n=t->level_begin[d+1]-t->level_begin[d];
        *jobs+=n+ceildiv(n,32); /* Partition plus child installation. */
        *claims+=ceildiv(n,variant ? queue_batch_jobs(n,1,workers) : 1)+ceildiv(n,32);
    }
}

int main(int argc,char **argv) {
    if (argc!=6) { fprintf(stderr,"usage: queue-benchmark data/GRAPH output.csv threads pairs first-after(0|1)\n");return 1; }
    int workers=number(argv[3],256),repeats=number(argv[4],1000);
    if (workers<1 || repeats<1 || (strcmp(argv[5],"0") && strcmp(argv[5],"1"))) return 1;
    int first=atoi(argv[5]),result=1;
    graph_t w={0};state_t state={0};ref_t ref={0};
    solution_t oracle={0},s={0};quadtree_t baseline={0};
    pthread_pool_t *pools[2]={0};executor_t e[2]={{0}};FILE *f=NULL;
    if (read_graph(argv[1],&w) || read_state(argv[1],&state) || read_ref(argv[1],&ref) ||
        w.n!=state.n || w.n!=ref.n || state.u!=10 || state.theta!=.5) goto cleanup;
    if (solve_gradient(&w,state.Y0,10,.5,4,NULL,&oracle)) goto cleanup;
    double serial,rep,z;
    if (!check(&oracle,&oracle,&w,&ref,&serial,&rep,&z)) goto cleanup;
    if (pthread_pool_create(workers,&pools[0],&e[0]) ||
        pthread_pool_create_batched(workers,&pools[1],&e[1])) goto cleanup;
    for (int variant=0;variant<2;++variant) {
        if (solve_gradient(&w,state.Y0,10,.5,4,&e[variant],&s) ||
            !check(&s,&oracle,&w,&ref,&serial,&rep,&z)) goto cleanup;
        if (!variant) { baseline=s.tree;s.tree=(quadtree_t){0}; }
        else if (!same_tree(&baseline,&s.tree)) goto cleanup;
        solution_free(&s);
    }
    f=fopen(argv[2],"w");if (!f) goto cleanup;
    if (fprintf(f,"pair,position,variant,threads,n,nnz,leaf_capacity,theta,phase,seconds,serial_error_max,repulsion_error,z_error,tree_expected_claims,tree_jobs,cells,leaves,max_depth\n")<0) goto cleanup;
    for (int run=1;run<=repeats;++run) {
        for (int position=0;position<2;++position) {
            int variant=(first+run-1+position)%2;
            double start=monotonic_seconds();
            if (solve_gradient(&w,state.Y0,10,.5,4,&e[variant],&s)) goto cleanup;
            double wall=monotonic_seconds()-start;
            if (!check(&s,&oracle,&w,&ref,&serial,&rep,&z) || !same_tree(&baseline,&s.tree)) goto cleanup;
            int64_t jobs,claims;counts(&s.tree,workers,variant,&jobs,&claims);
            double total=0;for (int k=0;k<PHASES;++k) total+=s.seconds[k];
            for (int k=0;k<PHASES+2;++k) {
                const char *phase=k<PHASES ? phase_names[k] : k==PHASES ? "total_phases" : "solve_wall";
                double seconds=k<PHASES ? s.seconds[k] : k==PHASES ? total : wall;
                if (fprintf(f,"%d,%d,%s,%d,%lld,%lld,4,0.5,%s,%.17g,%.17g,%.17g,%.17g,%lld,%lld,%lld,%lld,%d\n",
                    run,position+1,variant?"after":"before",workers,(long long)w.n,(long long)w.nnz,phase,seconds,
                    serial,rep,z,(long long)claims,(long long)jobs,(long long)s.tree.used,(long long)s.tree.leaves,s.tree.max_depth)<0) goto cleanup;
            }
            solution_free(&s);
        }
        printf("Pair %d/%d: before/after correctness and exact tree agreement PASS\n",run,repeats);fflush(stdout);
    }
    if (fclose(f)) { f=NULL;goto cleanup; }f=NULL;
    puts("Queue comparison checks: PASS");result=0;
cleanup:
    if (f && fclose(f)) result=1;
    solution_free(&s);solution_free(&oracle);quadtree_free(&baseline);
    if (pthread_pool_destroy(pools[0])) result=1;
    if (pthread_pool_destroy_batched(pools[1])) result=1;
    free_graph(&w);free(state.Y0);free(ref.beta);free(ref.Fattr);free(ref.Frep);
    if (result) fputs("Queue comparison FAILED\n",stderr);
    return result;
}
