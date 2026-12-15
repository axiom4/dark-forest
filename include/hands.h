/* Hero's hands: what both the game (src/player.c, which puts them on the
 * handles) and the generator of their meshes (tools/gen_hands.c, which
 * writes assets/models/player/hand_*.obj) need. */
#ifndef HANDS_H
#define HANDS_H
#include <math.h>

#ifndef DEG
#define DEG 57.29578f
#endif

typedef struct { float x, y, z; } P3;
static inline P3 v3(float x, float y, float z) { return (P3){x, y, z}; }
static inline P3 add3(P3 a, P3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline P3 sub3(P3 a, P3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline P3 mul3(P3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float dot3(P3 a, P3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline P3 crs3(P3 a, P3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline P3 nrm3(P3 a) { float l = sqrtf(dot3(a, a)); return l > 1e-9f ? mul3(a, 1 / l) : v3(0, 0, 1); }
static inline P3 lerp3(P3 a, P3 b, float t) { return add3(a, mul3(sub3(b, a), t)); }
static inline P3 rot3(P3 v, P3 n, float a) {                 /* v rotated by a radians around n (unit) */
    float c = cosf(a), s = sinf(a);
    return add3(add3(mul3(v, c), mul3(crs3(n, v), s)), mul3(n, dot3(n, v) * (1 - c)));
}

#define GRIP_Y 0.066f

/* the right one wears the steel gauntlet (handSteel). Grips: axe, shotgun stock and forend, Colt right and left, left loading the Colt,
 * and on the ground: the right fist blocking the bite, the open left pushing the dog's head */
enum { H_AXE, H_STOCK, H_FORE, H_PISR, H_PISL, H_LOAD, H_FENDR, H_FENDL, H_FENDLF, H_PISF, NHANDS };   /* FENDLF: the left fist, punching the dog; PISF: the Colt right, trigger pulled */
static const float HRH[NHANDS] = {0.0145f, 0.023f, 0.024f, 0.021f, 0.036f, 0.021f, 0.075f, 0.075f, 0.075f, 0.021f},   /* handle radius */
                   HTILT[NHANDS] = {25, 50, 35, 0, 0, 0, 10, 10, 10, 0};           /* diagonal in the palm, degrees */
/* wrist -> elbow direction in hand coordinates: wrist bend of
 * 45 degrees, beyond which the joint sticks out like a ball */
static const P3 HARM[NHANDS] = {{0.64f, -0.71f, 0.31f}, {0.51f, -0.71f, 0.49f}, {0.41f, -0.71f, 0.58f},
                                {0.49f, -0.71f, 0.51f}, {0.46f, -0.71f, 0.54f},
                                {-0.10f, -0.99f, -0.10f},
                                {0.10f, -0.50f, 0.86f},     /* right: wrist bent 60°, the fist above the bitten forearm */
                                {0.05f, -0.906f, 0.42f},    /* pushing left: wrist almost straight (25°), like a real hand */
                                {0.0f, -0.95f, 0.31f},      /* left fist: straight wrist, you hit with the knuckles */
                                {0.49f, -0.71f, 0.51f}};    /* like PISR */


static const char *const HAND_OBJ[NHANDS] = {"player/hand_axe", "player/hand_stock", "player/hand_fore", "player/hand_pistol_r",
                                             "player/hand_pistol_l", "player/hand_load", "player/hand_fend_r", "player/hand_fend_l",
                                             "player/hand_fend_l_fist", "player/hand_pistol_f"};
static inline int handSteel(int id) { return id == H_AXE || id == H_STOCK || id == H_PISR || id == H_PISF || id == H_FENDR; }   /* poses of the right hand */

#endif
