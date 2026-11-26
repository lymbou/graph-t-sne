/* Learning step 2: sequential P followed by attraction at the supplied Y0. */
#include "attraction.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: %s data/<graph> [output-attraction.csv]\n", argv[0]);
        return 1;
    }
    graph_t W = {0};
    state_t S = {0};
    ref_t R = {0};
    probabilities_t P = {0};
    double *F = NULL;
    int result = 1;
    if (read_graph(argv[1], &W) || read_state(argv[1], &S) ||
        read_ref(argv[1], &R)) goto cleanup;
    if (W.n != S.n || W.n != R.n) {
        fprintf(stderr, "Graph, state and reference sizes differ.\n");
        goto cleanup;
    }
    if (probabilities_build(&W, S.u, &P)) {
        fprintf(stderr, "Cannot compute probabilities.\n");
        goto cleanup;
    }
    F = malloc((size_t)W.n * 2 * sizeof(double));
    if (!F || attraction_compute(&W, &P, S.Y0, F)) {
        fprintf(stderr, "Cannot compute attraction: allocation or numerical error.\n");
        goto cleanup;
    }

    double max_error = 0.0, ref_max = 0.0;
    long double sum_x = 0.0L, sum_y = 0.0L;
    for (int64_t i = 0; i < W.n; ++i) {
        sum_x += F[2*i];
        sum_y += F[2*i+1];
        for (int c = 0; c < 2; ++c) {
            int64_t k = 2*i+c;
            if (!isfinite(R.Fattr[k])) {
                fprintf(stderr, "Non-finite reference value.\n");
                goto cleanup;
            }
            max_error = fmax(max_error, fabs(F[k] - R.Fattr[k]));
            ref_max = fmax(ref_max, fabs(R.Fattr[k]));
        }
    }
    double normalized_error = ref_max > 0.0 ? max_error / ref_max : max_error;
    /* Weighted beta searches have a tolerance; uniform rows do not. */
    double tolerance = P.uniform_rows == W.n ? 1e-12 : 1e-4;
    int passed = normalized_error <= tolerance;
    printf("STEP 2: attraction (sequential)\n");
    printf("Nodes: %lld | connections: %lld\n", (long long)W.n, (long long)(W.nnz/2));
    printf("First attraction: (%.10g, %.10g)\n", F[0], F[1]);
    printf("Reference:        (%.10g, %.10g)\n", R.Fattr[0], R.Fattr[1]);
    printf("Attraction error: max absolute %.6g | normalized %.6g\n", max_error, normalized_error);
    printf("Allowed normalized error: %.6g\n", tolerance);
    printf("Total attraction: (%.3Lg, %.3Lg) (expected: approximately 0, 0)\n", sum_x, sum_y);
    printf("Reference attraction check: %s\n", passed ? "PASS" : "FAIL");
    result = passed ? 0 : 1;

    if (argc == 3 && result == 0) {
        FILE *f = fopen(argv[2], "w");
        if (!f) { perror(argv[2]); result = 1; goto cleanup; }
        int failed = fprintf(f, "node,beta,Fattr_x,Fattr_y\n") < 0;
        for (int64_t i = 0; i < W.n; ++i)
            if (fprintf(f, "%lld,%.17g,%.17g,%.17g\n", (long long)i,
                        P.beta[i], F[2*i], F[2*i+1]) < 0) failed = 1;
        if (fclose(f)) failed = 1;
        if (failed) { fprintf(stderr, "Could not save all attraction values.\n"); result = 1; }
        else printf("Saved beta and attraction: %s (node IDs start at 0)\n", argv[2]);
    }

cleanup:
    free(F);
    probabilities_free(&P);
    free_graph(&W);
    free(S.Y0);
    free(R.beta); free(R.Fattr); free(R.Frep);
    return result;
}
