#include "probabilities.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENTROPY_TOLERANCE 1e-5
#define MAX_SEARCH_STEPS 100

int64_t graph_find_entry(const graph_t *W, int64_t column, int64_t row) {
    int64_t lo = W->colptr[column], hi = W->colptr[column + 1];
    while (lo < hi) {
        int64_t mid = lo + (hi - lo) / 2;
        if (W->row[mid] < row) lo = mid + 1;
        else hi = mid;
    }
    return lo < W->colptr[column + 1] && W->row[lo] == row ? lo : -1;
}

void probabilities_free(probabilities_t *P) {
    free(P->beta);
    free(P->conditional);
    free(P->value);
    memset(P, 0, sizeof(*P));
}

/* Evaluate (w/max(w))^beta and normalize it. Logs avoid overflow. At least
 * one scaled weight is exactly 1, so the denominator cannot vanish. */
static double row_entropy(const double *log_ratio, int64_t degree,
                          double beta, double *probability) {
    double total = 0.0;
    for (int64_t k = 0; k < degree; ++k) {
        probability[k] = exp(beta * log_ratio[k]);
        total += probability[k];
    }
    double entropy = 0.0;
    for (int64_t k = 0; k < degree; ++k) {
        probability[k] /= total;
        if (probability[k] > 0.0)
            entropy -= probability[k] * log(probability[k]);
    }
    return entropy;
}

typedef struct {
    int64_t max_degree, uniform, capped;
    double entropy_error;
    double *log_ratio;
} row_scratch_t;
typedef struct {
    const graph_t *W; probabilities_t *P; double u; row_scratch_t *scratch;
} probability_job_t;

static int validate_rows(void *arg, int worker, int64_t begin, int64_t finish) {
    probability_job_t *job=arg;
    const graph_t *W=job->W;
    row_scratch_t *s=&job->scratch[worker];
    for (int64_t i = begin; i < finish; ++i) {
        int64_t start = W->colptr[i], end = W->colptr[i + 1];
        if (start < 0 || end > W->nnz || end <= start) return -1;
        if (end - start > s->max_degree) s->max_degree = end - start;
        for (int64_t k = start; k < end; ++k) {
            if (W->row[k] < 0 || W->row[k] >= W->n || W->row[k] == i ||
                !isfinite(W->val[k]) || W->val[k] <= 0.0 ||
                (k > start && W->row[k] <= W->row[k - 1])) return -1;
        }
    }

    return 0;
}

static int conditional_rows(void *arg, int worker, int64_t begin, int64_t finish) {
    probability_job_t *job=arg;
    const graph_t *W=job->W;
    probabilities_t *P=job->P;
    row_scratch_t *s=&job->scratch[worker];
    double *log_ratio=s->log_ratio, u=job->u;

    /* Part 1: each node distributes probability among its own neighbors.
     * Since W is symmetric, a CSC column contains that node's neighbors. */
    for (int64_t i = begin; i < finish; ++i) {
        int64_t start = W->colptr[i], degree = W->colptr[i + 1] - start;
        double smallest = W->val[start], largest = W->val[start];
        for (int64_t k = start + 1; k < start + degree; ++k) {
            smallest = fmin(smallest, W->val[k]);
            largest = fmax(largest, W->val[k]);
        }
        if (smallest == largest || u >= (double)degree) {
            ++s->uniform;
            for (int64_t k = start; k < start + degree; ++k)
                P->conditional[k] = 1.0 / (double)degree;
            continue; /* beta remains 0 for uniform rows */
        }

        for (int64_t k = 0; k < degree; ++k)
            log_ratio[k] = log(W->val[start + k]) - log(largest);

        double target = log(fmin(u, (double)degree));
        double lower = 0.0, upper = INFINITY, beta = 1.0, error = 0.0;
        int converged = 0;
        for (int step = 0; step < MAX_SEARCH_STEPS; ++step) {
            double entropy = row_entropy(log_ratio, degree, beta,
                                         P->conditional + start);
            error = entropy - target;
            if (fabs(error) < ENTROPY_TOLERANCE) {
                converged = 1;
                break;
            }
            /* Do not change beta after the last evaluation: the saved beta
             * must describe the saved conditional probabilities. */
            if (step + 1 == MAX_SEARCH_STEPS) break;
            if (error > 0.0) {
                lower = beta;
                beta = isfinite(upper) ? (lower + upper) / 2.0 : 2.0 * beta;
            } else {
                upper = beta;
                beta = (lower + upper) / 2.0;
            }
        }
        P->beta[i] = beta;
        s->entropy_error = fmax(s->entropy_error, fabs(error));
        if (!converged) ++s->capped;
    }
    return 0;
}

static int symmetric_rows(void *arg, int worker, int64_t begin, int64_t finish) {
    (void)worker;
    probability_job_t *job=arg;
    const graph_t *W=job->W;
    probabilities_t *P=job->P;

    /* Part 2: combine both directions. Each undirected edge is stored twice,
     * so dividing by 2*n gives a symmetric P whose total is 1. */
    for (int64_t i = begin; i < finish; ++i) {
        for (int64_t k = W->colptr[i]; k < W->colptr[i + 1]; ++k) {
            int64_t reverse = graph_find_entry(W, W->row[k], i);
            if (reverse < 0 || W->val[k] != W->val[reverse]) {
                return -1;
            }
            P->value[k] = (P->conditional[k] + P->conditional[reverse]) /
                          (2.0 * (double)W->n);
        }
    }
    return 0;
}

int probabilities_build_work(const graph_t *W, double u, probabilities_t *P,
                             const executor_t *executor) {
    if (!P) return -1;
    memset(P,0,sizeof(*P));
    if (!W || W->n<=0 || W->nnz<=0 || !isfinite(u) || u<1 ||
        !W->colptr || !W->row || !W->val || W->colptr[0]!=0 ||
        W->colptr[W->n]!=W->nnz || work_workers(executor)<1 ||
        (uint64_t)W->n>SIZE_MAX/sizeof(double) ||
        (uint64_t)W->nnz>SIZE_MAX/sizeof(double)) return -1;
    int workers=work_workers(executor), result=-1;
    row_scratch_t *scratch=calloc((size_t)workers,sizeof(*scratch));
    if (!scratch) return -1;
    probability_job_t job={W,P,u,scratch};
    if (work_run(executor,W->n,64,validate_rows,&job)) goto cleanup;
    int64_t max_degree=0;
    for (int w=0; w<workers; ++w)
        if (scratch[w].max_degree>max_degree) max_degree=scratch[w].max_degree;
    P->beta=calloc((size_t)W->n,sizeof(double));
    P->conditional=malloc((size_t)W->nnz*sizeof(double));
    P->value=malloc((size_t)W->nnz*sizeof(double));
    if (!P->beta || !P->conditional || !P->value) goto cleanup;
    for (int w=0; w<workers; ++w) {
        scratch[w].log_ratio=malloc((size_t)max_degree*sizeof(double));
        if (!scratch[w].log_ratio) goto cleanup;
    }
    /* Barrier between conditional probabilities and symmetrization: the latter
       reads the reverse row, which may have been computed by another thread. */
    if (work_run(executor,W->n,32,conditional_rows,&job) ||
        work_run(executor,W->n,64,symmetric_rows,&job)) goto cleanup;
    for (int w=0; w<workers; ++w) {
        P->uniform_rows+=scratch[w].uniform; P->capped_rows+=scratch[w].capped;
        P->max_entropy_error=fmax(P->max_entropy_error,scratch[w].entropy_error);
    }
    result=0;
cleanup:
    for (int w=0; w<workers; ++w) free(scratch[w].log_ratio);
    free(scratch);
    if (result) probabilities_free(P);
    return result;
}

int probabilities_build(const graph_t *W, double u, probabilities_t *P) {
    return probabilities_build_work(W,u,P,NULL);
}
