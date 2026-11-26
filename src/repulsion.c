#include "repulsion.h"
#include <math.h>
#include <stdlib.h>

typedef struct { double x, y, z; walk_stats_t stats; } accumulator_t;

static void visit(const quadtree_t *T, int64_t id, int64_t i,
                  double theta, accumulator_t *a) {
    const quadcell_t *c=&T->cells[id];
    ++a->stats.visited_cells;
    if (c->leaf) {
        for (int64_t k=c->begin; k<c->begin+c->count; ++k) {
            int64_t j=T->order[k];
            if (j==i) continue;  /* Other points with identical coordinates DO count. */
            double dx=T->Y[2*i]-T->Y[2*j], dy=T->Y[2*i+1]-T->Y[2*j+1];
            double t=1/(1+dx*dx+dy*dy);
            a->x+=t*t*dx; a->y+=t*t*dy; a->z+=t;
            ++a->stats.direct_pairs;
        }
        return;
    }
    double dx=T->Y[2*i]-c->mean_x, dy=T->Y[2*i+1]-c->mean_y;
    double d2=dx*dx+dy*dy;
    int contains_i=T->rank[i]>=c->begin && T->rank[i]<c->begin+c->count;
    /* Full square diagonal = 2*sqrt(2)*half, not side or half-side.
       Never approximate a cell containing i: that would include self-interaction. */
    double diagonal=2*sqrt(2.0)*c->half;
    if (!contains_i && theta>0 && diagonal < theta*sqrt(d2)) {
        double t=1/(1+d2);
        a->x+=c->count*t*t*dx; a->y+=c->count*t*t*dy; a->z+=c->count*t;
        ++a->stats.accepted_cells;
    } else {
        for (int q=0; q<4; ++q)
            if (c->child[q]>=0) visit(T,c->child[q],i,theta,a);
    }
}

typedef struct {
    const quadtree_t *T; double theta; double *R, *row_Z; walk_stats_t *partial;
} walk_job_t;

static int walk_rows(void *arg, int worker, int64_t begin, int64_t end) {
    walk_job_t *job=arg;
    const quadtree_t *T=job->T;
    walk_stats_t total=job->partial[worker];
    for (int64_t i=begin; i<end; ++i) {
        accumulator_t a={0};
        visit(T,0,i,job->theta,&a);
        if (!isfinite(a.x) || !isfinite(a.y) || !isfinite(a.z)) return -1;
        job->R[2*i]=a.x; job->R[2*i+1]=a.y; job->row_Z[i]=a.z;
        total.visited_cells+=a.stats.visited_cells;
        total.accepted_cells+=a.stats.accepted_cells;
        total.direct_pairs+=a.stats.direct_pairs;
    }
    job->partial[worker]=total;
    return 0;
}

int repulsion_walk_work(const quadtree_t *T, double theta, double *R,
                        double *row_Z, walk_stats_t *stats, const executor_t *executor) {
    if (!T || !T->centers_ready || T->n<2 || !R || !row_Z ||
        R==T->Y || row_Z==T->Y || R==row_Z || !isfinite(theta) || theta<0 ||
        work_workers(executor)<1) return -1;
    int workers=work_workers(executor);
    walk_stats_t *partial=calloc((size_t)workers,sizeof(*partial)), total={0};
    if (!partial) return -1;
    walk_job_t job={T,theta,R,row_Z,partial};
    int result=work_run(executor,T->n,32,walk_rows,&job);
    for (int w=0; w<workers; ++w) {
        total.visited_cells+=partial[w].visited_cells;
        total.accepted_cells+=partial[w].accepted_cells;
        total.direct_pairs+=partial[w].direct_pairs;
    }
    if (stats) *stats=total;
    free(partial);
    return result;
}

int repulsion_walk(const quadtree_t *T, double theta, double *R,
                   double *row_Z, walk_stats_t *stats) {
    return repulsion_walk_work(T,theta,R,row_Z,stats,NULL);
}

int repulsion_normalize(int64_t n, double *R, const double *row_Z, double *Z) {
    if (n<2 || !R || !row_Z || !Z) return -1;
    long double total=0;
    for (int64_t i=0; i<n; ++i) {
        if (!isfinite(row_Z[i]) || row_Z[i]<0) return -1;
        total+=row_Z[i];
    }
    *Z=(double)total;
    if (!isfinite(*Z) || *Z<=0) return -1;
    for (int64_t k=0; k<2*n; ++k) {
        R[k]/=*Z;
        if (!isfinite(R[k])) return -1;
    }
    return 0;
}

typedef struct { const double *Y; int64_t n; double *Frep, *row_Z; } direct_job_t;
static int direct_rows(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    direct_job_t *job=arg;
    const double *Y=job->Y;
    for (int64_t i=begin; i<end; ++i) {
        if (!isfinite(Y[2*i]) || !isfinite(Y[2*i+1])) return -1;
        double rx=0, ry=0, z=0;
        for (int64_t j=0; j<job->n; ++j) if (j!=i) {
            double dx=Y[2*i]-Y[2*j], dy=Y[2*i+1]-Y[2*j+1];
            double t=1/(1+dx*dx+dy*dy);
            rx+=t*t*dx; ry+=t*t*dy; z+=t;
        }
        job->Frep[2*i]=rx; job->Frep[2*i+1]=ry; job->row_Z[i]=z;
    }
    return 0;
}

int repulsion_direct_work(const double *Y, int64_t n, double *Frep, double *Z,
                          const executor_t *executor) {
    if (!Y || !Frep || !Z || n<2 || Y==Frep ||
        (uint64_t)n>SIZE_MAX/(2*sizeof(double))) return -1;
    double *row_Z=calloc((size_t)n,sizeof(*row_Z));
    if (!row_Z) return -1;
    direct_job_t job={Y,n,Frep,row_Z};
    int result=work_run(executor,n,8,direct_rows,&job);
    if (!result) result=repulsion_normalize_work(n,Frep,row_Z,Z,executor);
    free(row_Z);
    return result;
}

int repulsion_direct(const double *Y, int64_t n, double *Frep, double *Z) {
    return repulsion_direct_work(Y,n,Frep,Z,NULL);
}

typedef struct {
    int64_t n; double *R; const double *row_Z; long double *sums; double Z;
} normalize_job_t;
enum { SUM_BLOCK = 2048 };
static int sum_blocks(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    normalize_job_t *job=arg;
    for (int64_t block=begin; block<end; ++block) {
        int64_t first=block*SUM_BLOCK, limit=first+SUM_BLOCK;
        if (limit>job->n) limit=job->n;
        long double total=0;
        for (int64_t i=first; i<limit; ++i) {
            if (!isfinite(job->row_Z[i]) || job->row_Z[i]<0) return -1;
            total+=job->row_Z[i];
        }
        job->sums[block]=total;
    }
    return 0;
}
static int divide_rows(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    normalize_job_t *job=arg;
    for (int64_t k=2*begin; k<2*end; ++k) {
        job->R[k]/=job->Z;
        if (!isfinite(job->R[k])) return -1;
    }
    return 0;
}

int repulsion_normalize_work(int64_t n, double *R, const double *row_Z, double *Z,
                             const executor_t *executor) {
    if (!executor) return repulsion_normalize(n,R,row_Z,Z);
    if (n<2 || !R || !row_Z || !Z) return -1;
    int64_t blocks=1+(n-1)/SUM_BLOCK;
    long double *sums=malloc((size_t)blocks*sizeof(*sums));
    if (!sums) return -1;
    normalize_job_t job={n,R,row_Z,sums,0};
    int result=work_run(executor,blocks,1,sum_blocks,&job);
    if (!result) {
        long double total=0;
        /* Fixed block boundaries and merge order, independent of thread count. */
        for (int64_t b=0; b<blocks; ++b) total+=sums[b];
        *Z=job.Z=(double)total;
        if (!isfinite(*Z) || *Z<=0) result=-1;
        else result=work_run(executor,n,1024,divide_rows,&job);
    }
    free(sums);
    return result;
}

typedef struct { const double *A,*F; double *G; } gradient_job_t;
static int gradient_rows(void *arg, int worker, int64_t begin, int64_t end) {
    (void)worker;
    gradient_job_t *job=arg;
    for (int64_t k=2*begin; k<2*end; ++k) {
        job->G[k]=4*(job->A[k]-job->F[k]);
        if (!isfinite(job->G[k])) return -1;
    }
    return 0;
}

int gradient_assemble_work(int64_t n, const double *Fattr, const double *Frep,
                           double *G, const executor_t *executor) {
    if (n<1 || !Fattr || !Frep || !G) return -1;
    gradient_job_t job={Fattr,Frep,G};
    return work_run(executor,n,1024,gradient_rows,&job);
}

int gradient_assemble(int64_t n, const double *Fattr, const double *Frep, double *G) {
    return gradient_assemble_work(n,Fattr,Frep,G,NULL);
}
