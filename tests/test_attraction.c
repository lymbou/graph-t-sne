#include "attraction.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void close_to(double actual, double expected) {
    assert(fabs(actual - expected) < 1e-14);
}

int main(void) {
    /* Two points 5 units apart: P01=P10=1/2, denominator 1+25=26.
     * Checks sign, squared distance, both coordinates, and no extra factor 4. */
    int64_t col2[] = {0,1,2}, row2[] = {1,0};
    double weight2[] = {1,1}, p2[] = {0.5,0.5};
    graph_t W2 = {2,2,col2,row2,weight2,NULL};
    probabilities_t P2 = {0};
    P2.value = p2;
    double Y2[] = {0,0,3,4}, F2[4];
    assert(attraction_compute(&W2, &P2, Y2, F2) == 0);
    close_to(F2[0], -3.0/52); close_to(F2[1], -4.0/52);
    close_to(F2[2], 3.0/52); close_to(F2[3], 4.0/52);

    /* Three points with unequal edge probabilities and hand-computed sums. */
    int64_t col3[] = {0,2,4,6}, row3[] = {1,2,0,2,0,1};
    double weight3[] = {1,1,1,1,1,1}, p3[] = {0.1,0.2,0.1,0.2,0.2,0.2};
    graph_t W3 = {3,6,col3,row3,weight3,NULL};
    probabilities_t P3 = {0};
    P3.value = p3;
    double Y3[] = {0,0,2,0,0,1}, F3[6];
    assert(attraction_compute(&W3, &P3, Y3, F3) == 0);
    double expected[] = {-0.04,-0.1, 0.04+1.0/15,-1.0/30, -1.0/15,0.1+1.0/30};
    for (int k = 0; k < 6; ++k) close_to(F3[k], expected[k]);
    close_to(F3[0]+F3[2]+F3[4], 0);
    close_to(F3[1]+F3[3]+F3[5], 0);

    /* Translation must not change pairwise distances or attraction. */
    for (int i = 0; i < 3; ++i) { Y3[2*i] += 100; Y3[2*i+1] -= 50; }
    assert(attraction_compute(&W3, &P3, Y3, F3) == 0);
    for (int k = 0; k < 6; ++k) close_to(F3[k], expected[k]);

    /* Missing edges contribute nothing: a path with uneven degrees. */
    int64_t path_col[] = {0,1,3,4}, path_row[] = {1,0,2,1};
    double path_weight[] = {1,1,1,1}, path_p[] = {.25,.25,.25,.25};
    graph_t path = {3,4,path_col,path_row,path_weight,NULL};
    probabilities_t path_P = {0};
    path_P.value = path_p;
    double path_Y[] = {0,0,1,0,2,0};
    assert(attraction_compute(&path, &path_P, path_Y, F3) == 0);
    close_to(F3[0], -.125); close_to(F3[2], 0); close_to(F3[4], .125);
    for (int i = 0; i < 3; ++i) close_to(F3[2*i+1], 0);

    /* Coincident points have zero attraction and must not divide by zero. */
    for (int k = 0; k < 6; ++k) Y3[k] = 2.0;
    assert(attraction_compute(&W3, &P3, Y3, F3) == 0);
    for (int k = 0; k < 6; ++k) close_to(F3[k], 0.0);
    Y3[0] = NAN;
    assert(attraction_compute(&W3, &P3, Y3, F3) == -1);
    puts("PASS: analytic forces, unequal probabilities, translation, sparse path, coincident points, invalid coordinates");
    return 0;
}
