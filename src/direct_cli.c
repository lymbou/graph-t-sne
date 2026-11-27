/* Compare complete normalized repulsion operations, using the same executor.
 * Reading, serial oracles, runtime startup, validation and CSV output are untimed.
 * Both timed methods include their scratch allocation, normalization and cleanup.
 */
#include "direct_cli.h"
#include "solver.h"
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    double *F, Z;
    int64_t cells, leaves;
    int depth;
    walk_stats_t stats;
} result_t;

static int positive(const char *s, int maximum) {
    char *end;
    errno=0;
    long value=strtol(s,&end,10);
    return errno || end==s || *end || value<1 || value>maximum ? 0 : (int)value;
}

static double error(const double *a, const double *b, int64_t count) {
    double scale=0, delta=0;
    for (int64_t i=0; i<count; ++i) {
        if (!isfinite(a[i]) || !isfinite(b[i])) return INFINITY;
        scale=fmax(scale,fabs(b[i]));
        delta=fmax(delta,fabs(a[i]-b[i]));
    }
    return scale ? delta/scale : delta;
}

/* A full permutation makes every tested prefix a nested, reproducible subset. */
static int read_order(const char *path, int64_t n, int64_t *order) {
    FILE *f=fopen(path,"r");
    unsigned char *seen=calloc((size_t)n,1);
    int ok=0;
    if (!f || !seen) goto done;
    for (int64_t i=0; i<n; ++i) {
        if (fscanf(f,"%" SCNd64,&order[i])!=1 || order[i]<0 || order[i]>=n || seen[order[i]]) goto done;
        seen[order[i]]=1;
    }
    char extra;
    ok=fscanf(f," %c",&extra)==EOF && !ferror(f);
done:
    free(seen);
    if (f) fclose(f);
    return ok ? 0 : -1;
}

static int calculate(int method, const double *Y, int64_t n, int leaf,
                     double theta, const executor_t *e, result_t *r) {
    r->cells=r->leaves=r->depth=0;
    r->stats=(walk_stats_t){0};
    if (method==0) {
        r->stats.direct_pairs=(uint64_t)n*(uint64_t)(n-1);
        return repulsion_direct_work(Y,n,r->F,&r->Z,e);
    }
    quadtree_t tree={0};
    double *row_Z=malloc((size_t)n*sizeof(*row_Z));
    int rc=-1;
    if (!row_Z || quadtree_build_work(Y,n,leaf,&tree,e) ||
        quadtree_centers_work(&tree,e) ||
        repulsion_walk_work(&tree,theta,r->F,row_Z,&r->stats,e) ||
        repulsion_normalize_work(n,r->F,row_Z,&r->Z,e)) goto done;
    r->cells=tree.used; r->leaves=tree.leaves; r->depth=tree.max_depth;
    rc=0;
done:
    quadtree_free(&tree);
    free(row_Z);
    return rc;
}

static int batch(int method, int iterations, const double *Y, int64_t n,
                 int leaf, double theta, const executor_t *e, result_t *r, double *seconds) {
    double start=monotonic_seconds();
    for (int i=0; i<iterations; ++i)
        if (calculate(method,Y,n,leaf,theta,e,r)) return -1;
    *seconds=monotonic_seconds()-start;
    return isfinite(*seconds) && *seconds>0 ? 0 : -1;
}

static FILE *output(const char *prefix, const char *suffix) {
    char path[4096];
    int size=snprintf(path,sizeof(path),"%s%s",prefix,suffix);
    return size<0 || (size_t)size>=sizeof(path) ? NULL : fopen(path,"w");
}

static int consistent(const result_t *a, const result_t *b, int64_t n) {
    return isfinite(a->Z) && a->Z>0 && error(a->F,b->F,2*n)<=1e-12 &&
        error(&a->Z,&b->Z,1)<=1e-12 && a->cells==b->cells && a->leaves==b->leaves &&
        a->depth==b->depth && a->stats.visited_cells==b->stats.visited_cells &&
        a->stats.accepted_cells==b->stats.accepted_cells && a->stats.direct_pairs==b->stats.direct_pairs;
}

int direct_cli(int argc, char **argv, const parallel_backend_t *backend) {
    if (argc!=9) {
        fprintf(stderr,"--direct-benchmark DATA OUTPUT WORKERS REPEATS LEAF THETA N SAMPLE_ORDER\n");
        return 1;
    }
    int workers=positive(argv[3],256), repeats=positive(argv[4],1000);
    int leaf=positive(argv[5],1000000), n=positive(argv[7],100000000);
    char *end;
    double theta=strtod(argv[6],&end);
    if (!workers || !repeats || !leaf || n<2 || end==argv[6] || *end || !isfinite(theta) || theta<0) return 1;
    int rc=1, initialized=0;
    state_t state={0}; ref_t ref={0}; executor_t executor={0};
    int64_t *order=NULL;
    double *Y=NULL, *reference=NULL;
    result_t oracle[2]={{0}}, run[2]={{0}};
    FILE *csv=NULL, *forces=NULL;
    if (read_state(argv[1],&state) || state.n<n || read_ref(argv[1],&ref) || ref.n!=state.n) goto cleanup;
    order=malloc((size_t)state.n*sizeof(*order));
    Y=malloc((size_t)2*n*sizeof(*Y));
    if (!order || !Y || read_order(argv[8],state.n,order)) {
        fprintf(stderr,"Invalid sample-order file: need each original node ID exactly once.\n");
        goto cleanup;
    }
    for (int i=0; i<n; ++i) {
        Y[2*i]=state.Y0[2*order[i]];
        Y[2*i+1]=state.Y0[2*order[i]+1];
    }
    if (n==state.n) {
        reference=malloc((size_t)2*n*sizeof(*reference));
        if (!reference) goto cleanup;
        for (int i=0; i<n; ++i) {
            reference[2*i]=ref.Frep[2*order[i]];
            reference[2*i+1]=ref.Frep[2*order[i]+1];
        }
    }
    for (int m=0; m<2; ++m) {
        oracle[m].F=malloc((size_t)2*n*sizeof(double));
        run[m].F=malloc((size_t)2*n*sizeof(double));
        if (!oracle[m].F || !run[m].F || calculate(m,Y,n,leaf,theta,NULL,&oracle[m])) goto cleanup;
    }
    if (backend->initialize(backend->context,workers,&executor)) goto cleanup;
    initialized=1;
    double warm[2], elapsed[2];
    for (int m=0; m<2; ++m)
        if (batch(m,1,Y,n,leaf,theta,&executor,&run[m],&warm[m]) || !consistent(&run[m],&oracle[m],n)) goto cleanup;
    /* Use equal batch counts for both methods, targeting >=10 ms for the faster
     * one where practical. Cap at 128; retain observed duration in raw data. */
    double desired=ceil(0.01/fmin(warm[0],warm[1]));
    int iterations=desired>128 ? 128 : desired<1 ? 1 : (int)desired;
    csv=output(argv[2],"-timings.csv");
    if (!csv) goto cleanup;
    fprintf(csv,"run,backend,n,threads,leaf_capacity,theta,method,position,batch_iterations,batch_seconds,seconds,Z,serial_Frep_error,serial_Z_error,Frep_error_vs_direct,Z_error_vs_direct,Frep_error_vs_supplied,Z_error_vs_supplied,quality,cells,leaves,max_depth,visited_cells,accepted_groups,direct_pairs\n");
    printf("Direct comparison: %s | n=%d of %" PRId64 " | workers=%d | leaf=%d | theta=%.17g\n",backend->label,n,state.n,workers,leaf,theta);
    printf("Compiler: %s\nExcluded: serial oracles, runtime startup, one warm-up per method.\n",__VERSION__);
    printf("Batch iterations: %d | alternate direct/BH order | complete repulsion including scratch cleanup.\n",iterations);
    double worst_F=0, worst_Z=0;
    for (int repetition=1; repetition<=repeats; ++repetition) {
        int first=(repetition-1)%2;
        for (int position=0; position<2; ++position) {
            int m=(first+position)%2;
            if (batch(m,iterations,Y,n,leaf,theta,&executor,&run[m],&elapsed[m]) ||
                !consistent(&run[m],&oracle[m],n)) {
                fprintf(stderr,"Parallel/serial agreement failed.\n"); goto cleanup;
            }
        }
        for (int m=0; m<2; ++m) {
            double ef=error(run[m].F,run[0].F,2*n), ez=error(&run[m].Z,&run[0].Z,1);
            if (!isfinite(ef) || !isfinite(ez)) goto cleanup;
            worst_F=fmax(worst_F,ef); worst_Z=fmax(worst_Z,ez);
            fprintf(csv,"%d,%s,%d,%d,%d,%.17g,%s,%d,%d,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,",
                    repetition,backend->csv_name,n,workers,leaf,theta,m ? "barnes_hut" : "direct",m==first ? 1 : 2,
                    iterations,elapsed[m],elapsed[m]/iterations,run[m].Z,
                    error(run[m].F,oracle[m].F,2*n),error(&run[m].Z,&oracle[m].Z,1),ef,ez);
            if (reference) {
                double rf=error(run[m].F,reference,2*n), rz=error(&run[m].Z,&ref.Z,1);
                if (!isfinite(rf) || !isfinite(rz) || (!m && (rf>0.01 || rz>0.01))) {
                    fprintf(stderr,"Direct/supplied-reference check failed.\n"); goto cleanup;
                }
                fprintf(csv,"%.17g,%.17g,",rf,rz);
            } else fprintf(csv,",,");
            fprintf(csv,"%s,%" PRId64 ",%" PRId64 ",%d,%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
                    ef<=0.01 && ez<=0.01 ? "PASS" : "OUT_OF_TOLERANCE",run[m].cells,run[m].leaves,run[m].depth,
                    run[m].stats.visited_cells,run[m].stats.accepted_cells,run[m].stats.direct_pairs);
        }
    }
    if (ferror(csv)) goto cleanup;
    if (fclose(csv)) { csv=NULL; goto cleanup; }
    csv=NULL;
    if (reference) {
        forces=output(argv[2],"-forces.csv");
        if (!forces) goto cleanup;
        fprintf(forces,"node_id,direct_Frep_x,direct_Frep_y,barnes_hut_Frep_x,barnes_hut_Frep_y\n");
        for (int i=0; i<n; ++i)
            fprintf(forces,"%" PRId64 ",%.17g,%.17g,%.17g,%.17g\n",order[i],run[0].F[2*i],run[0].F[2*i+1],run[1].F[2*i],run[1].F[2*i+1]);
        if (ferror(forces)) goto cleanup;
        if (fclose(forces)) { forces=NULL; goto cleanup; }
        forces=NULL;
    }
    printf("BH vs direct: Frep error %.6f%% | Z error %.6f%% | quality: %s\n",100*worst_F,100*worst_Z,
           worst_F<=0.01 && worst_Z<=0.01 ? "PASS" : "OUT_OF_TOLERANCE");
    rc=0;
cleanup:
    if (csv) fclose(csv);
    if (forces) fclose(forces);
    if (initialized && backend->finish && backend->finish(backend->context)) rc=1;
    for (int m=0; m<2; ++m) { free(oracle[m].F); free(run[m].F); }
    free(Y); free(order); free(reference); free(state.Y0);
    free(ref.beta); free(ref.Fattr); free(ref.Frep);
    printf("Direct comparison validation: %s\n",rc ? "FAIL" : "PASS");
    return rc;
}
