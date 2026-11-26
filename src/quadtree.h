#ifndef HW1_QUADTREE_H
#define HW1_QUADTREE_H
#include <stdint.h>

typedef struct {
    double cx, cy, half;       /* Geometric square, not its center of mass. */
    double mean_x, mean_y;     /* Computed in a separate bottom-up phase. */
    int64_t begin, count;      /* Contiguous range in tree.order. */
    int64_t child[4];          /* -1 means an empty quadrant. */
    int depth, leaf;
} quadcell_t;

typedef struct {
    const double *Y;           /* Borrowed coordinates; must remain unchanged. */
    int64_t n, used, allocated;
    int64_t *order, *rank;     /* rank[point] is its position in order. */
    quadcell_t *cells;         /* Root is cell 0; children follow parents. */
    int leaf_capacity, max_depth, centers_ready;
    int64_t leaves, oversized_leaves;
} quadtree_t;

/* Initialize T to {0}; free it before rebuilding. Return 0 on success. */
int quadtree_build(const double *Y, int64_t n, int leaf_capacity, quadtree_t *T);
int quadtree_centers(quadtree_t *T);
void quadtree_free(quadtree_t *T);
#endif
