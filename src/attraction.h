#ifndef ATTRACTION_H
#define ATTRACTION_H

#include "probabilities.h"

/* Compute the unscaled Fattr term in the assignment, not 4*Fattr and not
 * the descent direction. Y and F contain interleaved x,y coordinates.
 * W and P must be valid symmetric sparse matrices, as produced by step 1.
 * F must be a separate, caller-allocated array of 2*W->n doubles.
 */
int attraction_compute(const graph_t *W, const probabilities_t *P,
                       const double *Y, double *F);
int attraction_compute_work(const graph_t *W, const probabilities_t *P,
                            const double *Y, double *F, const executor_t *executor);

#endif
