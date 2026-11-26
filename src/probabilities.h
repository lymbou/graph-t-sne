#ifndef PROBABILITIES_H
#define PROBABILITIES_H

#include "data.h"
#include "work.h"

/* Arrays use exactly the same sparse ordering as W. No dense n*n matrix. */
typedef struct {
    double *beta;        /* n local scale parameters */
    double *conditional; /* nnz probabilities of neighbor j given node i */
    double *value;       /* nnz symmetric joint probabilities P */
    int64_t uniform_rows;
    int64_t capped_rows;
    double max_entropy_error; /* non-uniform rows only */
} probabilities_t;

/* W must be symmetric, positive on edges, sorted, and have no isolated nodes.
 * Returns 0 on success, -1 on invalid input or allocation failure.
 * Capped searches are reported separately; tied maxima may make the requested
 * entropy unattainable, even though the resulting probabilities remain valid.
 */
int probabilities_build(const graph_t *W, double u, probabilities_t *P);
int probabilities_build_work(const graph_t *W, double u, probabilities_t *P,
                             const executor_t *executor);
void probabilities_free(probabilities_t *P);

/* Find the stored entry (row, column), or -1 when absent. */
int64_t graph_find_entry(const graph_t *W, int64_t column, int64_t row);

#endif
