#include "probabilities.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static double entropy(const double *p, int64_t n) {
    double h = 0.0;
    for (int64_t k = 0; k < n; ++k)
        if (p[k] > 0.0) h -= p[k] * log(p[k]);
    return h;
}

static void check_invariants(const graph_t *W, const probabilities_t *P) {
    double total = 0.0;
    for (int64_t i = 0; i < W->n; ++i) {
        double row_total = 0.0;
        assert(isfinite(P->beta[i]) && P->beta[i] >= 0.0);
        for (int64_t k = W->colptr[i]; k < W->colptr[i + 1]; ++k) {
            int64_t reverse = graph_find_entry(W, W->row[k], i);
            assert(reverse >= 0);
            assert(isfinite(P->value[k]) && P->value[k] >= 0.0);
            assert(fabs(P->value[k] - P->value[reverse]) < 1e-15);
            row_total += P->conditional[k];
            total += P->value[k];
        }
        assert(fabs(row_total - 1.0) < 1e-12);
    }
    assert(fabs(total - 1.0) < 1e-12);
}

int main(void) {
    probabilities_t P;
    int64_t col[] = {0, 3, 6, 9, 12};
    int64_t row[] = {1,2,3, 0,2,3, 0,1,3, 0,1,2};
    double weight[] = {1,2,4, 1,3,6, 2,3,5, 4,6,5};
    graph_t W = {4,12,col,row,weight,NULL};

    /* Analytic case: beta=1 makes the first row proportional to 1,2,4. */
    const double expected[] = {1.0/7, 2.0/7, 4.0/7};
    double u = exp(entropy(expected, 3));
    assert(probabilities_build(&W, u, &P) == 0);
    assert(P.beta[0] == 1.0);
    for (int k = 0; k < 3; ++k) assert(fabs(P.conditional[k] - expected[k]) < 1e-14);
    check_invariants(&W, &P);
    probabilities_free(&P);

    /* Weighted rows must achieve the target entropy when it is attainable. */
    assert(probabilities_build(&W, 2.0, &P) == 0);
    assert(P.uniform_rows == 0 && P.capped_rows == 0);
    for (int i = 0; i < 4; ++i)
        assert(fabs(entropy(P.conditional + col[i], 3) - log(2.0)) < 1e-5);
    check_invariants(&W, &P);
    probabilities_free(&P);

    /* A requested neighborhood at least as large as the degree is uniform. */
    assert(probabilities_build(&W, 10.0, &P) == 0);
    assert(P.uniform_rows == 4);
    for (int i = 0; i < 4; ++i) assert(P.beta[i] == 0.0);
    for (int k = 0; k < 12; ++k) assert(fabs(P.value[k] - 1.0/12) < 1e-15);
    check_invariants(&W, &P);
    probabilities_free(&P);

    /* Equal weights stay uniform even when the requested u is smaller.
     * Unequal degrees also check the 2*n symmetrization denominator. */
    int64_t star_col[] = {0,3,4,5,6};
    int64_t star_row[] = {1,2,3,0,0,0};
    double star_weight[] = {1,1,1,1,1,1};
    graph_t star = {4,6,star_col,star_row,star_weight,NULL};
    assert(probabilities_build(&star, 1.0, &P) == 0);
    assert(P.uniform_rows == 4 && P.capped_rows == 0);
    for (int k = 0; k < 6; ++k) assert(fabs(P.value[k] - 1.0/6) < 1e-15);
    check_invariants(&star, &P);
    probabilities_free(&P);

    /* Two equal maximum weights impose a minimum perplexity of two.
     * The fixed iteration cap must terminate with finite, consistent values. */
    weight[0] = weight[3] = 4.0;
    assert(probabilities_build(&W, 1.0, &P) == 0);
    assert(P.capped_rows == 1);
    assert(fabs(P.conditional[0] - 0.5) < 1e-14);
    assert(fabs(P.conditional[2] - 0.5) < 1e-14);
    check_invariants(&W, &P);
    probabilities_free(&P);

    /* An asymmetric input must fail cleanly. */
    weight[0] = 7.0;
    assert(probabilities_build(&W, 2.0, &P) == -1);
    assert(!P.beta && !P.conditional && !P.value);
    puts("PASS: analytic probabilities, entropy search, uniform rows, unequal degrees, tied maxima, invalid input");
    return 0;
}
