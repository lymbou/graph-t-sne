#define _POSIX_C_SOURCE 200809L
#include "solver.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

const char *const phase_names[PHASES]={"probabilities","attraction","tree_build",
    "centers_of_mass","barnes_hut_walk","normalization","gradient"};

double monotonic_seconds(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC,&t)) { perror("clock_gettime"); exit(1); }
    return t.tv_sec+t.tv_nsec*1e-9;
}

void solution_free(solution_t *s) {
    if (!s) return;
    probabilities_free(&s->P); quadtree_free(&s->tree);
    free(s->attraction); free(s->repulsion); free(s->gradient);
    *s=(solution_t){0};
}

int solve_gradient(const graph_t *W, const double *Y, double u, double theta,
                    int capacity, const executor_t *executor, solution_t *s) {
    if (!s || !W || !Y || W->n<2 || (uint64_t)W->n>SIZE_MAX/(2*sizeof(double))) return -1;
    *s=(solution_t){0};
    double *row_Z=malloc((size_t)W->n*sizeof(*row_Z));
    s->attraction=malloc((size_t)W->n*2*sizeof(double));
    s->repulsion=malloc((size_t)W->n*2*sizeof(double));
    s->gradient=malloc((size_t)W->n*2*sizeof(double));
    if (!row_Z || !s->attraction || !s->repulsion || !s->gradient) goto fail;
    double start=monotonic_seconds();
    if (probabilities_build_work(W,u,&s->P,executor)) goto fail;
    s->seconds[0]=monotonic_seconds()-start;
    start=monotonic_seconds();
    if (attraction_compute_work(W,&s->P,Y,s->attraction,executor)) goto fail;
    s->seconds[1]=monotonic_seconds()-start;
    start=monotonic_seconds();
    if (quadtree_build_work(Y,W->n,capacity,&s->tree,executor)) goto fail;
    s->seconds[2]=monotonic_seconds()-start;
    start=monotonic_seconds();
    if (quadtree_centers_work(&s->tree,executor)) goto fail;
    s->seconds[3]=monotonic_seconds()-start;
    start=monotonic_seconds();
    if (repulsion_walk_work(&s->tree,theta,s->repulsion,row_Z,&s->stats,executor)) goto fail;
    s->seconds[4]=monotonic_seconds()-start;
    start=monotonic_seconds();
    if (repulsion_normalize_work(W->n,s->repulsion,row_Z,&s->Z,executor)) goto fail;
    s->seconds[5]=monotonic_seconds()-start;
    start=monotonic_seconds();
    if (gradient_assemble_work(W->n,s->attraction,s->repulsion,s->gradient,executor)) goto fail;
    s->seconds[6]=monotonic_seconds()-start;
    free(row_Z);
    return 0;
fail:
    free(row_Z); solution_free(s);
    return -1;
}
