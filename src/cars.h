/* Finding cars: if the same wheel is drawn 4 times in a rectangle, that's a car. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
typedef struct { unsigned long long key; float p[3]; } Rec;
typedef struct { float c[3], n[3], vel[3], radius; } Car;
#define MAX_REC 6000
#define MAX_CAR 96
static float dist3(const float *a, const float *b)
{ float x=a[0]-b[0], y=a[1]-b[1], z=a[2]-b[2]; return sqrtf(x*x+y*y+z*z); }
static int rec_cmp(const void *a, const void *b)
{ unsigned long long x=((const Rec*)a)->key, y=((const Rec*)b)->key; return x<y?-1:x>y; }

/* do these 4 points look like wheels of one car? */
static int rectangle(const float *q[4], Car *out)
{
    static const int pair[3][4] = {{0,1,2,3},{0,2,1,3},{0,3,1,2}};
    int t, k;
    for (t = 0; t < 3; t++) {
        const float *a=q[pair[t][0]], *b=q[pair[t][1]], *c=q[pair[t][2]], *d=q[pair[t][3]];
        float m1[3], m2[3], e[3], f[3], n[3], l, s1, s2, d1 = dist3(a,b), d2 = dist3(c,d);
        for (k = 0; k < 3; k++) { m1[k]=(a[k]+b[k])*.5f; m2[k]=(c[k]+d[k])*.5f; }
        if (dist3(m1,m2) > .15f || fabsf(d1-d2) > .2f) continue;   /* diagonals */
        s1 = dist3(a,c); s2 = dist3(a,d);
        if (s1 > s2) { float tmp=s1; s1=s2; s2=tmp; }
        if (s1 < .9f || s1 > 3.2f || s2 < 1.6f || s2 > 7.f) continue;  /* track, wheelbase */
        for (k = 0; k < 3; k++) { e[k]=b[k]-a[k]; f[k]=d[k]-c[k]; }
        n[0]=e[1]*f[2]-e[2]*f[1]; n[1]=e[2]*f[0]-e[0]*f[2]; n[2]=e[0]*f[1]-e[1]*f[0];
        l = sqrtf(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
        if (l < 1e-3f) continue;
        if (n[2] < 0) l = -l;
        for (k = 0; k < 3; k++) { out->n[k]=n[k]/l; out->c[k]=m1[k]; out->vel[k]=0; }
        if (out->n[2] < .5f) continue;
        out->radius = d1 * .5f + 1.1f;
        return 1;
    }
    return 0;
}

static int find_cars(Rec *r, int n, Car *cars)
{
    int i, j, ncar = 0;
    qsort(r, n, sizeof(*r), rec_cmp);
    for (i = 0; i < n; i = j) {
        const float *pt[256]; char used[256] = {0}; int np = 0, a;
        for (j = i; j < n && r[j].key == r[i].key; j++) {
            int k, dup = 0;
            for (k = 0; k < np && !dup; k++) dup = dist3(pt[k], r[j].p) < .3f;
            if (!dup && np < 256) pt[np++] = r[j].p;
        }
        if (np < 4) continue;
        for (a = 0; a < np && ncar < MAX_CAR; a++) {
            int near_[12], nn = 0, b, c, d, found = 0;
            if (used[a]) continue;
            for (b = a + 1; b < np && nn < 12; b++) if (!used[b] && dist3(pt[a], pt[b]) < 7.6f) near_[nn++] = b;
            for (b = 0; b < nn && !found; b++)
              for (c = b + 1; c < nn && !found; c++)
                for (d = c + 1; d < nn && !found; d++) {
                    const float *q[4] = {pt[a], pt[near_[b]], pt[near_[c]], pt[near_[d]]};
                    Car car; int m, same = 0;
                    if (!rectangle(q, &car)) continue;
                    found = 1; used[a]=used[near_[b]]=used[near_[c]]=used[near_[d]]=1;
                    for (m = 0; m < ncar; m++) same |= dist3(cars[m].c, car.c) < 1.f;
                    if (!same) cars[ncar++] = car;
                }
        }
    }
    return ncar;
}

static const Car *car_at(const Car *cars, int n, const float *p)
{
    const Car *best = NULL; float bd = 1e9f; int i, k;
    for (i = 0; i < n; i++) {
        float d[3], h = 0, planar;
        for (k = 0; k < 3; k++) { d[k] = p[k] - cars[i].c[k] - cars[i].vel[k]; h += d[k]*cars[i].n[k]; }
        planar = d[0]*d[0]+d[1]*d[1]+d[2]*d[2] - h*h;
        if (h > -.6f && h < 2.2f && planar < cars[i].radius*cars[i].radius && planar < bd) { bd = planar; best = &cars[i]; }
    }
    return best;
}
