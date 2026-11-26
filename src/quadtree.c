#include "quadtree.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* A depth cap also protects against points closer than floating-point precision. */
enum { MAX_DEPTH = QUAD_MAX_DEPTH };

static int64_t new_cell(quadtree_t *T, int64_t begin, int64_t count,
                        double cx, double cy, double half, int depth) {
    if (T->used == T->allocated) {
        if ((uint64_t)T->allocated > SIZE_MAX / (2 * sizeof(quadcell_t))) return -1;
        int64_t capacity = T->allocated ? 2 * T->allocated : 64;
        quadcell_t *cells = realloc(T->cells, (size_t)capacity * sizeof(*cells));
        if (!cells) return -1;
        T->cells = cells;
        T->allocated = capacity;
    }
    int64_t id = T->used++;
    T->cells[id] = (quadcell_t){.cx=cx, .cy=cy, .half=half,
        .begin=begin, .count=count, .child={-1,-1,-1,-1}, .depth=depth, .leaf=1};
    if (depth > T->max_depth) T->max_depth = depth;
    return id;
}

static int quadrant(const double *Y, int64_t i, double cx, double cy) {
    return (Y[2*i] >= cx) + 2 * (Y[2*i+1] >= cy);
}

static int split(quadtree_t *T, int64_t id, int64_t *scratch) {
    /* Copy by value: recursion may realloc T->cells and invalidate pointers. */
    quadcell_t cell = T->cells[id];
    double h = cell.half / 2;
    int stop = cell.count <= T->leaf_capacity || cell.depth == MAX_DEPTH ||
               h == 0 || cell.cx + h == cell.cx || cell.cy + h == cell.cy;
    int64_t sizes[4] = {0}, starts[4], next[4];
    int64_t first = T->order[cell.begin];
    int identical = 1;
    if (!stop) {
        for (int64_t k = cell.begin; k < cell.begin + cell.count; ++k) {
            int64_t i = T->order[k];
            ++sizes[quadrant(T->Y, i, cell.cx, cell.cy)];
            if (T->Y[2*i] != T->Y[2*first] || T->Y[2*i+1] != T->Y[2*first+1])
                identical = 0;
        }
        stop = identical;
    }
    if (stop) {
        ++T->leaves;
        if (cell.count > T->leaf_capacity) ++T->oversized_leaves;
        return 0;
    }
    starts[0] = cell.begin;
    for (int q = 1; q < 4; ++q) starts[q] = starts[q-1] + sizes[q-1];
    memcpy(next, starts, sizeof next);
    for (int64_t k = cell.begin; k < cell.begin + cell.count; ++k) {
        int64_t i = T->order[k];
        scratch[next[quadrant(T->Y, i, cell.cx, cell.cy)]++] = i;
    }
    memcpy(T->order + cell.begin, scratch + cell.begin,
           (size_t)cell.count * sizeof(*scratch));
    T->cells[id].leaf = 0;
    for (int q = 0; q < 4; ++q) {
        if (!sizes[q]) continue;
        double cx = cell.cx + ((q & 1) ? h : -h);
        double cy = cell.cy + ((q & 2) ? h : -h);
        int64_t child = new_cell(T, starts[q], sizes[q], cx, cy, h, cell.depth+1);
        if (child < 0) return -1;
        T->cells[id].child[q] = child;
        if (split(T, child, scratch)) return -1;
    }
    return 0;
}

int quadtree_build(const double *Y, int64_t n, int leaf_capacity, quadtree_t *T) {
    if (!T || !Y || n < 1 || leaf_capacity < 1 ||
        (uint64_t)n > SIZE_MAX / (2 * sizeof(double)) ||
        (uint64_t)n > SIZE_MAX / sizeof(int64_t)) return -1;
    *T = (quadtree_t){.Y=Y, .n=n, .leaf_capacity=leaf_capacity};
    double xmin=Y[0], xmax=Y[0], ymin=Y[1], ymax=Y[1];
    for (int64_t i=0; i<n; ++i) {
        if (!isfinite(Y[2*i]) || !isfinite(Y[2*i+1])) goto fail;
        xmin=fmin(xmin,Y[2*i]); xmax=fmax(xmax,Y[2*i]);
        ymin=fmin(ymin,Y[2*i+1]); ymax=fmax(ymax,Y[2*i+1]);
    }
    double cx=xmin/2+xmax/2, cy=ymin/2+ymax/2;
    double half=fmax(fmax(xmax-cx,cx-xmin),fmax(ymax-cy,cy-ymin));
    if (!isfinite(2 * sqrt(2.0) * half)) goto fail;
    T->order=malloc((size_t)n*sizeof(*T->order));
    T->rank=malloc((size_t)n*sizeof(*T->rank));
    int64_t *scratch=malloc((size_t)n*sizeof(*scratch));
    if (!T->order || !T->rank || !scratch) { free(scratch); goto fail; }
    for (int64_t i=0; i<n; ++i) T->order[i]=i;
    int64_t root=new_cell(T,0,n,cx,cy,half,0);
    int failed=root < 0 || split(T,root,scratch);
    free(scratch);
    if (failed) goto fail;
    for (int64_t k=0; k<n; ++k) T->rank[T->order[k]]=k;
    return 0;
fail:
    quadtree_free(T);
    return -1;
}

int quadtree_centers(quadtree_t *T) {
    if (!T || !T->cells || !T->Y || T->used < 1) return -1;
    T->centers_ready=0;
    /* Reverse storage order guarantees that all children have been computed. */
    for (int64_t id=T->used; id-- > 0;) {
        quadcell_t *c=&T->cells[id];
        long double sx=0, sy=0;
        if (c->leaf) {
            for (int64_t k=c->begin; k<c->begin+c->count; ++k) {
                int64_t i=T->order[k];
                sx+=T->Y[2*i]; sy+=T->Y[2*i+1];
            }
        } else {
            for (int q=0; q<4; ++q) if (c->child[q]>=0) {
                const quadcell_t *child=&T->cells[c->child[q]];
                sx+=(long double)child->count*child->mean_x;
                sy+=(long double)child->count*child->mean_y;
            }
        }
        c->mean_x=(double)(sx/c->count); c->mean_y=(double)(sy/c->count);
        if (!isfinite(c->mean_x) || !isfinite(c->mean_y)) return -1;
    }
    T->centers_ready=1;
    return 0;
}

void quadtree_free(quadtree_t *T) {
    if (!T) return;
    free(T->cells); free(T->order); free(T->rank);
    *T=(quadtree_t){0};
}
