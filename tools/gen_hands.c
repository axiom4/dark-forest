/* Generator of the first-person hands: for each grip (include/hands.h)
 * it builds the hand as a signed distance surface and writes
 * assets/models/<HAND_OBJ>.obj (player/hand_*.obj): "v x y z r g b" (per-vertex color:
 * occlusion in the creases, knuckles, nails), vn, faces v//vn. Hand
 * coordinates: origin at the wrist, +y towards the knuckles, +z back, +x towards the little finger.
 *
 *   cc -O2 -Iinclude tools/gen_hands.c -o build/gen_hands -lm && ./build/gen_hands
 *
 * The code is the one that used to compute the hands at startup in src/player.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include "hands.h"

typedef struct {
    float fl[4][3];     /* flexion (degrees) of index, middle, ring, little finger */
    float spread;       /* 1 = fingers fanned, 0 = parallel (grip) */
    P3 td, tn;          /* thumb: direction and nail side, hand coordinates */
    float tf[3];        /* thumb flexion */
    P3 fa;              /* wrist -> elbow direction, hand coordinates */
} Pose;

static const float KX[4] = {-0.0285f, -0.0095f, 0.0095f, 0.0275f}, KY[4] = {0.083f, 0.087f, 0.083f, 0.075f},
    FL[4][3] = {{0.040f, 0.024f, 0.019f}, {0.045f, 0.028f, 0.020f}, {0.042f, 0.027f, 0.020f}, {0.032f, 0.019f, 0.018f}},
    FR[4] = {0.0096f, 0.0099f, 0.0093f, 0.0083f}, SPL[4] = {-4, 0, 4, 9};

/* The hand is a single surface: signed distance (SDF) from rounded
 * cones and ellipsoids blended smoothly (creases, webbing between the
 * fingers, fleshy palm), extracted with "surface nets" on a 1.5 mm
 * grid. Per-vertex color: ambient occlusion in the creases, reddened
 * knuckles, nails. Each pose is built once into a display list. */
typedef struct {
    int ell;            /* 0 rounded cone a-b (ra, rb), 1 ellipsoid at a (axes ex ey ez, radii ra rb rc) */
    P3 a, b, ex, ey, ez, d;
    float ra, rb, rc, k, flat;   /* k = blend with what is already there; flat = flattening along d */
    P3 bc; float br;             /* bounding sphere, to skip it from far away */
    int g;                       /* group: 0 palm, 1..5 fingers */
} Prim;
typedef struct { P3 c, s, w, d; float hl, hw; } Nail;
#define MAXPRIM 80                             /* the gauntlet uses 73 */
/* each finger blends only with the palm (kweb), never with the neighboring fingers */
typedef struct { Prim p[MAXPRIM]; int n, g; float kweb[6]; Nail nail[5]; int nn; P3 knuck[8]; int nk;
                 int steel; P3 cufN, cufC; } HandSDF;   /* steel: steel gauntlet, cuff cut at cufC with normal cufN */

static void addCone(HandSDF *h, P3 a, P3 b, float ra, float rb, float k, P3 d, float flat) {
    if (h->n >= MAXPRIM) return;
    Prim *q = &h->p[h->n++];
    memset(q, 0, sizeof(*q));
    q->a = a; q->b = b; q->ra = ra; q->rb = rb; q->k = k; q->d = nrm3(d); q->flat = flat; q->g = h->g;
    q->bc = lerp3(a, b, 0.5f);
    q->br = sqrtf(dot3(sub3(b, a), sub3(b, a))) * 0.5f + fmaxf(ra, rb) / flat;
}
static void addEll(HandSDF *h, P3 c, P3 ex, P3 ey, float rx, float ry, float rz, float k) {
    if (h->n >= MAXPRIM) return;
    Prim *q = &h->p[h->n++];
    memset(q, 0, sizeof(*q));
    q->ell = 1; q->g = h->g; q->a = c; q->ex = nrm3(ex); q->ey = nrm3(sub3(ey, mul3(q->ex, dot3(ey, q->ex))));
    q->ez = crs3(q->ex, q->ey); q->ra = rx; q->rb = ry; q->rc = rz; q->k = k;
    q->bc = c; q->br = fmaxf(rx, fmaxf(ry, rz));
}

/* exact rounded cone (Inigo Quilez) */
static float sdRoundCone(P3 p, P3 a, P3 b, float r1, float r2) {
    P3 ba = sub3(b, a);
    float l2 = dot3(ba, ba), rr = r1 - r2, a2 = l2 - rr * rr, il2 = 1.0f / l2;
    P3 pa = sub3(p, a);
    float y = dot3(pa, ba), z = y - l2;
    P3 xv = sub3(mul3(pa, l2), mul3(ba, y));
    float x2 = dot3(xv, xv), y2 = y * y * l2, z2 = z * z * l2, k = (rr > 0 ? 1 : -1) * rr * rr * x2;
    if ((z > 0 ? 1 : -1) * a2 * z2 > k) return sqrtf(x2 + z2) * il2 - r2;
    if ((y > 0 ? 1 : -1) * a2 * y2 < k) return sqrtf(x2 + y2) * il2 - r1;
    return (sqrtf(x2 * a2 * il2) + y * rr) * il2 - r1;
}

static float primDist(const Prim *q, P3 p) {
    if (q->ell) {
        P3 r = sub3(p, q->a);
        float x = dot3(r, q->ex) / q->ra, y = dot3(r, q->ey) / q->rb, z = dot3(r, q->ez) / q->rc;
        float k0 = sqrtf(x * x + y * y + z * z);
        float x1 = x / q->ra, y1 = y / q->rb, z1 = z / q->rc, k1 = sqrtf(x1 * x1 + y1 * y1 + z1 * z1);
        return k1 > 1e-9f ? k0 * (k0 - 1) / k1 : -q->ra;
    }
    float t = dot3(sub3(p, q->a), q->d);                       /* elliptical section: stretches along the back */
    return sdRoundCone(add3(p, mul3(q->d, t * (1 / q->flat - 1))), q->a, q->b, q->ra, q->rb) * q->flat;
}

static float smin(float a, float b, float k) {
    float h = fmaxf(k - fabsf(a - b), 0) / k;
    return fminf(a, b) - h * h * k * 0.25f;
}

static float handDist(const HandSDF *h, P3 p) {
    float dg[6] = {1e9f, 1e9f, 1e9f, 1e9f, 1e9f, 1e9f};
    for (int i = 0; i < h->n; i++) {
        const Prim *q = &h->p[i];
        P3 r = sub3(p, q->bc);
        float lb = sqrtf(dot3(r, r)) - q->br;
        if (lb > dg[q->g] + q->k) continue;                   /* too far to affect the result */
        dg[q->g] = smin(dg[q->g], primDist(q, p), q->k);
    }
    float d = dg[0];
    for (int g = 1; g < 6; g++)
        if (dg[g] < 1e8f) d = fminf(d, smin(dg[0], dg[g], h->kweb[g]));
    if (h->steel) {                                            /* cuff: flat hollow mouth, the sleeve goes in */
        P3 r = sub3(p, h->cufC);
        d = -smin(-d, -fmaxf(dot3(r, h->cufN), 0.0350f - sqrtf(dot3(r, r))), 0.0035f);
    }
    return d;
}

/* finger as a chain of cones with slightly swollen joints; nail at the tip */
static void sdfDigit(HandSDF *h, P3 k, P3 s, P3 n, const float *L, const float *fl, const float *r,
                     float kweb, float flat, int nail) {
    h->g++;
    h->kweb[h->g] = kweb;
    P3 p = k;
    for (int i = 0; i < 3; i++) {
        s = rot3(s, n, fl[i] / DEG);
        P3 q = add3(p, mul3(s, L[i])), d = nrm3(crs3(s, n));
        addCone(h, p, q, r[i], r[i + 1], 0.0004f, d, flat);     /* phalanges in line: same radius at the joint, already smooth; a blend would swell them */
        if (i == 1 && h->nk < 8) h->knuck[h->nk++] = add3(p, mul3(d, r[1] * flat));
        if (i == 2 && nail && h->nn < 5) {                    /* nail plate, slightly raised */
            P3 w = crs3(d, s), c = add3(lerp3(p, q, 0.62f), mul3(d, r[3] * flat * 0.92f));
            Nail *nl = &h->nail[h->nn++];
            nl->c = c; nl->s = s; nl->w = w; nl->d = d; nl->hl = L[2] * 0.42f; nl->hw = r[3] * 0.95f;
            addEll(h, c, s, w, L[2] * 0.40f, r[3] * 0.88f, r[3] * 0.22f, 0.0015f);
        }
        p = q;
    }
}

static void buildHandSDF(HandSDF *h, const Pose *p) {
    memset(h, 0, sizeof(*h));
    P3 X = v3(1, 0, 0), Y = v3(0, 1, 0), Z = v3(0, 0, 1);
    addCone(h, v3(0, 0.002f, -0.002f), mul3(p->fa, 0.045f), 0.0245f, 0.019f, 0.01f,
            crs3(p->fa, X), 0.92f);   /* wrist: follows the forearm and ends inside the arm */
    addEll(h, v3(0, 0.014f, -0.002f), X, Y, 0.027f, 0.016f, 0.0165f, 0.014f);                   /* carpus */
    addEll(h, v3(0.002f, 0.050f, -0.006f), X, Y, 0.037f, 0.035f, 0.0125f, 0.014f);              /* palm */
    addEll(h, v3(0.024f, 0.038f, -0.007f), X, Y, 0.012f, 0.031f, 0.0125f, 0.012f);              /* edge of the hand */
    addEll(h, v3(0.0f, 0.083f, -0.0075f), X, Y, 0.038f, 0.013f, 0.0105f, 0.01f);   /* pads under the fingers */
    for (int i = 0; i < 4; i++) {                                   /* metacarpals: tendons and knuckles on the back */
        addCone(h, v3(KX[i] * 0.45f, 0.016f, 0.002f), v3(KX[i], KY[i] - 0.004f, 0.0015f), 0.0080f, 0.0094f,
                0.009f, Z, 0.82f);
        addEll(h, v3(KX[i], KY[i] - 0.004f, 0.002f), X, Y, 0.0085f, 0.0095f, 0.0062f, 0.008f);
        if (h->nk < 8) h->knuck[h->nk++] = v3(KX[i], KY[i] - 0.003f, 0.011f);
    }
    for (int i = 0; i < 4; i++) {
        float sp = SPL[i] * p->spread / DEG;
        float r[4] = {FR[i] * 1.02f, FR[i] * 0.95f, FR[i] * 0.87f, FR[i] * 0.74f};
        sdfDigit(h, v3(KX[i], KY[i], 0), v3(sinf(sp), cosf(sp), 0), v3(-cosf(sp), sinf(sp), 0), FL[i], p->fl[i], r,
                 0.007f, 0.86f, 1);
    }
    P3 s = nrm3(p->td), dT = nrm3(sub3(p->tn, mul3(s, dot3(p->tn, s)))), cmc = v3(-0.018f, 0.018f, -0.007f);
    static const float TL[3] = {0.042f, 0.031f, 0.026f}, TR[4] = {0.0100f, 0.0095f, 0.0090f, 0.0075f};
    P3 n = crs3(dT, s), s0 = rot3(s, n, p->tf[0] / DEG);
    addEll(h, add3(lerp3(cmc, add3(cmc, mul3(s0, TL[0])), 0.42f), mul3(dT, -0.0065f)), s0, n,
           0.019f, 0.0110f, 0.0095f, 0.014f);                       /* thumb muscle */
    sdfDigit(h, cmc, s, n, TL, p->tf, TR, 0.012f, 0.84f, 1);
}

/* steel finger: three plates over a thin core, with one pin per side at each joint */
static void steelDigit(HandSDF *h, P3 k, P3 s, P3 n, const float *L, const float *fl, const float *r, float flat) {
    h->g++;
    h->kweb[h->g] = 0.0008f;
    P3 p = k;
    for (int i = 0; i < 3; i++) {
        s = rot3(s, n, fl[i] / DEG);
        P3 q = add3(p, mul3(s, L[i])), d = nrm3(crs3(s, n));
        addCone(h, p, q, r[i] * 0.78f, r[i + 1] * 0.78f, 0.0004f, d, flat);
        /* the plate widens towards the tip and covers the start of the next */
        addCone(h, lerp3(p, q, i ? 0.24f : 0.05f), lerp3(p, q, i == 2 ? 0.93f : 0.80f), r[i] * 1.00f, r[i + 1] * (i == 2 ? 0.92f : 1.12f),
                0.0004f, d, flat);
        if (i) for (int e = -1; e <= 1; e += 2)
            addEll(h, add3(p, mul3(n, e * r[i] * 0.86f)), s, d, 0.0038f, 0.0038f, 0.0026f, 0.0005f);
        p = q;
    }
}

/* right steel gauntlet: same bones and same poses as the bare hand */
static void buildSteelSDF(HandSDF *h, const Pose *p) {
    memset(h, 0, sizeof(*h));
    h->steel = 1;
    P3 X = v3(1, 0, 0), Y = v3(0, 1, 0), fa = nrm3(p->fa), fd = crs3(fa, X);
    h->cufN = fa; h->cufC = mul3(fa, 0.076f);
    addCone(h, v3(0, 0.004f, -0.002f), mul3(fa, 0.030f), 0.0270f, 0.0285f, 0.004f, fd, 0.94f);   /* wrist */
    addCone(h, mul3(fa, 0.022f), mul3(fa, 0.092f), 0.0300f, 0.0435f, 0.0006f, fd, 0.96f);          /* flared cuff */
    addCone(h, mul3(fa, 0.069f), mul3(fa, 0.073f), 0.0415f, 0.0420f, 0.0006f, fd, 0.96f);          /* rolled rim */
    addEll(h, v3(0.002f, 0.050f, -0.006f), X, Y, 0.037f, 0.036f, 0.0125f, 0.010f);                 /* palm */
    addEll(h, v3(0.0f, 0.081f, -0.0070f), X, Y, 0.038f, 0.013f, 0.0105f, 0.008f);
    addEll(h, v3(0, 0.020f, 0.0015f), X, Y, 0.0300f, 0.0150f, 0.0180f, 0.0006f);                    /* lames on the back, one over another */
    addEll(h, v3(0, 0.035f, 0.0015f), X, Y, 0.0345f, 0.0160f, 0.0165f, 0.0006f);
    addEll(h, v3(0, 0.057f, 0.0010f), X, Y, 0.0385f, 0.0240f, 0.0150f, 0.0006f);
    for (int e = -1; e <= 1; e += 2)                                /* rivets: two on the back, eight around the cuff */
        addEll(h, v3(e * 0.024f, 0.054f, 0.0125f), X, Y, 0.0030f, 0.0030f, 0.0022f, 0.0005f);
    for (int b = 0; b < 8; b++) {
        P3 o = add3(mul3(X, cosf(b * 0.7854f + 0.39f)), mul3(fd, sinf(b * 0.7854f + 0.39f)));
        o = nrm3(sub3(o, mul3(fa, dot3(o, fa))));
        addEll(h, add3(mul3(fa, 0.056f), mul3(o, 0.0365f)), X, fa, 0.0036f, 0.0036f, 0.0036f, 0.0005f);
    }
    for (int i = 0; i < 4; i++)                                     /* knuckles */
        addEll(h, v3(KX[i], KY[i] - 0.003f, 0.0025f), X, Y, 0.0094f, 0.0105f, 0.0100f, 0.0006f);
    for (int i = 0; i < 4; i++) {
        float sp = SPL[i] * p->spread / DEG;
        float r[4] = {FR[i] * 1.02f, FR[i] * 0.96f, FR[i] * 0.90f, FR[i] * 0.78f};
        steelDigit(h, v3(KX[i], KY[i], 0), v3(sinf(sp), cosf(sp), 0), v3(-cosf(sp), sinf(sp), 0), FL[i], p->fl[i], r, 0.90f);
    }
    P3 s = nrm3(p->td), dT = nrm3(sub3(p->tn, mul3(s, dot3(p->tn, s)))), cmc = v3(-0.018f, 0.018f, -0.007f);
    static const float TL[3] = {0.042f, 0.031f, 0.026f}, TR[4] = {0.0108f, 0.0100f, 0.0094f, 0.0078f};
    P3 n = crs3(dT, s), s0 = rot3(s, n, p->tf[0] / DEG);
    addEll(h, add3(lerp3(cmc, add3(cmc, mul3(s0, TL[0])), 0.40f), mul3(dT, -0.0050f)), s0, n, 0.019f, 0.0115f, 0.0100f, 0.003f);
    steelDigit(h, cmc, s, n, TL, p->tf, TR, 0.88f);
}

/* surface nets: one vertex per cell crossed by the surface, one
 * quad for each grid edge that changes sign. Returns
 * the triangle vertices (position, normal, color: 9 floats); no GL,
 * so it also runs off the main thread */
static float *meshHand(const HandSDF *h, int *nOut) {
    const float H = 0.0015f;
    P3 lo = v3(1e9f, 1e9f, 1e9f), hi = v3(-1e9f, -1e9f, -1e9f);
    for (int i = 0; i < h->n; i++) {
        const Prim *q = &h->p[i];
        lo = v3(fminf(lo.x, q->bc.x - q->br), fminf(lo.y, q->bc.y - q->br), fminf(lo.z, q->bc.z - q->br));
        hi = v3(fmaxf(hi.x, q->bc.x + q->br), fmaxf(hi.y, q->bc.y + q->br), fmaxf(hi.z, q->bc.z + q->br));
    }
    lo = sub3(lo, v3(2 * H, 2 * H, 2 * H));
    int nx = (int)((hi.x - lo.x) / H) + 4, ny = (int)((hi.y - lo.y) / H) + 4, nz = (int)((hi.z - lo.z) / H) + 4;
    float *val = malloc(sizeof(float) * nx * ny * nz);
    int *cid = malloc(sizeof(int) * nx * ny * nz);
    *nOut = 0;
    if (!val || !cid) { free(val); free(cid); return NULL; }
#define GI(i, j, k) (((k) * ny + (j)) * nx + (i))
    /* first a coarse grid (step 4H): the exact distance is only needed near the surface */
    const int C = 4;
    int cx = nx / C + 2, cy = ny / C + 2, cz = nz / C + 2;
    float *crs = malloc(sizeof(float) * cx * cy * cz);
    if (!crs) { free(val); free(cid); return NULL; }
    for (int k = 0; k < cz; k++)
        for (int j = 0; j < cy; j++)
            for (int i = 0; i < cx; i++)
                crs[(k * cy + j) * cx + i] = handDist(h, v3(lo.x + i * C * H, lo.y + j * C * H, lo.z + k * C * H));
    for (int k = 0; k < nz; k++)
        for (int j = 0; j < ny; j++)
            for (int i = 0; i < nx; i++) {
                float dc = crs[(((k + C / 2) / C) * cy + (j + C / 2) / C) * cx + (i + C / 2) / C];
                val[GI(i, j, k)] = fabsf(dc) > 2.0f * C * H ? dc                /* far: the sign is enough */
                                   : handDist(h, v3(lo.x + i * H, lo.y + j * H, lo.z + k * H));
            }
    free(crs);
    int nv = 0, cap = 4096;
    float *V = malloc(sizeof(float) * 9 * cap);                     /* position, normal, color */
    for (int k = 0; k < nz - 1; k++)
        for (int j = 0; j < ny - 1; j++)
            for (int i = 0; i < nx - 1; i++) {
                cid[GI(i, j, k)] = -1;
                float c[8];
                int in = 0;
                for (int b = 0; b < 8; b++) {
                    c[b] = val[GI(i + (b & 1), j + ((b >> 1) & 1), k + ((b >> 2) & 1))];
                    in += c[b] < 0;
                }
                if (in == 0 || in == 8) continue;
                P3 acc = v3(0, 0, 0);
                int ne = 0;
                for (int a = 0; a < 8; a++)
                    for (int bit = 1; bit <= 4; bit <<= 1) {
                        if (a & bit) continue;
                        int b = a | bit;
                        if ((c[a] < 0) == (c[b] < 0)) continue;
                        float t = c[a] / (c[a] - c[b]);
                        P3 pa = v3(a & 1, (a >> 1) & 1, (a >> 2) & 1), pb = v3(b & 1, (b >> 1) & 1, (b >> 2) & 1);
                        acc = add3(acc, lerp3(pa, pb, t));
                        ne++;
                    }
                P3 p = add3(lo, mul3(add3(v3(i, j, k), mul3(acc, 1.0f / ne)), H));
                if (nv == cap) { cap *= 2; V = realloc(V, sizeof(float) * 9 * cap); }
                float *o = V + 9 * nv;
                const float e = 0.0004f;                            /* normal: distance gradient */
                P3 nr = nrm3(v3(handDist(h, add3(p, v3(e, 0, 0))) - handDist(h, sub3(p, v3(e, 0, 0))),
                                handDist(h, add3(p, v3(0, e, 0))) - handDist(h, sub3(p, v3(0, e, 0))),
                                handDist(h, add3(p, v3(0, 0, e))) - handDist(h, sub3(p, v3(0, 0, e)))));
                float occ = 0, w = 1;                               /* occlusion: creases and cracks darker */
                for (int s = 1; s <= 5; s++) {
                    float hs = 0.0022f * s;
                    occ += (hs - handDist(h, add3(p, mul3(nr, hs)))) * w;
                    w *= 0.7f;
                }
                float ao = fmaxf(h->steel ? 0.0f : 0.3f, fminf(1, 1 - occ * (h->steel ? 95 : 60)));   /* between the plates it is almost black */
                P3 cl = h->steel ? v3(0.29f, 0.293f, 0.31f) : v3(0.40f, 0.31f, 0.26f);
                float red = 0;
                for (int q = 0; q < h->nk; q++) {
                    P3 r = sub3(p, h->knuck[q]);
                    red = fmaxf(red, expf(-dot3(r, r) / (0.007f * 0.007f)));
                }
                cl = lerp3(cl, v3(0.45f, 0.27f, 0.23f), red * 0.7f);   /* reddened knuckles */
                for (int q = 0; q < h->nn; q++) {
                    const Nail *nl = &h->nail[q];
                    P3 r = sub3(p, nl->c);
                    float u = dot3(r, nl->s) / nl->hl, v = dot3(r, nl->w) / nl->hw;
                    float e4 = sqrtf(sqrtf(u * u * u * u + v * v * v * v));
                    if (e4 >= 1 || dot3(nr, nl->d) < 0.25f || dot3(r, nl->d) < -0.002f) continue;
                    float m = fminf(1, (1 - e4) / 0.15f);
                    P3 nc = u > 0.72f ? v3(0.60f, 0.55f, 0.46f) : v3(0.55f, 0.43f, 0.40f);   /* free edge */
                    cl = lerp3(cl, nc, m);
                }
                cl = mul3(cl, h->steel ? 0.15f + 0.85f * ao : 0.35f + 0.65f * ao);
                o[0] = p.x; o[1] = p.y; o[2] = p.z; o[3] = nr.x; o[4] = nr.y; o[5] = nr.z;
                o[6] = cl.x; o[7] = cl.y; o[8] = cl.z;
                cid[GI(i, j, k)] = nv++;
            }
    int nt = 0, tcap = 6 * nv + 64;
    float *tb = malloc(sizeof(float) * 9 * tcap);
    for (int k = 1; k < nz - 1 && tb; k++)
        for (int j = 1; j < ny - 1; j++)
            for (int i = 1; i < nx - 1; i++) {
                int s0 = val[GI(i, j, k)] < 0;
                for (int ax = 0; ax < 3; ax++) {
                    int i1 = i + (ax == 0), j1 = j + (ax == 1), k1 = k + (ax == 2);
                    if (i1 >= nx - 1 || j1 >= ny - 1 || k1 >= nz - 1) continue;
                    if (s0 == (val[GI(i1, j1, k1)] < 0)) continue;
                    int q[4];                                    /* the 4 cells around the edge */
                    if (ax == 0) { q[0] = GI(i, j - 1, k - 1); q[1] = GI(i, j, k - 1); q[2] = GI(i, j, k); q[3] = GI(i, j - 1, k); }
                    else if (ax == 1) { q[0] = GI(i - 1, j, k - 1); q[1] = GI(i - 1, j, k); q[2] = GI(i, j, k); q[3] = GI(i, j, k - 1); }
                    else { q[0] = GI(i - 1, j - 1, k); q[1] = GI(i, j - 1, k); q[2] = GI(i, j, k); q[3] = GI(i - 1, j, k); }
                    int ok = 1;
                    for (int t = 0; t < 4; t++) { q[t] = cid[q[t]]; ok &= q[t] >= 0; }
                    if (!ok) continue;
                    static const int tri[6] = {0, 1, 2, 0, 2, 3};
                    if (nt + 6 > tcap) {
                        float *tb2 = realloc(tb, sizeof(float) * 9 * (tcap *= 2));
                        if (!tb2) { free(tb); tb = NULL; nt = 0; break; }
                        tb = tb2;
                    }
                    for (int t = 0; t < 6; t++)
                        memcpy(tb + 9 * nt++, V + 9 * q[s0 ? tri[t] : tri[5 - t]], sizeof(float) * 9);
                }
            }
#undef GI
    free(V); free(val); free(cid);
    *nOut = nt;
    return tb;
}

/* flexions that close the fingers around a handle along the hand's x
 * axis, center (cy, cz), radius rh: each phalanx ends up resting on the
 * handle, curling forward and then towards the palm */
static void wrapPose(Pose *p, float cy, float cz, float rh, float tilt) {
    for (int i = 0; i < 4; i++) {
        float R = rh + FR[i] * 0.85f, y = KY[i], z = 0, h = 0;
        float cyi = cy - KX[i] * tanf(tilt / DEG);                /* diagonal handle: towards the little finger it drops into the palm */
        for (int k = 0; k < 3; k++) {
            float L = FL[i][k], dy = cyi - y, dz = cz - z, D = sqrtf(dy * dy + dz * dz), nh = h + 0.4f;
            if (D < R + L && D > fabsf(R - L)) {
                float aa = (L * L - R * R + D * D) / (2 * D), hh = sqrtf(fmaxf(0, L * L - aa * aa));
                float mx = y + aa * dy / D, mz = z + aa * dz / D, bp = atan2f(z - cz, y - cyi), best = 1e9f;
                for (int sg = -1; sg <= 1; sg += 2) {
                    float qy = mx + sg * hh * dz / D, qz = mz - sg * hh * dy / D;
                    float db = atan2f(qz - cz, qy - cyi) - bp;
                    while (db > 3.14159f) db -= 6.2831853f;
                    while (db <= -3.14159f) db += 6.2831853f;
                    if (db < 0 && -db < best) { best = -db; nh = atan2f(-(qz - z), qy - y); }
                }
            }
            float f = (nh - h) * DEG;
            while (f > 180) f -= 360;
            while (f < -180) f += 360;
            f = fmaxf(-15, fminf(110, f));
            p->fl[i][k] = f;
            h += f / DEG;
            y += L * cosf(h); z -= L * sinf(h);
        }
    }
    p->spread = 0;
}

static void gripPose(Pose *p, float rh, float tilt) {
    wrapPose(p, GRIP_Y, -(0.019f + rh), rh, tilt);
    p->td = v3(-0.15f, 0.35f, -0.92f); p->tn = v3(-0.50f, -0.85f, 0.15f);   /* thumb closing over the fingers */
    p->tf[0] = 10; p->tf[1] = 40; p->tf[2] = 35;
}

static void handPose(int id, Pose *p) {
    gripPose(p, HRH[id], HTILT[id]);
    p->fa = HARM[id];
    if (id == H_STOCK) {
        p->fl[0][0] = 0; p->fl[0][1] = 18; p->fl[0][2] = 12;      /* index almost straight, inside the trigger guard */
    } else if (id == H_FORE) {
        p->td = v3(-0.78f, 0.54f, -0.30f); p->tn = v3(-0.57f, -0.82f, 0);   /* stretched forward along the side of the forend */
        p->tf[0] = 0; p->tf[1] = 8; p->tf[2] = 8;
    } else if (id == H_PISR || id == H_PISF) {
        int f = id == H_PISF;
        p->fl[0][0] = 44; p->fl[0][1] = f ? 74 : 42; p->fl[0][2] = 18;      /* index through the guard, on the trigger; PISF pulls it */
        p->td = v3(0.12f, 0.70f, -0.70f); p->tn = v3(-0.70f, -0.36f, -0.60f);   /* along the left side, under the hammer */
        p->tf[0] = 0; p->tf[1] = 8; p->tf[2] = 6;
    } else if (id == H_PISL) {
        p->td = v3(0.18f, 0.92f, -0.36f); p->tn = v3(-0.80f, 0.31f, 0.52f);    /* forward and a bit down, along the barrel */
        p->tf[0] = 0; p->tf[1] = 5; p->tf[2] = 5;
    } else if (id == H_LOAD) {                                     /* cartridge between thumb and index, other fingers curled */
        static const float fl[4][3] = {{45, 35, 5}, {52, 42, 12}, {64, 58, 28}, {70, 60, 30}};
        memcpy(p->fl, fl, sizeof(fl));
        p->td = v3(-0.081f, 0.547f, -0.835f); p->tn = v3(-0.074f, -0.645f, -0.761f);
        p->tf[0] = 0; p->tf[1] = 20; p->tf[2] = 20;
    } else if (id == H_FENDR || id == H_FENDL || id == H_FENDLF) {                   /* thumb spread sideways: the hand wraps the neck */
        p->td = v3(-0.75f, 0.55f, -0.35f); p->tn = v3(-0.57f, -0.82f, 0);
        p->tf[0] = 5; p->tf[1] = 20; p->tf[2] = 15;        if (id == H_FENDR || id == H_FENDLF) gripPose(p, 0.012f, 0);                /* right: closed fist, the forearm blocks the bite */
        if (id == H_FENDL) {                                       /* pushing left: the palm presses, relaxed fingers sink into the fur */
            static const float fl[4][3] = {{18, 26, 14}, {20, 28, 16}, {24, 30, 18}, {28, 32, 20}};
            memcpy(p->fl, fl, sizeof(fl));
            p->spread = 0.7f;
            p->td = v3(-0.70f, 0.55f, -0.45f);                      /* thumb to the side, slightly bent towards the palm */
            p->tf[0] = 5; p->tf[1] = 18; p->tf[2] = 14;
        }
    }
}


/* triangles (9 floats per vertex) to OBJ, equal vertices written once */
static void writeHand(int id, const float *t, int n) {
    char path[128];
    snprintf(path, sizeof(path), "assets/models/%s.obj", HAND_OBJ[id]);
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); exit(1); }
    int hs = 1; while (hs < n * 2) hs <<= 1;
    int *tab = malloc(sizeof(int) * hs), *idx = malloc(sizeof(int) * n), nu = 0;
    float *u = malloc(sizeof(float) * 9 * n);
    memset(tab, -1, sizeof(int) * hs);
    for (int i = 0; i < n; i++) {
        uint32_t h = 2166136261u;
        const unsigned char *b = (const unsigned char *)(t + i * 9);
        for (int k = 0; k < 36; k++) h = (h ^ b[k]) * 16777619u;
        int s = (int)(h & (hs - 1));
        while (tab[s] >= 0 && memcmp(u + tab[s] * 9, t + i * 9, 36)) s = (s + 1) & (hs - 1);
        if (tab[s] < 0) { tab[s] = nu; memcpy(u + nu * 9, t + i * 9, 36); nu++; }
        idx[i] = tab[s];
    }
    fprintf(f, "# %s - generated by tools/gen_hands.c (hand coordinates, per-vertex color)\no %s\n", HAND_OBJ[id], HAND_OBJ[id]);
    for (int i = 0; i < nu; i++) fprintf(f, "v %.4f %.4f %.4f %.3f %.3f %.3f\n", u[i * 9], u[i * 9 + 1], u[i * 9 + 2], u[i * 9 + 6], u[i * 9 + 7], u[i * 9 + 8]);
    for (int i = 0; i < nu; i++) fprintf(f, "vn %.3f %.3f %.3f\n", u[i * 9 + 3], u[i * 9 + 4], u[i * 9 + 5]);
    for (int i = 0; i + 2 < n; i += 3) fprintf(f, "f %d//%d %d//%d %d//%d\n", idx[i] + 1, idx[i] + 1, idx[i + 1] + 1, idx[i + 1] + 1, idx[i + 2] + 1, idx[i + 2] + 1);
    fclose(f);
    printf("%s: %d triangles, %d vertices\n", path, n / 3, nu);
    free(tab); free(idx); free(u);
}

int main(void) {
    mkdir("assets/models/player", 0755);
    for (int id = 0; id < NHANDS; id++) {
        Pose p;
        handPose(id, &p);
        HandSDF *h = malloc(sizeof(HandSDF));
        if (!h) return 1;
        if (handSteel(id)) buildSteelSDF(h, &p);
        else buildHandSDF(h, &p);
        int n = 0;
        float *t = meshHand(h, &n);
        writeHand(id, t, n);
        free(t); free(h);
    }
    return 0;
}
