#ifndef HW1_SOLVER_H
#define HW1_SOLVER_H
#include "attraction.h"
#include "repulsion.h"
enum { PHASES=7 };
extern const char *const phase_names[PHASES];
typedef struct {
    probabilities_t P;
    quadtree_t tree;
    double *attraction, *repulsion, *gradient;
    double Z, seconds[PHASES];
    walk_stats_t stats;
} solution_t;
/* W/Y are borrowed. Initialize output to {0}; free before reusing it. */
int solve_gradient(const graph_t *W, const double *Y, double u, double theta,
                    int leaf_capacity, const executor_t *executor, solution_t *out);
void solution_free(solution_t *out);
double monotonic_seconds(void);
#endif
