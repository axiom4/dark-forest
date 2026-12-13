/* Limp limb of a corpse: two points hanging from an anchor that the body moves,
 * integrated with Verlet, resting on the ground. World coordinates, no GL. */
#ifndef RAGDOLL_H
#define RAGDOLL_H

typedef struct {
    float p[2][3], prev[2][3];      /* middle joint and end; n = 1: only p[0] */
    float len[2];
    int n;
} Chain;

typedef float (*FloorFn)(float x, float z);

/* starts at rest in the pose given by the two points */
void chainInit(Chain *c, const float anchor[3], const float mid[3], const float end[3], int n);
/* one step of dt seconds; bend (0 = free) is the side the middle joint may fold towards: a knee only goes forward */
void chainStep(Chain *c, const float anchor[3], const float *bend, FloorFn floor, float dt);

#endif
