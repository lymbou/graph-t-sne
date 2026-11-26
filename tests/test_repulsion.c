#include "repulsion.h"
#include "attraction.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#c); exit(1); } } while (0)
static int close_to(double a, double b, double tolerance) {
    return isfinite(a) && isfinite(b) && fabs(a-b)<=tolerance;
}

static void bh(const double *Y, int64_t n, int capacity, double theta,
               double *F, double *Z, walk_stats_t *stats) {
    quadtree_t T={0};
    double *row=malloc((size_t)n*sizeof(*row));
    CHECK(row);
    CHECK(quadtree_build(Y,n,capacity,&T)==0);
    CHECK(quadtree_centers(&T)==0);
    CHECK(T.cells[0].count==n);
    for (int64_t k=0; k<n; ++k) CHECK(T.rank[T.order[k]]==k);
    CHECK(repulsion_walk(&T,theta,F,row,stats)==0);
    CHECK(repulsion_normalize(n,F,row,Z)==0);
    quadtree_free(&T); free(row);
}

static void analytic_and_duplicates(void) {
    double Y[]={0,0,3,4}, F[4], Z;
    walk_stats_t stats;
    bh(Y,2,1,1e6,F,&Z,&stats);
    CHECK(close_to(Z,1.0/13,1e-16));
    CHECK(close_to(F[0],-3.0/52,1e-16)); CHECK(close_to(F[1],-4.0/52,1e-16));
    CHECK(close_to(F[2],3.0/52,1e-16)); CHECK(close_to(F[3],4.0/52,1e-16));
    CHECK(stats.direct_pairs==2 && stats.accepted_cells==0);
    double same[80], Fs[80];
    for (int k=0; k<80; ++k) same[k]=(k%2) ? -7 : 2;
    bh(same,40,1,0.5,Fs,&Z,&stats);
    CHECK(Z==40*39 && stats.direct_pairs==40*39);
    for (int k=0; k<80; ++k) CHECK(Fs[k]==0);
    puts("PASS: analytic two-point result; self exclusion; coincident points");
}

static void diagonal_rule(void) {
    /* Four corners occupy four distinct leaves of the lower-right cell.
       Seen from (-4,4), its full diagonal/distance is 7/11 = 0.63636...
       Thus theta=.5 MUST open it; using the side or half-side would accept it. */
    double Y[]={-4,4,0,-3,3,-3,0,0,3,0}, F[10], D[10], Z, Zd;
    walk_stats_t s;
    bh(Y,5,1,0.5,F,&Z,&s);
    CHECK(s.accepted_cells==0 && s.direct_pairs==20);
    CHECK(repulsion_direct(Y,5,D,&Zd)==0);
    CHECK(close_to(Z,Zd,1e-14));
    for (int k=0; k<10; ++k) CHECK(close_to(F[k],D[k],1e-14));
    bh(Y,5,1,0.7,F,&Z,&s);
    CHECK(s.accepted_cells==1 && s.direct_pairs==16);
    puts("PASS: full-diagonal opening criterion, with acceptance boundary");
}

static void exact_and_approximate(void) {
    enum { N=257 };
    double Y[2*N], F[2*N], D[2*N], translated[2*N], Z, Zd;
    for (int i=0; i<N; ++i) {
        /* Deterministic, nonuniform points, including duplicates and boundaries. */
        Y[2*i]=((i*37)%101-50)*0.5;
        Y[2*i+1]=((i*53)%97-48)*0.25;
    }
    Y[2]=Y[0]; Y[3]=Y[1];
    CHECK(repulsion_direct(Y,N,D,&Zd)==0);
    const int capacities[]={1,4,16,512};
    for (int c=0; c<4; ++c) {
        walk_stats_t s;
        bh(Y,N,capacities[c],0,F,&Z,&s);
        CHECK(s.accepted_cells==0 && s.direct_pairs==(uint64_t)N*(N-1));
        CHECK(fabs(Z-Zd)/Zd<1e-13);
        for (int k=0; k<2*N; ++k) CHECK(close_to(F[k],D[k],1e-14));
    }
    walk_stats_t s;
    bh(Y,N,4,0.5,F,&Z,&s);
    CHECK(s.accepted_cells>0 && s.direct_pairs<(uint64_t)N*(N-1));
    double worst=0, scale=0;
    for (int k=0; k<2*N; ++k) { worst=fmax(worst,fabs(F[k]-D[k])); scale=fmax(scale,fabs(D[k])); }
    CHECK(worst/scale<1e-2 && fabs(Z-Zd)/Zd<1e-2);
    /* Translation changes neither pair distances nor the quadtree partition. */
    for (int i=0; i<N; ++i) {
        translated[2*i]=Y[2*i]+128; translated[2*i+1]=Y[2*i+1]-64;
    }
    bh(translated,N,4,0.5,D,&Zd,&s);
    CHECK(fabs(Z-Zd)/Z<1e-13);
    for (int k=0; k<2*N; ++k) CHECK(close_to(F[k],D[k],1e-14));
    puts("PASS: theta=0 matches direct summation; approximation and translation");
}

static double objective(const double *Y, const graph_t *W, const probabilities_t *P) {
    double Z=0, C=0;
    for (int64_t i=0; i<W->n; ++i)
        for (int64_t j=0; j<W->n; ++j) if (i!=j) {
            double dx=Y[2*i]-Y[2*j], dy=Y[2*i+1]-Y[2*j+1];
            Z+=1/(1+dx*dx+dy*dy);
        }
    for (int64_t i=0; i<W->n; ++i)
        for (int64_t k=W->colptr[i]; k<W->colptr[i+1]; ++k) {
            int64_t j=W->row[k];
            double dx=Y[2*i]-Y[2*j], dy=Y[2*i+1]-Y[2*j+1];
            double q=1/(1+dx*dx+dy*dy)/Z;
            C+=P->value[k]*log(P->value[k]/q);
        }
    return C;
}

static void finite_difference_gradient(void) {
    int64_t col[]={0,2,4,6}, row[]={1,2,0,2,0,1};
    double p[]={.1,.15,.1,.25,.15,.25};
    graph_t W={.n=3,.nnz=6,.colptr=col,.row=row};
    probabilities_t P={.value=p};
    double Y[]={-1,.2,.3,1.7,2,-.4}, A[6], F[6], G[6], Z;
    CHECK(attraction_compute(&W,&P,Y,A)==0);
    bh(Y,3,1,0,F,&Z,NULL);
    CHECK(gradient_assemble(3,A,F,G)==0);
    for (int k=0; k<6; ++k) {
        double old=Y[k], h=1e-5;
        Y[k]=old+h; double plus=objective(Y,&W,&P);
        Y[k]=old-h; double minus=objective(Y,&W,&P);
        Y[k]=old;
        CHECK(close_to(G[k],(plus-minus)/(2*h),1e-9));
    }
    puts("PASS: full gradient matches independent finite differences of KL");
}

static void degenerate_and_invalid(void) {
    double Y[140], F[140], rows[70], Z;
    for (int i=0; i<70; ++i) { Y[2*i]=ldexp(1.0,-i*10); Y[2*i+1]=0; }
    quadtree_t T={0};
    CHECK(quadtree_build(Y,70,1,&T)==0);
    CHECK(T.max_depth<=64);
    CHECK(repulsion_walk(&T,0.5,F,rows,NULL)!=0); /* Centers not yet computed. */
    CHECK(quadtree_centers(&T)==0);
    CHECK(repulsion_walk(&T,0.5,F,rows,NULL)==0);
    CHECK(repulsion_normalize(70,F,rows,&Z)==0);
    CHECK(repulsion_walk(&T,-1,F,rows,NULL)!=0);
    CHECK(repulsion_walk(&T,NAN,F,rows,NULL)!=0);
    quadtree_free(&T);
    Y[0]=NAN; CHECK(quadtree_build(Y,70,1,&T)!=0);
    Y[0]=0; CHECK(quadtree_build(Y,70,0,&T)!=0);
    CHECK(repulsion_direct(Y,1,F,&Z)!=0);
    puts("PASS: nearly coincident/collinear points, depth cap and invalid inputs");
}

int main(void) {
    analytic_and_duplicates(); diagonal_rule(); exact_and_approximate();
    finite_difference_gradient(); degenerate_and_invalid();
    puts("All quadtree, repulsion and gradient tests passed.");
    return 0;
}
