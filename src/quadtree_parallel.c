/* Adaptive tree, built one level at a time. Different cells own disjoint point
 * ranges. Only the coordinator grows the cell array, between parallel jobs. */
#include "quadtree.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { double xmin,xmax,ymin,ymax; } bounds_t;
typedef struct { int64_t sizes[4], children; int split; } split_plan_t;
typedef struct {
    quadtree_t *T; bounds_t *bounds; int64_t *scratch;
    int64_t level; split_plan_t *plans;
} tree_job_t;

static int bounds_rows(void *arg, int worker, int64_t begin, int64_t end) {
    tree_job_t *job=arg; quadtree_t *T=job->T;
    bounds_t *b=&job->bounds[worker];
    for (int64_t i=begin; i<end; ++i) {
        double x=T->Y[2*i], y=T->Y[2*i+1];
        if (!isfinite(x) || !isfinite(y)) return -1;
        b->xmin=fmin(b->xmin,x); b->xmax=fmax(b->xmax,x);
        b->ymin=fmin(b->ymin,y); b->ymax=fmax(b->ymax,y);
        T->order[i]=i;
    }
    return 0;
}

static int quadrant(const double *Y, int64_t i, const quadcell_t *c) {
    return (Y[2*i]>=c->cx) + 2*(Y[2*i+1]>=c->cy);
}

static int partition_cells(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    tree_job_t *job=arg; quadtree_t *T=job->T;
    for (int64_t j=begin; j<end; ++j) {
        const quadcell_t *c=&T->cells[job->level+j];
        split_plan_t *p=&job->plans[j];
        double h=c->half/2;
        if (c->count<=T->leaf_capacity || c->depth==QUAD_MAX_DEPTH ||
            h==0 || c->cx+h==c->cx || c->cy+h==c->cy) continue;
        int identical=1;
        int64_t first=T->order[c->begin];
        for (int64_t k=c->begin; k<c->begin+c->count; ++k) {
            int64_t i=T->order[k];
            ++p->sizes[quadrant(T->Y,i,c)];
            if (T->Y[2*i]!=T->Y[2*first] || T->Y[2*i+1]!=T->Y[2*first+1]) identical=0;
        }
        if (identical) continue;
        p->split=1;
        int64_t next[4]={c->begin,0,0,0};
        for (int q=1; q<4; ++q) next[q]=next[q-1]+p->sizes[q-1];
        for (int64_t k=c->begin; k<c->begin+c->count; ++k) {
            int64_t i=T->order[k];
            job->scratch[next[quadrant(T->Y,i,c)]++]=i;
        }
        memcpy(T->order+c->begin,job->scratch+c->begin,(size_t)c->count*sizeof(*T->order));
    }
    return 0;
}

static int install_children(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    tree_job_t *job=arg; quadtree_t *T=job->T;
    for (int64_t j=begin; j<end; ++j) {
        split_plan_t *p=&job->plans[j];
        if (!p->split) continue;
        quadcell_t *c=&T->cells[job->level+j];
        c->leaf=0;
        int64_t id=p->children, offset=c->begin;
        double h=c->half/2;
        for (int q=0; q<4; ++q) if (p->sizes[q]) {
            c->child[q]=id;
            T->cells[id++]=(quadcell_t){.cx=c->cx+((q&1)?h:-h),
                .cy=c->cy+((q&2)?h:-h),.half=h,.begin=offset,.count=p->sizes[q],
                .child={-1,-1,-1,-1},.depth=c->depth+1,.leaf=1};
            offset+=p->sizes[q];
        }
    }
    return 0;
}

static int inverse_order(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    quadtree_t *T=arg;
    for (int64_t k=begin; k<end; ++k) T->rank[T->order[k]]=k;
    return 0;
}

static int reserve(quadtree_t *T, int64_t required) {
    if (required<=T->allocated) return 0;
    if ((uint64_t)required>SIZE_MAX/(2*sizeof(*T->cells))) return -1;
    int64_t capacity=2*required;
    quadcell_t *cells=realloc(T->cells,(size_t)capacity*sizeof(*cells));
    if (!cells) return -1;
    T->cells=cells; T->allocated=capacity;
    return 0;
}

int quadtree_build_work(const double *Y, int64_t n, int capacity, quadtree_t *T,
                        const executor_t *executor) {
    if (!executor) return quadtree_build(Y,n,capacity,T);
    if (!T || !Y || n<1 || capacity<1 || work_workers(executor)<1 ||
        (uint64_t)n>SIZE_MAX/(2*sizeof(double)) ||
        (uint64_t)n>SIZE_MAX/sizeof(int64_t)) return -1;
    *T=(quadtree_t){.Y=Y,.n=n,.leaf_capacity=capacity,.level_ordered=1};
    int workers=work_workers(executor), result=-1;
    bounds_t *bounds=malloc((size_t)workers*sizeof(*bounds));
    int64_t *scratch=malloc((size_t)n*sizeof(*scratch));
    split_plan_t *plans=NULL;
    T->order=malloc((size_t)n*sizeof(*T->order));
    T->rank=malloc((size_t)n*sizeof(*T->rank));
    if (!bounds || !scratch || !T->order || !T->rank) goto cleanup;
    for (int w=0; w<workers; ++w) bounds[w]=(bounds_t){INFINITY,-INFINITY,INFINITY,-INFINITY};
    tree_job_t job={.T=T,.bounds=bounds,.scratch=scratch};
    if (work_run(executor,n,1024,bounds_rows,&job)) goto cleanup;
    bounds_t b=bounds[0];
    for (int w=1; w<workers; ++w) {
        b.xmin=fmin(b.xmin,bounds[w].xmin); b.xmax=fmax(b.xmax,bounds[w].xmax);
        b.ymin=fmin(b.ymin,bounds[w].ymin); b.ymax=fmax(b.ymax,bounds[w].ymax);
    }
    double cx=b.xmin/2+b.xmax/2, cy=b.ymin/2+b.ymax/2;
    double half=fmax(fmax(b.xmax-cx,cx-b.xmin),fmax(b.ymax-cy,cy-b.ymin));
    if (!isfinite(2*sqrt(2.0)*half) || reserve(T,1)) goto cleanup;
    T->cells[0]=(quadcell_t){.cx=cx,.cy=cy,.half=half,.begin=0,.count=n,
                            .child={-1,-1,-1,-1},.depth=0,.leaf=1};
    T->used=1;
    int64_t begin=0, end=1;
    for (int depth=0; depth<=QUAD_MAX_DEPTH; ++depth) {
        T->level_begin[depth]=begin; T->level_begin[depth+1]=end;
        T->max_depth=depth;
        int64_t count=end-begin;
        plans=calloc((size_t)count,sizeof(*plans));
        if (!plans) goto cleanup;
        job.level=begin; job.plans=plans;
        if (work_run(executor,count,1,partition_cells,&job)) goto cleanup;
        /* Short serial prefix pass assigns disjoint destinations to children.
           No thread is allowed to realloc the cell array during a job. */
        int64_t required=end;
        for (int64_t j=0; j<count; ++j) {
            if (plans[j].split) {
                plans[j].children=required;
                for (int q=0; q<4; ++q) if (plans[j].sizes[q]) ++required;
            } else {
                ++T->leaves;
                if (T->cells[begin+j].count>capacity) ++T->oversized_leaves;
            }
        }
        if (reserve(T,required)) goto cleanup;
        T->used=required;
        if (work_run(executor,count,32,install_children,&job)) goto cleanup;
        free(plans); plans=NULL;
        if (required==end) break;
        begin=end; end=required;
    }
    if (work_run(executor,n,1024,inverse_order,T)) goto cleanup;
    result=0;
cleanup:
    free(bounds); free(scratch); free(plans);
    if (result) quadtree_free(T);
    return result;
}

static int center_cells(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    tree_job_t *job=arg; quadtree_t *T=job->T;
    for (int64_t j=begin; j<end; ++j) {
        quadcell_t *c=&T->cells[job->level+j];
        long double sx=0, sy=0;
        if (c->leaf) {
            for (int64_t k=c->begin; k<c->begin+c->count; ++k) {
                int64_t i=T->order[k]; sx+=T->Y[2*i]; sy+=T->Y[2*i+1];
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
    return 0;
}

int quadtree_centers_work(quadtree_t *T, const executor_t *executor) {
    if (!executor) return quadtree_centers(T);
    if (!T || !T->cells || !T->Y || T->used<1 || !T->level_ordered) return -1;
    T->centers_ready=0;
    tree_job_t job={.T=T};
    /* Children must finish before parents: one barrier per depth. */
    for (int depth=T->max_depth; depth>=0; --depth) {
        job.level=T->level_begin[depth];
        if (work_run(executor,T->level_begin[depth+1]-job.level,32,center_cells,&job)) return -1;
    }
    T->centers_ready=1;
    return 0;
}
