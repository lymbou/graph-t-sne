/* Learning step 1: compute P sequentially and compare beta with the reference.
 * No attraction, repulsion, or t-SNE optimization is performed here. */
#include "probabilities.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: %s data/<graph> [output-beta.csv]\n", argv[0]);
        return 1;
    }
    graph_t W = {0};
    state_t S = {0};
    ref_t R = {0};
    probabilities_t P = {0};
    int result = 1;
    if (read_graph(argv[1], &W) || read_state(argv[1], &S) ||
        read_ref(argv[1], &R)) goto cleanup;
    if (W.n != S.n || W.n != R.n) {
        fprintf(stderr, "Graph, state and reference sizes differ.\n");
        goto cleanup;
    }
    if (probabilities_build(&W, S.u, &P)) {
        fprintf(stderr, "Cannot build P: invalid graph or allocation failure.\n");
        goto cleanup;
    }

    long double total = 0.0L;
    double symmetry_error = 0.0, row_error = 0.0;
    double beta_error = 0.0, beta_ref_max = 0.0;
    int valid = 1;
    for (int64_t i = 0; i < W.n; ++i) {
        double row_total = 0.0;
        if (!isfinite(P.beta[i]) || P.beta[i] < 0.0 || !isfinite(R.beta[i])) valid = 0;
        beta_error = fmax(beta_error, fabs(P.beta[i] - R.beta[i]));
        beta_ref_max = fmax(beta_ref_max, fabs(R.beta[i]));
        for (int64_t k = W.colptr[i]; k < W.colptr[i + 1]; ++k) {
            int64_t reverse = graph_find_entry(&W, W.row[k], i);
            if (!isfinite(P.value[k]) || P.value[k] < 0.0 ||
                !isfinite(P.conditional[k]) || P.conditional[k] < 0.0) valid = 0;
            total += P.value[k];
            row_total += P.conditional[k];
            symmetry_error = fmax(symmetry_error, fabs(P.value[k] - P.value[reverse]));
        }
        row_error = fmax(row_error, fabs(row_total - 1.0));
    }
    valid = valid && fabsl(total - 1.0L) < 1e-12 && row_error < 1e-12 && symmetry_error < 1e-15;
    /* Report both absolute and normalized errors. The weighted reference is
     * only accurate to the entropy search tolerance, not exact beta values. */
    double normalized_error = beta_ref_max > 0.0 ? beta_error / beta_ref_max : beta_error;
    int reference_ok = normalized_error <= 1e-4;

    printf("STEP 1: connection weights -> probabilities (sequential)\n");
    printf("Nodes: %lld | connections: %lld | u: %g\n",
           (long long)W.n, (long long)(W.nnz / 2), S.u);
    printf("Uniform rows: %lld | capped searches: %lld\n",
           (long long)P.uniform_rows, (long long)P.capped_rows);
    printf("P total: %.12Lf (expected: 1)\n", total);
    printf("Symmetry error: %.3g | conditional row-sum error: %.3g\n", symmetry_error, row_error);
    printf("First beta: %.10g | reference: %.10g\n", P.beta[0], R.beta[0]);
    printf("Beta error: max absolute %.6g | normalized %.6g\n", beta_error, normalized_error);
    printf("Max entropy error (non-uniform rows): %.6g\n", P.max_entropy_error);
    printf("Probability checks: %s\n", valid ? "PASS" : "FAIL");
    printf("Reference beta check: %s\n", reference_ok ? "PASS" : "FAIL");

    result = valid && reference_ok ? 0 : 1;
    if (argc == 3 && result == 0) {
        FILE *f = fopen(argv[2], "w");
        if (!f) { perror(argv[2]); result = 1; goto cleanup; }
        int failed = fprintf(f, "node,beta\n") < 0;
        for (int64_t i = 0; i < W.n; ++i)
            if (fprintf(f, "%lld,%.17g\n", (long long)i, P.beta[i]) < 0) failed = 1;
        if (fclose(f)) failed = 1;
        if (failed) { fprintf(stderr, "Could not save all beta values.\n"); result = 1; }
        else printf("Saved beta values: %s (node IDs start at 0)\n", argv[2]);
    }

cleanup:
    probabilities_free(&P);
    free_graph(&W);
    free(S.Y0);
    free(R.beta); free(R.Fattr); free(R.Frep);
    return result;
}
