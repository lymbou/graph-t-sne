/* Common correctness driver for parallel implementations. */
#include "solver.h"
#include "parallel_cli.h"
#include "direct_cli.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static int agreement_errors(const solution_t *s, const solution_t *serial,
                            const graph_t *W, double differences[7]) {
    differences[0]=normalized_error(s->P.beta,serial->P.beta,W->n);
    differences[1]=normalized_error(s->P.conditional,serial->P.conditional,W->nnz);
    differences[2]=normalized_error(s->P.value,serial->P.value,W->nnz);
    differences[3]=normalized_error(s->attraction,serial->attraction,2*W->n);
    differences[4]=normalized_error(s->repulsion,serial->repulsion,2*W->n);
    differences[5]=fabs(s->Z-serial->Z)/serial->Z;
    differences[6]=normalized_error(s->gradient,serial->gradient,2*W->n);
    for (int i=0; i<7; ++i)
        if (!isfinite(differences[i]) || differences[i]>1e-12) return 0;
    return s->tree.used==serial->tree.used && s->tree.leaves==serial->tree.leaves &&
        s->tree.max_depth==serial->tree.max_depth &&
        s->tree.oversized_leaves==serial->tree.oversized_leaves &&
        s->stats.visited_cells==serial->stats.visited_cells &&
        s->stats.accepted_cells==serial->stats.accepted_cells &&
        s->stats.direct_pairs==serial->stats.direct_pairs;
}

static int reference_errors(const solution_t *s, const ref_t *ref, int64_t n,
                            double errors[4]) {
    errors[0]=normalized_error(s->P.beta,ref->beta,n);
    errors[1]=normalized_error(s->attraction,ref->Fattr,2*n);
    errors[2]=normalized_error(s->repulsion,ref->Frep,2*n);
    errors[3]=isfinite(ref->Z) && ref->Z>0 ? fabs(s->Z-ref->Z)/ref->Z : INFINITY;
    double tolerance=s->P.uniform_rows==n ? 1e-12 : 1e-4;
    return errors[0]<=tolerance && errors[1]<=tolerance && errors[2]<=.01 && errors[3]<=.01;
}

/* A leaf sweep measures approximation quality, including rejected candidates.
 * It may retain a finite repulsion/Z error above 1%, but never an incorrect
 * probability/attraction result or a disagreement with its serial oracle. */
static int sweep_reference_valid(const solution_t *s, int64_t n, const double errors[4]) {
    for (int i=0; i<4; ++i) if (!isfinite(errors[i])) return 0;
    double tolerance=s->P.uniform_rows==n ? 1e-12 : 1e-4;
    return errors[0]<=tolerance && errors[1]<=tolerance;
}

static FILE *output(const char *prefix, const char *suffix) {
    char path[4096];
    int length=snprintf(path,sizeof path,"%s%s",prefix,suffix);
    if (length<0 || (size_t)length>=sizeof path) return NULL;
    FILE *f=fopen(path,"w");
    if (!f) perror(path);
    return f;
}

static int save_forces(const char *prefix, int64_t n, const solution_t *s) {
    FILE *f=output(prefix,"-forces.csv");
    if (!f) return -1;
    int failed=fprintf(f,"node,beta,Fattr_x,Fattr_y,Frep_x,Frep_y,gradient_x,gradient_y\n")<0;
    for (int64_t i=0; i<n; ++i)
        if (fprintf(f,"%lld,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g\n",(long long)i,
            s->P.beta[i],s->attraction[2*i],s->attraction[2*i+1],s->repulsion[2*i],
            s->repulsion[2*i+1],s->gradient[2*i],s->gradient[2*i+1])<0) failed=1;
    if (fclose(f)) failed=1;
    return failed ? -1 : 0;
}

static int save(const char *prefix, int64_t n, int threads, int capacity, double theta,
                const solution_t *s, const solution_t *serial, const char *report, const char *csv_name) {
    if (save_forces(prefix,n,s)) return -1;
    FILE *f=output(prefix,"-check.txt");
    if (!f) return -1;
    int failed=fputs(report,f)==EOF;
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

/* Benchmark one configuration in its own process. Serial measurements never
 * initialize a parallel team: idle/spinning workers cannot compete with them.
 * The shell/Python driver randomizes the order of these separate processes. */
static int benchmark_cli(int argc, char **argv, const parallel_backend_t *backend, int experiment) {
    const int leaf_sweep=experiment==1, profile=experiment==2;
    if (argc!=(profile ? 9 : 8) || (strcmp(argv[3],"serial") && strcmp(argv[3],"parallel")) ||
        (profile && strcmp(argv[8],"save") && strcmp(argv[8],"no-save"))) {
        fprintf(stderr,"benchmark usage: --benchmark data/<graph> output-prefix "
                       "serial|parallel workers repeats leaf-capacity theta\n"
                       "--profile-benchmark adds a final save|no-save argument.\n");
        return 1;
    }
    const int parallel=strcmp(argv[3],"parallel")==0;
    int workers=integer(argv[4],256), repeats=integer(argv[5],1000);
    int capacity=integer(argv[6],1000000);
    char *end; errno=0; double theta=strtod(argv[7],&end);
    if (workers<1 || repeats<1 || capacity<1 || (!parallel && workers!=1) ||
        errno || end==argv[7] || *end || !isfinite(theta) || theta<0) {
        fprintf(stderr,"Invalid benchmark parameters.\n"); return 1;
    }
    graph_t W={0}; state_t state={0}; ref_t ref={0};
    solution_t oracle={0}, run={0}; executor_t executor={0};
    FILE *csv=NULL, *metrics=NULL;
    int result=1, initialized=0;
    double max_difference=0, max_ref[4]={0}, startup=0;
    if (read_graph(argv[1],&W) || read_state(argv[1],&state) || read_ref(argv[1],&ref)) goto cleanup;
    if (W.n!=state.n || W.n!=ref.n) goto cleanup;
    /* Untimed serial oracle; also the serial mode's one complete warm-up. */
    if (solve_gradient(&W,state.Y0,state.u,theta,capacity,NULL,&oracle)) goto cleanup;
    double reference[4];
    int oracle_reference_ok=reference_errors(&oracle,&ref,W.n,reference);
    if (!oracle_reference_ok && !(leaf_sweep && sweep_reference_valid(&oracle,W.n,reference))) {
        fprintf(stderr,"Benchmark serial oracle failed the supplied reference.\n"); goto cleanup;
    }
    if (parallel) {
        double start=monotonic_seconds();
        if (backend->initialize(backend->context,workers,&executor)) goto cleanup;
        initialized=1; startup=monotonic_seconds()-start;
    }
    csv=output(argv[2],"-timings.csv");
    if (!csv) goto cleanup;
    if (fprintf(csv,"run,version,threads,n,nnz,u,leaf_capacity,theta,phase,seconds\n")<0) goto cleanup;
    if (leaf_sweep || profile) {
        metrics=output(argv[2],"-metrics.csv");
        if (!metrics || fprintf(metrics,"run,version,threads,n,nnz,u,leaf_capacity,theta,"
            "cells,leaves,max_depth,oversized_leaves,visited_cells,accepted_groups,direct_pairs,"
            "Z,serial_error_max,beta_error,attraction_error,repulsion_error,z_error,reference_check,"
            "uniform_rows,capped_rows\n")<0) goto cleanup;
    }
    for (int repeat=parallel ? 0 : 1; repeat<=repeats; ++repeat) {
        /* Repeat 0 is the parallel mode's complete, excluded warm-up.
           Every repetition starts from the same supplied Y0 and fresh output. */
        double start=monotonic_seconds();
        if (solve_gradient(&W,state.Y0,state.u,theta,capacity,
                           parallel ? &executor : NULL,&run)) goto cleanup;
        double wall=monotonic_seconds()-start;
        double differences[7];
        int agreement=agreement_errors(&run,&oracle,&W,differences);
        int reference_ok=reference_errors(&run,&ref,W.n,reference);
        if (!agreement || (!reference_ok && !(leaf_sweep && sweep_reference_valid(&run,W.n,reference)))) {
            fprintf(stderr,"Benchmark validation failed at repetition %d.\n",repeat); goto cleanup;
        }
        for (int i=0; i<7; ++i) max_difference=fmax(max_difference,differences[i]);
        for (int i=0; i<4; ++i) max_ref[i]=fmax(max_ref[i],reference[i]);
        if (repeat>0) {
            if (metrics) {
                double largest=0;
                for (int i=0; i<7; ++i) largest=fmax(largest,differences[i]);
                if (fprintf(metrics,"%d,%s,%d,%lld,%lld,%.17g,%d,%.17g,"
                    "%lld,%lld,%d,%lld,%llu,%llu,%llu,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%s,%lld,%lld\n",
                    repeat,parallel ? backend->csv_name : "sequential",workers,
                    (long long)W.n,(long long)W.nnz,state.u,capacity,theta,
                    (long long)run.tree.used,(long long)run.tree.leaves,run.tree.max_depth,
                    (long long)run.tree.oversized_leaves,(unsigned long long)run.stats.visited_cells,
                    (unsigned long long)run.stats.accepted_cells,(unsigned long long)run.stats.direct_pairs,
                    run.Z,largest,reference[0],reference[1],reference[2],reference[3],
                    reference_ok ? "PASS" : "OUT_OF_TOLERANCE",
                    (long long)run.P.uniform_rows,(long long)run.P.capped_rows)<0) goto cleanup;
            }
            double sum=0;
            for (int phase=0; phase<PHASES; ++phase) sum+=run.seconds[phase];
            for (int phase=0; phase<PHASES+2; ++phase) {
                const char *name=phase<PHASES ? phase_names[phase] :
                                 phase==PHASES ? "total_phases" : "solve_wall";
                double seconds=phase<PHASES ? run.seconds[phase] : phase==PHASES ? sum : wall;
                if (!isfinite(seconds) || seconds<0 ||
                    fprintf(csv,"%d,%s,%d,%lld,%lld,%.17g,%d,%.17g,%s,%.17g\n",
                        repeat,parallel ? backend->csv_name : "sequential",workers,
                        (long long)W.n,(long long)W.nnz,state.u,capacity,theta,name,seconds)<0) goto cleanup;
            }
        }
        /* Only the last measured result is saved, after all its timers stop. */
        if (profile && repeat==repeats && strcmp(argv[8],"save")==0 &&
            save_forces(argv[2],W.n,&run)) goto cleanup;
        /* Validation and freeing outputs are outside the timed solve call. */
        solution_free(&run);
    }
    printf("Benchmark: %s | mode: %s | workers: %d | measured repetitions: %d\n",
           backend->label,argv[3],workers,repeats);
    printf("Compiler: %s\n",__VERSION__);
    printf("Excluded warm-ups: 1 %s solve%s\n",argv[3],parallel ? " plus serial oracle" : "");
    printf("Backend initialization/warm-up: %.9g s (excluded)\n",startup);
    printf("Maximum serial agreement error: %.9g\n",max_difference);
    printf("Maximum reference errors: beta %.9g | attraction %.9g | repulsion %.9g | Z %.9g\n",
           max_ref[0],max_ref[1],max_ref[2],max_ref[3]);
    printf("Serial-oracle Z: %.17g | cells: %lld | leaves: %lld | depth: %d\n",
           oracle.Z,(long long)oracle.tree.used,(long long)oracle.tree.leaves,oracle.tree.max_depth);
    if (leaf_sweep)
        printf("Approximation quality (1%% limits): %s\n",
               max_ref[2]<=.01 && max_ref[3]<=.01 ? "PASS" : "OUT_OF_TOLERANCE");
    printf("Benchmark validation: PASS\n");
    result=0;
cleanup:
    if (csv && fclose(csv)) result=1;
    if (metrics && fclose(metrics)) result=1;
    if (initialized && backend->finish && backend->finish(backend->context)) return 1;
    solution_free(&run); solution_free(&oracle); free_graph(&W);
    free(state.Y0); free(ref.beta); free(ref.Fattr); free(ref.Frep);
    if (result) fprintf(stderr,"Benchmark incomplete; do not use partial timings.\n");
    return result;
}

int parallel_cli(int argc, char **argv, const parallel_backend_t *backend) {
    if (argc>1 && strcmp(argv[1],"--profile-benchmark")==0)
        return benchmark_cli(argc-1,argv+1,backend,2);
    if (argc>1 && strcmp(argv[1],"--direct-benchmark")==0)
        return direct_cli(argc-1,argv+1,backend);
    if (argc>1 && strcmp(argv[1],"--benchmark")==0)
        return benchmark_cli(argc-1,argv+1,backend,0);
    if (argc>1 && strcmp(argv[1],"--leaf-benchmark")==0)
        return benchmark_cli(argc-1,argv+1,backend,1);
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
    double differences[7], errors[4];
    int agreement=agreement_errors(&parallel,&serial,&W,differences);
    int reference_ok=reference_errors(&parallel,&ref,W.n,errors);
    double beta_error=errors[0], attr_error=errors[1], rep_error=errors[2], z_error=errors[3];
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
