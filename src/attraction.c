#include "attraction.h"
#include <math.h>
#include <stddef.h>

typedef struct { const graph_t *W; const probabilities_t *P; const double *Y; double *F; } attraction_job_t;

static int attraction_rows(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    attraction_job_t *job=arg;
    const graph_t *W=job->W;
    const probabilities_t *P=job->P;
    const double *Y=job->Y;
    double *F=job->F;

    /* Our sparse x dense kernel: sum A_ij * (y_i - y_j) for each row.
     * A_ij = P_ij / (1 + distance^2) is computed on the fly. We never
     * allocate A or an n*n dense matrix. CSC columns also serve as rows
     * because W and P are symmetric. Work is proportional to W->nnz. */
    for (int64_t i = begin; i < end; ++i) {
        if (!isfinite(Y[2*i]) || !isfinite(Y[2*i+1])) return -1;
        double fx = 0.0, fy = 0.0;
        for (int64_t k = W->colptr[i]; k < W->colptr[i+1]; ++k) {
            int64_t j = W->row[k];
            double dx = Y[2*i] - Y[2*j];
            double dy = Y[2*i+1] - Y[2*j+1];
            double denominator = 1.0 + dx*dx + dy*dy;
            if (!isfinite(denominator)) return -1;
            double a = P->value[k] / denominator;
            fx += a * dx;
            fy += a * dy;
        }
        if (!isfinite(fx) || !isfinite(fy)) return -1;
        F[2*i] = fx;
        F[2*i+1] = fy;
    }
    return 0;
}

int attraction_compute_work(const graph_t *W, const probabilities_t *P,
                            const double *Y, double *F, const executor_t *executor) {
    if (!W || !P || !Y || !F || Y==F || W->n<=0 ||
        !W->colptr || !W->row || !P->value) return -1;
    attraction_job_t job={W,P,Y,F};
    return work_run(executor,W->n,64,attraction_rows,&job);
}

int attraction_compute(const graph_t *W, const probabilities_t *P,
                       const double *Y, double *F) {
    return attraction_compute_work(W,P,Y,F,NULL);
}
