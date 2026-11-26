/* Sequential baseline: P, attraction, tree, centers, walk, normalization, gradient. */
#define _POSIX_C_SOURCE 200809L
#include "attraction.h"
#include "repulsion.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double seconds(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC,&t)) { perror("clock_gettime"); exit(1); }
    return t.tv_sec+t.tv_nsec*1e-9;
}

static double error(const double *x, const double *ref, int64_t n) {
    double worst=0, scale=0;
    for (int64_t k=0; k<n; ++k) {
        if (!isfinite(x[k]) || !isfinite(ref[k])) return INFINITY;
        worst=fmax(worst,fabs(x[k]-ref[k])); scale=fmax(scale,fabs(ref[k]));
    }
    return scale>0 ? worst/scale : worst;
}

static FILE *output(const char *prefix, const char *suffix) {
    char path[4096];
    int len=snprintf(path,sizeof path,"%s%s",prefix,suffix);
    if (len<0 || (size_t)len>=sizeof path) return NULL;
    FILE *f=fopen(path,"w");
    if (!f) perror(path);
    return f;
}

static int save(const char *prefix, int64_t n, const probabilities_t *P,
                const double *A, const double *F, const double *G,
                const char *report, const double *times, int capacity, double theta) {
    FILE *f=output(prefix,"-forces.csv");
    if (!f) return -1;
    int failed=fprintf(f,"node,beta,Fattr_x,Fattr_y,Frep_x,Frep_y,gradient_x,gradient_y\n")<0;
    for (int64_t i=0; i<n; ++i)
        if (fprintf(f,"%lld,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g\n",
                    (long long)i,P->beta[i],A[2*i],A[2*i+1],F[2*i],F[2*i+1],G[2*i],G[2*i+1])<0) failed=1;
    if (fclose(f)) failed=1;
    if (failed) return -1;
    f=output(prefix,"-check.txt");
    if (!f) return -1;
    failed=fputs(report,f)==EOF;
    if (fclose(f)) failed=1;
    if (failed) return -1;
    f=output(prefix,"-timings.csv");
    if (!f) return -1;
    const char *names[]={"probabilities","attraction","tree_build","centers_of_mass",
                         "barnes_hut_walk","normalization","gradient"};
    failed=fprintf(f,"run,version,threads,n,leaf_capacity,theta,phase,seconds\n")<0;
    for (int j=0; j<7; ++j)
        if (fprintf(f,"1,sequential,1,%lld,%d,%.17g,%s,%.9g\n",(long long)n,
                    capacity,theta,names[j],times[j])<0) failed=1;
    if (fclose(f)) failed=1;
    return failed ? -1 : 0;
}

int main(int argc, char **argv) {
    if (argc<2 || argc>5) {
        fprintf(stderr,"usage: %s data/<graph> [output-prefix [leaf-capacity [theta]]]\n",argv[0]);
        return 1;
    }
    int capacity=16;
    if (argc>=4) {
        char *end; errno=0;
        long value=strtol(argv[3],&end,10);
        if (errno || end==argv[3] || *end || value<1 || value>INT_MAX) {
            fprintf(stderr,"Leaf capacity must be a positive integer.\n"); return 1;
        }
        capacity=(int)value;
    }
    graph_t W={0}; state_t S={0}; ref_t ref={0}; probabilities_t P={0};
    quadtree_t T={0}; walk_stats_t stats={0};
    double *A=NULL, *F=NULL, *G=NULL, *row_Z=NULL;
    double times[7]={0}, start, Z=0;
    int result=1;
    if (read_graph(argv[1],&W) || read_state(argv[1],&S) || read_ref(argv[1],&ref)) goto cleanup;
    if (W.n<2 || W.n!=S.n || W.n!=ref.n) {
        fprintf(stderr,"Invalid or inconsistent input sizes.\n"); goto cleanup;
    }
    double theta=S.theta;
    if (argc>=5) {
        char *end; errno=0;
        theta=strtod(argv[4],&end);
        if (errno || end==argv[4] || *end) { fprintf(stderr,"Invalid theta.\n"); goto cleanup; }
    }
    if (!isfinite(theta) || theta<0) { fprintf(stderr,"Theta must be finite and nonnegative.\n"); goto cleanup; }
    A=malloc((size_t)W.n*2*sizeof(*A)); F=malloc((size_t)W.n*2*sizeof(*F));
    G=malloc((size_t)W.n*2*sizeof(*G)); row_Z=malloc((size_t)W.n*sizeof(*row_Z));
    if (!A || !F || !G || !row_Z) { fprintf(stderr,"Cannot allocate force arrays.\n"); goto cleanup; }
    start=seconds();
    if (probabilities_build(&W,S.u,&P)) goto computation_error;
    times[0]=seconds()-start;
    start=seconds();
    if (attraction_compute(&W,&P,S.Y0,A)) goto computation_error;
    times[1]=seconds()-start;
    start=seconds();
    if (quadtree_build(S.Y0,W.n,capacity,&T)) goto computation_error;
    times[2]=seconds()-start;
    start=seconds();
    if (quadtree_centers(&T)) goto computation_error;
    times[3]=seconds()-start;
    start=seconds();
    if (repulsion_walk(&T,theta,F,row_Z,&stats)) goto computation_error;
    times[4]=seconds()-start;
    start=seconds();
    if (repulsion_normalize(W.n,F,row_Z,&Z)) goto computation_error;
    times[5]=seconds()-start;
    start=seconds();
    if (gradient_assemble(W.n,A,F,G)) goto computation_error;
    times[6]=seconds()-start;

    double beta_error=error(P.beta,ref.beta,W.n);
    double attr_error=error(A,ref.Fattr,2*W.n);
    double rep_error=error(F,ref.Frep,2*W.n);
    double z_error=isfinite(ref.Z) && ref.Z>0 ? fabs(Z-ref.Z)/ref.Z : INFINITY;
    double sparse_tolerance=P.uniform_rows==W.n ? 1e-12 : 1e-4;
    int sparse_ok=beta_error<=sparse_tolerance && attr_error<=sparse_tolerance;
    int rep_ok=rep_error<=1e-2, z_ok=z_error<=1e-2;
    result=!(sparse_ok && rep_ok && z_ok);
    char report[8192];
    int length=snprintf(report,sizeof report,
        "STEP 3: quadtree, repulsion and gradient (sequential)\n"
        "Nodes: %lld | connections: %lld | u: %.8g | theta: %.8g\n"
        "Leaf capacity: %d (provisional; tuning is still pending)\n"
        "Tree: %lld cells | %lld leaves | max depth: %d | oversized leaves: %lld\n"
        "First repulsion: (%.10g, %.10g)\nReference:       (%.10g, %.10g)\n"
        "Repulsion normalized error: %.9g (%.6g%%) | check <= 0.01: %s\n"
        "Z: %.17g\nReference Z: %.17g\n"
        "Z relative error: %.9g (%.6g%%) | check <= 0.01: %s\n"
        "Beta normalized error: %.9g | attraction normalized error: %.9g\n"
        "Previous-step reference checks: %s\n"
        "First gradient = 4 * (attraction - repulsion): (%.10g, %.10g)\n"
        "Visited cells: %llu | accepted groups: %llu | direct point pairs: %llu\n"
        "Exact ordered pairs would be: %llu\n"
        "Times in seconds (one check run, not a benchmark):\n"
        "  P: %.6f | attraction: %.6f | tree construction: %.6f\n"
        "  centers of mass: %.6f | tree walk: %.6f\n"
        "  global normalization: %.6f | gradient: %.6f\n"
        "Reference repulsion/Z use theta=0.1; this check uses theta=%.8g.\n"
        "Overall reference check: %s\n",
        (long long)W.n,(long long)(W.nnz/2),S.u,theta,capacity,
        (long long)T.used,(long long)T.leaves,T.max_depth,(long long)T.oversized_leaves,
        F[0],F[1],ref.Frep[0],ref.Frep[1],rep_error,100*rep_error,rep_ok?"PASS":"FAIL",
        Z,ref.Z,z_error,100*z_error,z_ok?"PASS":"FAIL",beta_error,attr_error,sparse_ok?"PASS":"FAIL",
        G[0],G[1],(unsigned long long)stats.visited_cells,(unsigned long long)stats.accepted_cells,
        (unsigned long long)stats.direct_pairs,(unsigned long long)W.n*(unsigned long long)(W.n-1),
        times[0],times[1],times[2],times[3],times[4],times[5],times[6],theta,result?"FAIL":"PASS");
    if (length<0 || (size_t)length>=sizeof report) goto computation_error;
    fputs(report,stdout);
    if (argc>=3) {
        if (save(argv[2],W.n,&P,A,F,G,report,times,capacity,theta)) {
            fprintf(stderr,"Could not save all outputs.\n"); result=1;
        } else printf("Saved %s-forces.csv, %s-check.txt, %s-timings.csv\n",argv[2],argv[2],argv[2]);
    }
    goto cleanup;
computation_error:
    fprintf(stderr,"Computation failed: invalid input, allocation or numerical error.\n");
    result=1;
cleanup:
    free(A); free(F); free(G); free(row_Z);
    quadtree_free(&T); probabilities_free(&P); free_graph(&W);
    free(S.Y0); free(ref.beta); free(ref.Fattr); free(ref.Frep);
    return result;
}
