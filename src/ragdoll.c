#include <math.h>
#include <string.h>
#include "ragdoll.h"

#define RADIUS 0.05f        /* of the joints, against the ground */
#define GRAVITY 9.8f

static float dist(const float a[3], const float b[3]) {
    return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

void chainInit(Chain *c, const float anchor[3], const float mid[3], const float end[3], int n) {
    c->n = n;
    memcpy(c->p[0], mid, sizeof(c->p[0]));
    memcpy(c->p[1], n > 1 ? end : mid, sizeof(c->p[1]));
    memcpy(c->prev, c->p, sizeof(c->p));
    c->len[0] = dist(anchor, mid);
    c->len[1] = n > 1 ? dist(mid, end) : 0;
}

/* brings b to distance len from a; share: how much of the correction a takes */
static void link(float a[3], float b[3], float len, float share) {
    float d = dist(a, b);
    if (d < 1e-6f) { b[1] = a[1] - len; return; }
    float k = (d - len) / d;
    for (int i = 0; i < 3; i++) {
        float e = (b[i] - a[i]) * k;
        a[i] += e * share;
        b[i] -= e * (1 - share);
    }
}

void chainStep(Chain *c, const float anchor[3], const float *bend, FloorFn floor, float dt) {
    for (int i = 0; i < c->n; i++)
        for (int k = 0; k < 3; k++) {
            float now = c->p[i][k], v = (now - c->prev[i][k]) * 0.97f;
            c->prev[i][k] = now;
            c->p[i][k] = now + v - (k == 1 ? GRAVITY * dt * dt : 0);
        }
    float root[3];
    for (int it = 0; it < 8; it++) {
        memcpy(root, anchor, sizeof(root));
        link(root, c->p[0], c->len[0], 0);                              /* the anchor does not give */
        if (c->n > 1) link(c->p[0], c->p[1], c->len[1], 0.5f);
        if (bend && c->n > 1) {
            float side = 0;
            for (int k = 0; k < 3; k++) side += (c->p[0][k] - (anchor[k] + c->p[1][k]) * 0.5f) * bend[k];
            if (side < 0)
                for (int k = 0; k < 3; k++) c->p[0][k] -= bend[k] * side;
        }
        for (int i = 0; i < c->n; i++) {
            float g = floor(c->p[i][0], c->p[i][2]) + RADIUS;
            if (c->p[i][1] < g) {
                c->p[i][1] = g;
                for (int k = 0; k < 3; k += 2) c->prev[i][k] += (c->p[i][k] - c->prev[i][k]) * 0.2f;   /* friction */
            }
        }
    }
}
