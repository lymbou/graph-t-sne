/* Common correctness driver for parallel implementations. */
#include "solver.h"
#include "parallel_cli.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int integer(const char *text, int maximum) {
    char *end; errno=0;
    long value=strtol(text,&end,10);
    return errno || end==text || *end || value<1 || value>maximum ? -1 : (int)value;
}

static double normalized_error(const double *x, const double *ref, int64_t n) {
    double largest=0, difference=0;
    for (int64_t k=0; k<n; ++k) {
        if (!isfinite(x[k]) || !isfinite(ref[k])) return INFINITY;
        largest=fmax(largest,fabs(ref[k])); difference=fmax(difference,fabs(x[k]-ref[k]));
    }
    return largest>0 ? difference/largest : difference;
}

static FILE *output(const char *prefix, const char *suffix) {
    char path[4096];
    int length=snprintf(path,sizeof path,"%s%s",prefix,suffix);
    if (length<0 || (size_t)length>=sizeof path) return NULL;
    FILE *f=fopen(path,"w");
    if (!f) perror(path);
    return f;
}

static int save(const char *prefix, int64_t n, int threads, int capacity, double theta,
                const solution_t *s, const solution_t *serial, const char *report, const char *csv_name) {
    FILE *f=output(prefix,"-forces.csv");
    if (!f) return -1;
    int failed=fprintf(f,"node,beta,Fattr_x,Fattr_y,Frep_x,Frep_y,gradient_x,gradient_y\n")<0;
    for (int64_t i=0; i<n; ++i)
        if (fprintf(f,"%lld,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g\n",(long long)i,
            s->P.beta[i],s->attraction[2*i],s->attraction[2*i+1],s->repulsion[2*i],
            s->repulsion[2*i+1],s->gradient[2*i],s->gradient[2*i+1])<0) failed=1;
    if (fclose(f)) failed=1;
    if (failed) return -1;
    f=output(prefix,"-check.txt");
    if (!f) return -1;
    failed=fputs(report,f)==EOF;
    if (fclose(f)) failed=1;
    if (failed) return -1;
    f=output(prefix,"-timings.csv");
    if (!f) return -1;
    failed=fprintf(f,"run,version,threads,n,leaf_capacity,theta,phase,seconds\n")<0;
    for (int version=0; version<2; ++version) {
        const solution_t *run=version ? s : serial;
        for (int phase=0; phase<PHASES; ++phase)
            if (fprintf(f,"1,%s,%d,%lld,%d,%.17g,%s,%.9g\n",version?csv_name:"sequential",
                version?threads:1,(long long)n,capacity,theta,phase_names[phase],run->seconds[phase])<0) failed=1;
    }
    if (fclose(f)) failed=1;
    return failed ? -1 : 0;
}

int parallel_cli(int argc, char **argv, const parallel_backend_t *backend) {
    if (argc<2 || argc>6) {
        fprintf(stderr,"usage: %s data/<graph> [output-prefix [threads [leaf-capacity [theta]]]]\n",argv[0]);
        return 1;
    }
    int threads=argc>=4 ? integer(argv[3],256) : 4;
    int capacity=argc>=5 ? integer(argv[4],1000000) : 16;
    if (threads<1 || capacity<1) { fprintf(stderr,"Invalid thread count or leaf capacity.\n"); return 1; }
    graph_t W={0}; state_t state={0}; ref_t ref={0};
    solution_t serial={0}, parallel={0};
    executor_t executor={0};
    int result=1;
    if (read_graph(argv[1],&W) || read_state(argv[1],&state) || read_ref(argv[1],&ref)) goto cleanup;
    if (W.n!=state.n || W.n!=ref.n) { fprintf(stderr,"Input sizes differ.\n"); goto cleanup; }
    double theta=state.theta;
    if (argc>=6) {
        char *end; errno=0; theta=strtod(argv[5],&end);
        if (errno || end==argv[5] || *end) goto bad_theta;
    }
    if (!isfinite(theta) || theta<0) goto bad_theta;

    /* File reading and thread creation are outside computational phase timers.
       Run the serial oracle as well: this executable is a correctness check. */
    if (solve_gradient(&W,state.Y0,state.u,theta,capacity,NULL,&serial)) goto computation_error;
    double start=monotonic_seconds();
    if (backend->initialize(backend->context,threads,&executor)) goto computation_error;
    double startup=monotonic_seconds()-start;
    if (solve_gradient(&W,state.Y0,state.u,theta,capacity,&executor,&parallel)) goto computation_error;
    double differences[]={
        normalized_error(parallel.P.beta,serial.P.beta,W.n),
        normalized_error(parallel.P.conditional,serial.P.conditional,W.nnz),
        normalized_error(parallel.P.value,serial.P.value,W.nnz),
        normalized_error(parallel.attraction,serial.attraction,2*W.n),
        normalized_error(parallel.repulsion,serial.repulsion,2*W.n),
        fabs(parallel.Z-serial.Z)/serial.Z,
        normalized_error(parallel.gradient,serial.gradient,2*W.n)};
    int agreement=1;
    for (int i=0; i<7; ++i) if (!isfinite(differences[i]) || differences[i]>1e-12) agreement=0;
    if (parallel.tree.used!=serial.tree.used || parallel.tree.leaves!=serial.tree.leaves ||
        parallel.tree.max_depth!=serial.tree.max_depth ||
        parallel.stats.visited_cells!=serial.stats.visited_cells ||
        parallel.stats.accepted_cells!=serial.stats.accepted_cells ||
        parallel.stats.direct_pairs!=serial.stats.direct_pairs) agreement=0;
    double beta_error=normalized_error(parallel.P.beta,ref.beta,W.n);
    double attr_error=normalized_error(parallel.attraction,ref.Fattr,2*W.n);
    double rep_error=normalized_error(parallel.repulsion,ref.Frep,2*W.n);
    double z_error=isfinite(ref.Z) && ref.Z>0 ? fabs(parallel.Z-ref.Z)/ref.Z : INFINITY;
    double tolerance=parallel.P.uniform_rows==W.n ? 1e-12 : 1e-4;
    int reference_ok=beta_error<=tolerance && attr_error<=tolerance && rep_error<=.01 && z_error<=.01;
    result=!(agreement && reference_ok);
    char report[8192];
    int length=snprintf(report,sizeof report,
        "STEP %d: %s gradient | worker threads: %d\n"
        "Nodes: %lld | connections: %lld | theta: %.8g | leaf capacity: %d\n"
        "Tree: %lld cells | %lld leaves | max depth: %d | oversized leaves: %lld\n"
        "Compared with our sequential version (normalized errors):\n"
        "  beta: %.9g | conditional P: %.9g | symmetric P: %.9g\n"
        "  attraction: %.9g | repulsion: %.9g | Z: %.9g | gradient: %.9g\n"
        "Sequential agreement check (tolerance 1e-12): %s\n"
        "Compared with the supplied reference:\n"
        "  beta error: %.9g | attraction error: %.9g\n"
        "  repulsion error: %.9g (%.6g%%) | Z error: %.9g (%.6g%%)\n"
        "Reference check: %s\n"
        "Z: %.17g | reference Z: %.17g\n"
        "First repulsion: (%.10g, %.10g)\nFirst gradient: (%.10g, %.10g)\n"
        "Visited cells: %llu | accepted groups: %llu | direct pairs: %llu\n"
        "Backend startup: %.6f s (outside phase timings)\n"
        "Phase times in seconds: sequential / %s (ONE check run, not a benchmark)\n"
        "  P: %.6f / %.6f\n  attraction: %.6f / %.6f\n"
        "  tree construction: %.6f / %.6f\n  centers of mass: %.6f / %.6f\n"
        "  tree walk: %.6f / %.6f\n  normalization: %.6f / %.6f\n"
        "  gradient: %.6f / %.6f\nOverall %s check: %s\n",
        backend->step,backend->label,threads,(long long)W.n,(long long)(W.nnz/2),theta,capacity,
        (long long)parallel.tree.used,(long long)parallel.tree.leaves,parallel.tree.max_depth,
        (long long)parallel.tree.oversized_leaves,
        differences[0],differences[1],differences[2],differences[3],differences[4],differences[5],differences[6],
        agreement?"PASS":"FAIL",beta_error,attr_error,rep_error,100*rep_error,z_error,100*z_error,
        reference_ok?"PASS":"FAIL",parallel.Z,ref.Z,parallel.repulsion[0],parallel.repulsion[1],
        parallel.gradient[0],parallel.gradient[1],(unsigned long long)parallel.stats.visited_cells,
        (unsigned long long)parallel.stats.accepted_cells,(unsigned long long)parallel.stats.direct_pairs,startup,backend->label,
        serial.seconds[0],parallel.seconds[0],serial.seconds[1],parallel.seconds[1],
        serial.seconds[2],parallel.seconds[2],serial.seconds[3],parallel.seconds[3],
        serial.seconds[4],parallel.seconds[4],serial.seconds[5],parallel.seconds[5],
        serial.seconds[6],parallel.seconds[6],backend->label,result?"FAIL":"PASS");
    if (length<0 || (size_t)length>=sizeof report) goto computation_error;
    fputs(report,stdout);
    if (argc>=3) {
        if (save(argv[2],W.n,threads,capacity,theta,&parallel,&serial,report,backend->csv_name)) {
            fprintf(stderr,"Could not save all results.\n"); result=1;
        } else printf("Saved %s-forces.csv, %s-check.txt, %s-timings.csv\n",argv[2],argv[2],argv[2]);
    }
    goto cleanup;
bad_theta:
    fprintf(stderr,"Theta must be finite and nonnegative.\n"); goto cleanup;
computation_error:
    fprintf(stderr,"Computation failed: invalid input, allocation or thread error.\n"); result=1;
cleanup:
    if (backend->finish && backend->finish(backend->context)) return 1;
    solution_free(&serial); solution_free(&parallel); free_graph(&W);
    free(state.Y0); free(ref.beta); free(ref.Fattr); free(ref.Frep);
    return result;
}
