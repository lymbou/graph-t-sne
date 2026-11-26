#ifndef HW1_REPULSION_H
#define HW1_REPULSION_H
#include "quadtree.h"

typedef struct {
    uint64_t visited_cells, accepted_cells, direct_pairs;
} walk_stats_t;

/* Output R has 2*n unnormalized components; row_Z has n sums. */
int repulsion_walk(const quadtree_t *T, double theta, double *R,
                   double *row_Z, walk_stats_t *stats);
/* Sum all row_Z values into ONE global Z and normalize R in place. */
int repulsion_normalize(int64_t n, double *R, const double *row_Z, double *Z);
/* Independent O(n^2) oracle for small tests, returning normalized Frep. */
int repulsion_direct(const double *Y, int64_t n, double *Frep, double *Z);
int gradient_assemble(int64_t n, const double *Fattr, const double *Frep, double *G);
int repulsion_walk_work(const quadtree_t *T, double theta, double *R, double *row_Z,
                        walk_stats_t *stats, const executor_t *executor);
int repulsion_normalize_work(int64_t n, double *R, const double *row_Z, double *Z,
                             const executor_t *executor);
int repulsion_direct_work(const double *Y, int64_t n, double *Frep, double *Z,
                          const executor_t *executor);
int gradient_assemble_work(int64_t n, const double *Fattr, const double *Frep,
                           double *G, const executor_t *executor);
#endif
