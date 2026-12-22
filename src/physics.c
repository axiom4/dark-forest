/* MOVEMENT PHYSICS, the same for player and monsters.
 *
 * Input and AI decide only the WANTED velocity (wx,wy,wz). Here legs and
 * wings push with a limited force, and gravity, friction,
 * slope, water and collisions do the rest:
 *  - accelerating, braking and turning take time and room
 *  - uphill you slow down, where too steep you slide, off edges you fall, in the air you cannot push
 *  - walls and trees stop only the velocity directed against them
 *  - between two bodies momentum is conserved: the heavy one moves the light one
 *  - the lean (tx,tz) follows acceleration; in corpses it is an inverted
 *    pendulum falling under gravity; the lying body is a row of points that
 *    hits trunks, walls and other bodies: it slides along them or rests on them. */
#include "forest.h"

#define STEP (1 / 120.0f)     /* maximum step: 7 cm at running speed */
#define STEPUP 0.05f
#define STEPDOWN 0.30f        /* height difference the legs follow without leaving the ground */
#define STEPOVER 0.6f         /* up to here a corpse can be stepped over, higher it blocks the way */
#define RISE 0.04f            /* how much you rise or drop in one step on a corpse */
#define LEAVE 3.0f            /* m/s: slope change that makes you leave the ground */

Body playerBody;

static float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float len2(float x, float z) { return sqrtf(x * x + z * z); }

static void gradient(const Body *b, float *gx, float *gz) {
    *gx = (groundH(b->x + 0.3f, b->z) - groundH(b->x - 0.3f, b->z)) / 0.6f;
    *gz = (groundH(b->x, b->z + 0.3f) - groundH(b->x, b->z - 0.3f)) / 0.6f;
}

/* height the body rests on: ground, the top of a boulder or stump, or a corpse to step over */
float bodyFloor(const Body *b, int *onProp) {
    Prop *pr[NEARPROPS];
    int n = propsNear(b->x, b->z, pr);
    float f = groundH(b->x, b->z);
    if (onProp) *onProp = 0;
    for (int k = 0; k < n; k++) {
        if (pr[k]->h > 5) continue;
        float top = groundH(pr[k]->x, pr[k]->z) + pr[k]->h;
        if (top > f && top <= b->y + STEPUP &&
            len2(b->x - pr[k]->x, b->z - pr[k]->z) < pr[k]->r + b->r * 0.5f) {
            f = top;
            if (onProp) *onProp = 1;
        }
    }
    if (b->limp == LIMP_TUMBLE && b->perch > f && b->perch <= b->y + 0.1f) f = b->perch;
    if (!b->limp) f = fmaxf(f, fminf(b->y + RISE, corpseTop(b->x, b->z, b->y)));
    return f;
}

/* obstacle with normal n and penetration pen: move out and lose only the velocity against it */
static void contact(Body *b, float nx, float nz, float pen, float h) {
    float vn = b->vx * nx + b->vz * nz, out = fminf(pen, 0.03f + fmaxf(0, -vn) * h);
    b->x += nx * out; b->z += nz * out;
    if (vn < 0) { b->vx -= nx * vn; b->vz -= nz * vn; }
}

static void collideWorld(Body *b, float h) {
    Prop *pr[NEARPROPS];
    int n = propsNear(b->x, b->z, pr);
    for (int k = 0; k < n; k++) {
        Prop *p = pr[k];
        float dx = b->x - p->x, dz = b->z - p->z, d = len2(dx, dz), min = p->r + b->r;
        if (d >= min || groundH(p->x, p->z) + p->h <= b->y + STEPUP) continue;
        if (d < 1e-3f) { dx = 1; dz = 0; d = 1; }
        dx /= d; dz /= d;
        contact(b, dx, dz, min - d, h);
        /* head-on hit: a sidestep, or it would stay stuck against the trunk */
        float w = len2(b->wx, b->wz);
        if (w > 0.1f && -(b->wx * dx + b->wz * dz) > 0.92f * w) {
            float s = b->wx * dz - b->wz * dx >= 0 ? 1.0f : -1.0f;
            b->vx += dz * s * b->accel * 0.5f * h; b->vz -= dx * s * b->accel * 0.5f * h;
        }
    }
    int ci = (int)floorf(b->x / T), cj = (int)floorf(b->z / T);
    if (cellWall(ci, cj)) {                     /* center inside: exit from the nearest free side */
        if (b->limp || cellChar(ci, cj) == 'd') return;   /* fell into the forest, or the gate is closing on it */
        float u = b->x - ci * T, v = b->z - cj * T, best = 1e9f, nx = 0, nz = 0;
        if (!cellWall(ci - 1, cj) && u < best)     { best = u; nx = -1; nz = 0; }
        if (!cellWall(ci + 1, cj) && T - u < best) { best = T - u; nx = 1; nz = 0; }
        if (!cellWall(ci, cj - 1) && v < best)     { best = v; nx = 0; nz = -1; }
        if (!cellWall(ci, cj + 1) && T - v < best) { best = T - v; nx = 0; nz = 1; }
        if (best < 1e8f) contact(b, nx, nz, best + b->r, h);
        return;
    }
    for (int j = cj - 1; j <= cj + 1; j++)
        for (int i = ci - 1; i <= ci + 1; i++) {
            if (!cellWall(i, j)) continue;
            float dx = b->x - fminf(fmaxf(b->x, i * T), (i + 1) * T);
            float dz = b->z - fminf(fmaxf(b->z, j * T), (j + 1) * T), d = len2(dx, dz);
            if (d < b->r && d > 1e-5f) contact(b, dx / d, dz / d, b->r - d, h);
        }
}

/* thrust of legs/wings towards the wanted velocity, limited by their strength;
 * (sx,sz) = external acceleration to counter (the slope); grip 0..1 = how well the feet hold */
static void drive(Body *b, float wx, float wz, float sx, float sz, float grip, float h) {
    float ax = (wx - b->vx) / 0.08f + sx, az = (wz - b->vz) / 0.08f + sz;
    float lim = ax * b->vx + az * b->vz < 0 ? b->brake : b->accel, a = len2(ax, az);
    lim *= grip;
    if (a > lim) { ax *= lim / a; az *= lim / a; }
    b->ax = ax; b->az = az;
    b->vx += (ax - sx) * h; b->vz += (az - sz) * h;
}

static void bodyStep(Body *b, float h) {
    if (b->mode != BODY_WALK) {                             /* flies or hovers */
        drive(b, b->wx, b->wz, 0, 0, 1, h);
        float ay = fminf(b->accel, fmaxf(-b->accel, (b->wy - b->vy) / 0.15f));
        b->vy += ay * h;
        b->x += b->vx * h; b->y += b->vy * h; b->z += b->vz * h;
        float lo = T + b->r, hx = (MAPW - 1) * T - b->r, hz = (MAPH - 1) * T - b->r;
        if (b->x < lo) { b->x = lo; b->vx = 0; }
        if (b->z < lo) { b->z = lo; b->vz = 0; }
        if (b->x > hx) { b->x = hx; b->vx = 0; }
        if (b->z > hz) { b->z = hz; b->vz = 0; }
        if (indoor && b->mode == BODY_FLY) collideWorld(b, h);      /* under a roof nobody flies over the walls */
        float g = groundH(b->x, b->z);
        if (b->mode == BODY_GHOST) { b->y = g; b->vy = 0; }
        else if (b->y < g) { b->y = g; b->vy = fmaxf(0, b->vy); }   /* feet on the ground: perchers get there */
        return;
    }
    float gx, gz, vslope;
    int onProp;
    bodyFloor(b, &onProp);
    gradient(b, &gx, &gz);
    if (onProp) gx = gz = 0;
    if (b->ground) {
        float k = GRAV / (1 + gx * gx + gz * gz), w = len2(b->wx, b->wz), f = 1;
        if (w > 0.01f) f = fminf(1.15f, fmaxf(0.4f, 1 - 0.9f * (b->wx * gx + b->wz * gz) / w));   /* uphill / downhill */
        if (b->slowed) f *= 0.6f;
        /* beyond 45 degrees the feet give way, at 52 you slide down */
        drive(b, b->wx * f, b->wz * f, gx * k, gz * k, fminf(1, fmaxf(0, (1.3f - len2(gx, gz)) / 0.3f)), h);
    } else {
        b->ax = b->az = 0;
        float ax = b->wx - b->vx, az = b->wz - b->vz, a = len2(ax, az);   /* in the air you barely correct */
        if (len2(b->wx, b->wz) > 0.1f && a > 0.01f) {
            float s = fminf(a / h, 2.0f) / a;
            b->vx += ax * s * h; b->vz += az * s * h;
        }
    }
    float dep = waterDepth(b->x, b->z) - fmaxf(0, b->y - groundH(b->x, b->z));
    if (dep > 0) {                                          /* water resistance, grows with v² */
        float k = 1 / (1 + 0.5f * dep * len2(b->vx, b->vz) * h);
        b->vx *= k; b->vz *= k;
    }
    b->x += b->vx * h; b->z += b->vz * h;
    collideWorld(b, h);

    vslope = gx * b->vx + gz * b->vz;                       /* vertical velocity following the ground */
    if (b->ground) {
        float f = bodyFloor(b, 0);
        if (f < b->y - STEPDOWN || (!b->limp && b->vy - vslope > LEAVE)) b->ground = 0;   /* edge or bump taken at speed */
        else { b->y = b->limp ? f : fmaxf(f, b->y - fabsf(vslope) * h - RISE); b->vy = vslope; }   /* the foot comes down, no snapping */
    }
    if (!b->ground) {
        b->vy -= GRAV * h;
        b->y += b->vy * h;
        float f = bodyFloor(b, 0);
        if (b->y <= f) {
            float hit = vslope - b->vy, fall = -b->vy, v = len2(b->vx, b->vz);
            b->y = f;
            b->land = fmaxf(b->land, hit);
            if (v > 0.01f) {                                /* impact friction removes momentum */
                float s = fmaxf(0, 1 - 0.3f * hit / v);
                b->vx *= s; b->vz *= s;
            }
            if (b->limp && fall > 2) b->vy = 0.25f * fall;    /* limp body: bounces */
            else { b->ground = 1; b->vy = vslope; }
        }
    }
}

/* --- limp bodies: the whole body, not just the feet --- */
#define NPT 5
static float thick(const Body *b) { return b->quad ? 0.2f : 0.08f * b->h; }

/* lying, the body axis is raised off the ground */
static float lift(const Body *b) { return b->quad ? 0 : thick(b) * fminf(1, len2(b->tx, b->tz)); }

static int nPoints(const Body *b) { return b->quad ? NPT + 2 : NPT; }

/* points along the body: from feet to head; for the dog from tail to muzzle, plus the paws */
static void limpPoint(const Body *b, int k, float p[3]) {
    if (b->quad) {
        float t = b->tx * b->sx + b->tz * b->sz, s = k < NPT ? (k - 2) * 0.4f : k == NPT ? -0.45f : 0.4f;
        float o = k < NPT ? 0.6f * sinf(t) : 0;
        p[0] = b->x - b->sz * s + b->sx * o; p[2] = b->z + b->sx * s + b->sz * o;
        p[1] = b->y + (k < NPT ? 0.2f + 0.5f * fmaxf(0, cosf(t)) : 0.1f);
        return;
    }
    float a = len2(b->tx, b->tz), s = b->h * k / (NPT - 1), q = a > 1e-3f ? s * sinf(a) / a : 0;
    p[0] = b->x + b->tx * q; p[1] = b->y + s * cosf(a); p[2] = b->z + b->tz * q;
}

/* from (p) to the nearest point on the axis of a limp body */
static float toAxis(const Body *b, const float p[3], float d[3]) {
    float u[3], v[3], t = 0, l = 0;
    limpPoint(b, 0, u); limpPoint(b, NPT - 1, v);
    for (int i = 0; i < 3; i++) { v[i] -= u[i]; t += (p[i] - u[i]) * v[i]; l += v[i] * v[i]; }
    t = fminf(1, fmaxf(0, t / fmaxf(l, 1e-6f)));
    for (int i = 0; i < 3; i++) d[i] = p[i] - u[i] - v[i] * t;
    return sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

/* obstacles around a sphere: props and stone walls. Horizontal normal, how far inside,
 * and how far above the top (negative = below). (hx,hz) = which way out if already inside the wall */
typedef struct { float nx, nz, pen, over; } Hit;
#define MAXHIT 12
static int solids(const float p[3], float rad, float hx, float hz, Hit *o) {
    Prop *pr[NEARPROPS];
    int n = propsNear(p[0], p[2], pr), m = 0;
    for (int i = 0; i < n && m < MAXHIT; i++) {
        float dx = p[0] - pr[i]->x, dz = p[2] - pr[i]->z, d = len2(dx, dz), min = pr[i]->r + rad;
        float over = p[1] - groundH(pr[i]->x, pr[i]->z) - pr[i]->h;
        if (d < min && over < 0 && d > 1e-3f) o[m++] = (Hit){dx / d, dz / d, min - d, over};
    }
    int ci = (int)floorf(p[0] / T), cj = (int)floorf(p[2] / T);
    for (int j = cj - 1; j <= cj + 1; j++)
        for (int i = ci - 1; i <= ci + 1; i++) {
            int c = cellChar(i, j);
            if ((c != 'C' && c != 'd') || !cellWall(i, j) || m >= MAXHIT) continue;     /* the '#' forest has no walls */
            float dx = p[0] - fminf(fmaxf(p[0], i * T), (i + 1) * T);
            float dz = p[2] - fminf(fmaxf(p[2], j * T), (j + 1) * T), d = len2(dx, dz), pen = rad + 0.05f - d;
            if (pen <= 0) continue;
            if (d < 1e-4f) { dx = hx - p[0]; dz = hz - p[2]; d = len2(dx, dz); pen = 0.3f; }
            if (d > 1e-3f) o[m++] = (Hit){dx / d, dz / d, pen, -1e9f};
        }
    return m;
}

/* solid obstacle (trunk, wall) on a body point: pushes the whole body away and
 * turns it sideways; the fall goes no faster than it slides. 1 = stuck: it leans on it */
static int limpPush(Body *b, int k, float nx, float nz, float pen, float h) {
    float out = fminf(pen, 1.5f * h), vn = b->vx * nx + b->vz * nz;
    if (vn < 0) { b->vx -= nx * vn; b->vz -= nz * vn; }
    b->x += nx * out; b->z += nz * out;
    if (b->quad) return 0;
    float a = len2(b->tx, b->tz), s = b->h * k / (NPT - 1);
    if (a < 0.05f || k == 0) return 0;
    float ux = b->tx / a, uz = b->tz / a, into = -(ux * nx + uz * nz);
    if (a > 0.3f) {                                         /* turns around the trunk */
        float d = (nz * ux - nx * uz) * out / (s * sinf(a)), c = cosf(d), q = sinf(d), x = b->tx, v = b->tvx;
        b->tx = x * c - b->tz * q;  b->tz = x * q + b->tz * c;
        b->tvx = v * c - b->tvz * q; b->tvz = v * q + b->tvz * c;
    }
    float w = b->tvx * ux + b->tvz * uz, r = s * fmaxf(0, cosf(a)) * into;
    if (w > 0 && into > 0.1f && w * r > 1.5f) { b->tvx *= 1.5f / (w * r); b->tvz *= 1.5f / (w * r); }
    return into > 0.1f && pen > 0.12f;
}

static int limpCollide(Body *b, float h) {
    int held = 0;
    for (int k = 0; k < nPoints(b); k++) {
        float p[3];
        Hit o[MAXHIT];
        limpPoint(b, k, p);
        int n = solids(p, k == NPT - 1 && !b->quad ? 0.1f * b->h : 0.1f, b->x, b->z, o);   /* head and horns are wider */
        for (int i = 0; i < n; i++) {
            if (o[i].over > -0.25f && (k > NPT / 2 || b->quad)) { held |= !b->quad; continue; }   /* falls onto it torso first: tombstone, boulder */
            held |= limpPush(b, k, o[i].nx, o[i].nz, o[i].pen, h);
        }
    }
    return held;
}

void bodyWorld(const Body *b, const float l[3], float out[3]) {
    float c = cosf(b->face), s = sinf(b->face), x = l[0] * c + l[2] * s, z = -l[0] * s + l[2] * c, y = l[1];
    float a = len2(b->tx, b->tz);
    if (a > 1e-3f) {                                        /* rotates around the feet towards (tx,tz) */
        float ux = b->tx / a, uz = b->tz / a, ca = cosf(a), sa = sinf(a), u = x * ux + z * uz, v = u * ca + y * sa;
        y = y * ca - u * sa;
        x += ux * (v - u); z += uz * (v - u);
    }
    out[0] = b->x + x; out[1] = b->y + y; out[2] = b->z + z;
}

/* limp arms: elbow and hand are two weights tied to the shoulder and to each other;
 * they hit ground, trunks, walls, bodies and whoever walks into them */
#define HANDR 0.07f
static float legsR(const Body *b) { return 0.7f * b->r; }    /* leg footprint of a living one */

static void shoulder(const Body *b, int i, float p[3]) {
    float l[3] = {i ? -b->shx : b->shx, b->shy, 0};
    bodyWorld(b, l, p);
    p[1] += lift(b);
}

void bodyLimbs(Body *b, float arm, float fore, float shx, float shy, float face) {
    b->arm = arm; b->fore = fore; b->shx = shx; b->shy = shy; b->face = face;
    for (int i = 0; i < 2; i++) {                           /* starts from the arms stretched forward it had when alive */
        float x = i ? -shx : shx, l[3] = {x, shy - arm * 0.36f, arm * 0.93f}, n[3] = {x, shy + 0.93f, 0.36f}, s[3] = {x, shy, 0}, o[3];
        bodyWorld(b, l, b->elb[i]);
        l[1] -= fore * 0.36f; l[2] += fore * 0.93f;
        bodyWorld(b, l, b->hand[i]);
        bodyWorld(b, n, b->pole[i]); bodyWorld(b, s, o);
        for (int k = 0; k < 3; k++) b->pole[i][k] -= o[k];
        b->ev[i][0] = b->hv[i][0] = b->vx; b->ev[i][1] = b->hv[i][1] = 0; b->ev[i][2] = b->hv[i][2] = b->vz;
    }
}

/* limp bodies of this step: you walk over them */
static Body *dead[MAXMON];
static int nDead;

/* smooth hump over segment p-q of radius rad: peak at the center, fades out at rad + w */
static void bump(float x, float z, float y, const float p[3], const float q[3], float rad, float w, float *f) {
    float dx = q[0] - p[0], dz = q[2] - p[2];
    float t = fminf(1, fmaxf(0, ((x - p[0]) * dx + (z - p[2]) * dz) / fmaxf(dx * dx + dz * dz, 1e-6f)));
    float l = len2(x - p[0] - dx * t, z - p[2] - dz * t) / (rad + w), top = p[1] + (q[1] - p[1]) * t + rad;
    if (l >= 1 || top > y + STEPOVER) return;
    float g = groundH(x, z);
    if (top > g) *f = fmaxf(*f, g + (top - g) * (1 - l * l));
}

float corpseTop(float x, float z, float y) {
    float f = -1e9f;
    for (int i = 0; i < nDead; i++) {
        const Body *d = dead[i];
        if (d->limp != LIMP_FALL || len2(d->x - x, d->z - z) > d->h + 1.5f) continue;
        float p[3], q[3], up = lift(d);
        limpPoint(d, 0, p); limpPoint(d, NPT - 1, q);
        p[1] += up; q[1] += up;
        bump(x, z, y, p, q, thick(d), 0.25f, &f);
        for (int k = 0; k < 2 && d->arm > 0; k++) {
            shoulder(d, k, p);
            bump(x, z, y, p, d->elb[k], HANDR, 0.15f, &f);
            bump(x, z, y, d->elb[k], d->hand[k], HANDR, 0.15f, &f);
        }
    }
    return f;
}

/* parts sticking out from a corpse's axis: shoulders, head, horns */
#define NBLOB 5
static int blobs(const Body *b, float p[NBLOB][3], float r[NBLOB]) {
    int n = 0;
    for (int i = 0; i < 2 && b->arm > 0; i++) { shoulder(b, i, p[n]); r[n++] = 0.06f * b->h; }
    if (b->headR > 0) { bodyWorld(b, b->head, p[n]); p[n][1] += lift(b); r[n++] = b->headR; }
    for (int i = 0; i < 2 && b->horn[1] > 0; i++) {
        float l[3] = {i ? -b->horn[0] : b->horn[0], b->horn[1], b->horn[2]};
        bodyWorld(b, l, p[n]); p[n][1] += lift(b); r[n++] = 0.07f;
    }
    return n;
}

/* protrusion (p) of radius r against another corpse, axis or protrusions: accumulates the way out in (c); side by side they move apart. 1 = rests on it */
static int blobPair(Body *b, Body *t, const float p[3], float r, float h, float c[3]) {
    int rests = 0;
    float o[NBLOB][3], or[NBLOB];
    if (len2(b->x - t->x, b->z - t->z) > b->h + t->h + 1) return 0;
    int n = blobs(t, o, or);
    for (int k = 0; k <= n; k++) {
        float d[3], q[3] = {p[0], p[1] - lift(t), p[2]}, min = r + (k ? or[k - 1] : thick(t)), l;
        if (k) {
            for (int i = 0; i < 3; i++) d[i] = p[i] - o[k - 1][i];
            l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        } else l = toAxis(t, q, d);
        float pen = min - l, f = len2(d[0], d[2]);
        if (pen <= 0 || l < 1e-3f) continue;
        for (int i = 0; i < 3; i++) c[i] += d[i] / l * pen * 0.5f;
        if (d[1] > 0.6f * l) { rests |= pen > 0.04f; continue; }
        if (f < 1e-3f) continue;
        float out = fminf(pen, h) / (f * (b->mass + t->mass));
        b->x += d[0] * out * t->mass; b->z += d[2] * out * t->mass;
        t->x -= d[0] * out * b->mass; t->z -= d[2] * out * b->mass;
    }
    return rests;
}

/* shoulders, head and horns hit trunks, walls and other corpses; the body rolls until shoulders and horns are not underground */
static int limpBlobs(Body *b, float h) {
    float p[NBLOB][3], r[NBLOB], d[NBLOB][3], dr[NBLOB];
    int held = 0, n = blobs(b, p, r), sh = b->arm > 0 ? 2 : 0;
    for (int i = 0; i < n; i++) {
        float c[3] = {0, 0, 0}, low = 0;
        Hit o[MAXHIT];
        blobs(b, p, r);                                     /* the previous one may have moved the body */
        int m = solids(p[i], i < sh ? 0.1f : r[i], b->x, b->z, o);
        for (int k = 0; k < m; k++) {
            if (o[k].over > -0.2f) continue;                /* above the top: the torso handles it */
            held |= limpPush(b, i < sh ? NPT / 2 + 1 : NPT - 1, o[k].nx, o[k].nz, o[k].pen, h);
            c[0] += o[k].nx * o[k].pen; c[2] += o[k].nz * o[k].pen;
        }
        if (i != sh) low = groundH(p[i][0], p[i][2]) + (i < sh ? 0.1f : 0) - p[i][1];      /* the neck holds the head */
        c[1] = fmaxf(0, low);
        for (int k = 0; k < nDead; k++) if (dead[k] != b && blobPair(b, dead[k], p[i], r[i], h, c)) held |= 2;
        if (b->quad || (c[0] == 0 && c[1] == 0 && c[2] == 0)) continue;
        b->face += 0.01f;
        blobs(b, d, dr);
        b->face -= 0.01f;
        blobs(b, p, r);
        for (int k = 0; k < 3; k++) d[i][k] = (d[i][k] - p[i][k]) / 0.01f;
        float s = dot3(c, d[i]) / fmaxf(dot3(d[i], d[i]), 0.1f);
        if (i < sh && low > 0 && fabsf(d[i][1]) < 0.15f) s = copysignf(1, d[i][1]);        /* balanced on its side: falls one way */
        b->face += fmaxf(-4 * h, fminf(4 * h, s));
    }
    return held;
}

/* how far to move an arm point out of what it touches; 1 = touching */
static int limbHit(const Body *b, const float q[3], const float sh[3], Body **all, int n, float h, float c[3]) {
    Hit o[MAXHIT];
    float d[3];
    int m = solids(q, HANDR, sh[0], sh[2], o);
    c[0] = c[1] = c[2] = 0;
    for (int k = 0; k < m; k++) {
        if (o[k].over > -0.2f) c[1] = fmaxf(c[1], -o[k].over);
        else { c[0] += o[k].nx * o[k].pen; c[2] += o[k].nz * o[k].pen; }
    }
    c[1] = fmaxf(c[1], groundH(q[0], q[2]) + HANDR - q[1]);
    for (int j = 0; j < n; j++) {                           /* its own torso too */
        const Body *t = all[j];
        if (t->limp == LIMP_TUMBLE || t->mode == BODY_GHOST) continue;
        if (!t->limp) {                                     /* a living one: its legs brush the arm aside */
            float dx = q[0] - t->x, dz = q[2] - t->z, l = len2(dx, dz), min = legsR(t) + HANDR;
            if (l >= min || l < 1e-3f || q[1] < t->y - 0.02f || q[1] > t->y + t->h) continue;
            float out = fminf(min - l, 6 * h) / l;
            c[0] += dx * out; c[2] += dz * out;
            continue;
        }
        if (t != b && len2(q[0] - t->x, q[2] - t->z) > t->h + 1) continue;
        float min = thick(t) + HANDR, l = toAxis(t, q, d);
        if (l < min && l > 1e-3f) for (int k = 0; k < 3; k++) c[k] += d[k] / l * (min - l);
        if (t->headR <= 0) continue;
        bodyWorld(t, t->head, d);
        d[1] += lift(t);
        for (int k = 0; k < 3; k++) d[k] = q[k] - d[k];
        l = sqrtf(dot3(d, d)); min = t->headR + HANDR;
        if (l < min && l > 1e-3f) for (int k = 0; k < 3; k++) c[k] += d[k] / l * (min - l);
    }
    for (int k = 0; k < 3; k++) c[k] = fmaxf(-0.1f, fminf(0.1f, c[k]));
    return c[0] != 0 || c[1] != 0 || c[2] != 0;
}

/* bring (p) to distance len from (a); if (a) is free each moves half */
static void link(float a[3], float p[3], float len, int both) {
    float d[3], l = 0;
    for (int k = 0; k < 3; k++) { d[k] = p[k] - a[k]; l += d[k] * d[k]; }
    l = sqrtf(fmaxf(l, 1e-8f));
    for (int k = 0; k < 3; k++) {
        float m = d[k] * (len / l - 1);
        if (both) { a[k] -= m * 0.5f; m *= 0.5f; }
        p[k] += m;
    }
}

static void unit(float a[3]) { float l = sqrtf(fmaxf(dot3(a, a), 1e-12f)); for (int k = 0; k < 3; k++) a[k] /= l; }

/* the elbow bends one way only, up to 140 degrees; the arm can rotate on itself */
static void hinge(Body *b, int i, const float sh[3], float h) {
    float u[3], w[3], s[3], *e = b->elb[i], *p = b->hand[i], *n = b->pole[i];
    for (int k = 0; k < 3; k++) { u[k] = e[k] - sh[k]; w[k] = p[k] - e[k]; }
    unit(u); unit(w);
    float t = dot3(n, u);
    for (int k = 0; k < 3; k++) n[k] -= u[k] * t;
    unit(n);
    float f = dot3(w, n), c = dot3(w, u), side;
    if (f < 0) for (int k = 0; k < 3; k++) w[k] -= n[k] * f;                /* not the other way: stays straight */
    if (c < -0.77f) for (int k = 0; k < 3; k++) w[k] += u[k] * (-0.77f - c);
    unit(w);
    for (int k = 0; k < 3; k++) p[k] = e[k] + w[k] * b->fore;
    f = fmaxf(0, f); c = dot3(w, u);
    for (int k = 0; k < 3; k++) s[k] = w[k] - u[k] * c - n[k] * f;          /* out of plane: the humerus rotates */
    side = fminf(1, 15 * h);
    for (int k = 0; k < 3; k++) n[k] += s[k] * side;
    unit(n);
}

static void swingArms(Body *b, Body **all, int n, float h) {
    for (int i = 0; i < 2; i++) {
        float sh[3], mid[3], c[3], was[2][3], old[2][3], *p[2] = {b->elb[i], b->hand[i]}, *v[2] = {b->ev[i], b->hv[i]};
        int touch[2];
        shoulder(b, i, sh);
        for (int j = 0; j < 2; j++) {
            memcpy(was[j], p[j], sizeof(was[j])); memcpy(old[j], v[j], sizeof(old[j]));
            v[j][1] -= GRAV * h;
            for (int k = 0; k < 3; k++) p[j][k] += v[j][k] * h;
        }
        for (int j = 0; j < 2; j++) {
            touch[j] = limbHit(b, p[j], sh, all, n, h, c);
            for (int k = 0; k < 3; k++) p[j][k] += c[k];
        }
        for (int k = 0; k < 3; k++) mid[k] = (p[0][k] + p[1][k]) * 0.5f;    /* middle of the forearm */
        if (limbHit(b, mid, sh, all, n, h, c)) {
            touch[0] = touch[1] = 1;
            for (int k = 0; k < 3; k++) { p[0][k] += c[k]; p[1][k] += c[k]; }
        }
        for (int k = 0; k < 4; k++) { link(sh, p[0], b->arm, 0); link(p[0], p[1], b->fore, 1); }
        link(sh, p[0], b->arm, 0);                          /* bones do not stretch */
        hinge(b, i, sh, h);
        for (int j = 0; j < 2; j++) {
            float s = 0;
            for (int k = 0; k < 3; k++) { v[j][k] = (p[j][k] - was[j][k]) / h * (1 - (touch[j] ? 12 : 1.5f) * h); s += v[j][k] * v[j][k]; }
            /* touching and bounced back: it stops, or it would tremble between two supports */
            float m = touch[j] && dot3(v[j], old[j]) < 0 ? 0 : s > 64 ? 8 / sqrtf(s) : 1;
            for (int k = 0; k < 3; k++) v[j][k] *= m;
        }
    }
}

/* dead flyer: settles on bodies or slides off them */
static void tumblePair(Body *t, Body *o, float h) {
    float p[3] = {t->x, t->y, t->z}, d[3], min;
    if (o->limp == LIMP_TUMBLE) {
        d[0] = t->x - o->x; d[1] = t->y - o->y; d[2] = t->z - o->z;
        min = 0.4f;
        if (fabsf(d[1]) > 0.3f) return;
    } else {
        toAxis(o, p, d);
        min = thick(o) + 0.1f;
        if (d[1] < -min) return;
    }
    float l = len2(d[0], d[2]);
    if (l >= min) return;
    if (o->limp != LIMP_TUMBLE && d[1] > 0) { t->perch = fmaxf(t->perch, t->y - d[1] + sqrtf(min * min - l * l)); return; }
    if (l < 1e-3f) { d[0] = 1; d[2] = 0; l = 1; }
    float out = fminf(min - l, 2 * h) / l;
    t->x += d[0] * out; t->z += d[2] * out;
    if (o->limp == LIMP_TUMBLE) { o->x -= d[0] * out; o->z -= d[2] * out; }
}

/* two corpses: the upper one rests, side by side they move apart */
static void limpPair(Body *a, Body *b, float h) {
    float min = thick(a) + thick(b);
    if (len2(a->x - b->x, a->z - b->z) > a->h + b->h + 2) return;
    for (int i = 0; i < nPoints(a); i++)
        for (int j = 0; j < nPoints(b); j++) {
            float p[3], q[3];
            limpPoint(a, i, p); limpPoint(b, j, q);
            float dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d >= min) continue;
            if (fabsf(dy) > 0.6f * d && (dy > 0 ? j : i) > NPT / 2) {        /* falls onto it torso first */
                if (dy > 0) b->held |= 2; else a->held |= 2;
                continue;
            }
            float l = len2(dx, dz);
            if (l < 1e-3f) { dx = 1; dz = 0; l = 1; }
            float out = fminf(min - d, h) / (l * (a->mass + b->mass));
            a->x -= dx * out * b->mass; a->z -= dz * out * b->mass;
            b->x += dx * out * a->mass; b->z += dz * out * a->mass;
        }
}

/* a piece of corpse too high to step over (leaning body, stuck arm) stops walkers */
static void block(Body *live, float x, float y, float z, float rad, float give, float h) {
    float dx = live->x - x, dz = live->z - z, l = len2(dx, dz), pen = legsR(live) + rad - give - l;
    if (pen > 0 && l > 1e-3f && y + rad > live->y + STEPOVER && y - rad < live->y + live->h) contact(live, dx / l, dz / l, pen, h);
}

/* whoever walks on a body stumbles: slows down */
static void trample(Body *live, const Body *corpse, float h) {
    if (live->mode != BODY_WALK) return;
    for (int k = 0; k < NPT; k++) {
        float p[3];
        limpPoint(corpse, k, p);
        block(live, p[0], p[1], p[2], thick(corpse), 0, h);
    }
    for (int k = 0; k < 6 && corpse->arm > 0; k++) {          /* a free arm gives way: it counts only if it stays inside the legs */
        const float *e = corpse->elb[k & 1], *q = corpse->hand[k & 1];
        float w = (k / 2) * 0.5f;
        block(live, e[0] + (q[0] - e[0]) * w, e[1] + (q[1] - e[1]) * w, e[2] + (q[2] - e[2]) * w, HANDR, 0.08f, h);
    }
    for (int k = 0; k < nPoints(corpse) && live->ground; k++) {
        float p[3];
        limpPoint(corpse, k, p);
        if (len2(p[0] - live->x, p[2] - live->z) < thick(corpse) + 0.15f && p[1] - live->y < 0.6f) { live->slowed = 1; return; }
    }
    for (int k = 0; k < 6 && corpse->arm > 0 && live->ground; k++) {          /* or an arm against the feet */
        const float *e = corpse->elb[k & 1], *q = corpse->hand[k & 1];
        float w = (k / 2) * 0.5f, x = e[0] + (q[0] - e[0]) * w - live->x, y = e[1] + (q[1] - e[1]) * w - live->y, z = e[2] + (q[2] - e[2]) * w - live->z;
        if (fabsf(y) < 0.6f && x * live->wx + z * live->wz > 0 && len2(x, z) < legsR(live) + HANDR + 0.03f) { live->slowed = 1; return; }
    }
}

/* collision between two bodies, almost completely inelastic */
static void collidePair(Body *a, Body *b) {
    float dx = b->x - a->x, dz = b->z - a->z, d = len2(dx, dz), min = a->r + b->r;
    if (d >= min || a->y > b->y + b->h || b->y > a->y + a->h) return;
    if (d < 1e-3f) { dx = 1; dz = 0; d = 1; }
    dx /= d; dz /= d;
    float ia = 1 / a->mass, ib = 1 / b->mass, push = fminf(min - d, 0.03f) / (ia + ib);
    a->x -= dx * push * ia; a->z -= dz * push * ia;
    b->x += dx * push * ib; b->z += dz * push * ib;
    float vn = (b->vx - a->vx) * dx + (b->vz - a->vz) * dz;
    if (vn >= 0) return;
    float J = -1.1f * vn / (ia + ib);
    a->vx -= dx * J * ia; a->vz -= dz * J * ia;
    b->vx += dx * J * ib; b->vz += dz * J * ib;
}

static void lean(Body *b, float h) {
    if (b->limp == LIMP_TUMBLE) {
        if (b->ground) {
            float gx, gz;
            gradient(b, &gx, &gz);
            b->tvx += ((-atanf(gx) - b->tx) * 90 - b->tvx * 16) * h;
            b->tvz += ((-atanf(gz) - b->tz) * 90 - b->tvz * 16) * h;
        }
        b->tx += b->tvx * h; b->tz += b->tvz * h;
        return;
    }
    if (b->limp) {                                          /* dead: inverted pendulum */
        if (b->quad) {                                      /* sideways only: the rest of the lean fades away */
            float s = b->tx * b->sx + b->tz * b->sz, v = b->tvx * b->sx + b->tvz * b->sz, k = 1 - 8 * h;
            b->tx = b->sx * s + (b->tx - b->sx * s) * k; b->tz = b->sz * s + (b->tz - b->sz * s) * k;
            b->tvx = b->sx * v; b->tvz = b->sz * v;
        }
        float a = len2(b->tx, b->tz);
        if (a < 1e-3f) { b->tx = 1e-3f; a = 1e-3f; }
        float ux = b->tx / a, uz = b->tz / a, gx, gz;
        gradient(b, &gx, &gz);
        float flat = 1.54f - atanf(gx * ux + gz * uz);      /* lying along the slope */
        float px = b->tx, pz = b->tz;
        float k = 1.5f * GRAV / b->h * sinf(a) * h;
        b->tvx += ux * k; b->tvz += uz * k;
        b->tx += b->tvx * h; b->tz += b->tvz * h;
        if (!b->quad && b->held) {                          /* resting: goes no lower */
            b->tx = px; b->tz = pz; b->tvx *= -0.2f; b->tvz *= -0.2f;
            if (b->held == 2 && a < 1.25f) {                /* standing against a corpse: the feet slip away and it gives in */
                b->x -= ux * cosf(a) * h; b->z -= uz * cosf(a) * h;
                b->tx += ux * 0.5f * h; b->tz += uz * 0.5f * h;
            }
        }
        b->held = limpCollide(b, h);
        b->held |= limpBlobs(b, h);
        a = len2(b->tx, b->tz);
        ux = b->tx / a; uz = b->tz / a;
        if (a > flat) {
            float v = b->tvx * ux + b->tvz * uz;
            b->tx = ux * flat; b->tz = uz * flat;
            v = v > 1 ? -0.2f * v : 0;
            b->tvx = ux * v; b->tvz = uz * v;
        }
        return;
    }
    /* when balanced you lean towards the acceleration; lightly damped spring = staggering */
    float q = b->mode == BODY_FLY ? 0.8f : 0.45f, m = b->mode == BODY_FLY ? 0.8f : 0.3f;
    float wx = q * b->ax / GRAV, wz = q * b->az / GRAV, a = len2(wx, wz);
    if (a > m) { wx *= m / a; wz *= m / a; }
    if (b->quad && b->ground) {                             /* four legs: body parallel to the ground */
        float gx, gz;
        gradient(b, &gx, &gz);
        wx -= atanf(gx); wz -= atanf(gz);
    }
    b->tvx += ((wx - b->tx) * 60 - b->tvx * 9) * h;
    b->tvz += ((wz - b->tz) * 60 - b->tvz * 9) * h;
    b->tx += b->tvx * h; b->tz += b->tvz * h;
}

void bodyPush(Body *b, float jx, float jz) {
    b->vx += jx / b->mass; b->vz += jz / b->mass;
    /* the blow hits the torso: makes it rotate too */
    float kx = 0.5f * jx / b->mass / b->h, kz = 0.5f * jz / b->mass / b->h;
    float k = len2(kx, kz), s = k > 2.5f ? 2.5f / k : 1;
    b->tvx += kx * s; b->tvz += kz * s;
}

/* advance all bodies together in small steps: same result at any fps */
void physicsStep(Body **b, int n, float dt) {
    int steps = (int)ceilf(dt / STEP);
    nDead = 0;
    for (int i = 0; i < n; i++) if (b[i]->limp == LIMP_FALL && nDead < MAXMON) dead[nDead++] = b[i];
    for (int s = 0; s < steps; s++) {
        float h = dt / steps;
        for (int i = 0; i < n; i++) { b[i]->slowed = 0; b[i]->perch = -1e9f; }
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++) {
                Body *p = b[i], *q = b[j];
                if (p->mode == BODY_GHOST || q->mode == BODY_GHOST) continue;
                if (p->limp == LIMP_TUMBLE && q->limp) tumblePair(p, q, h);
                else if (q->limp == LIMP_TUMBLE && p->limp) tumblePair(q, p, h);
                else if (p->limp == LIMP_TUMBLE || q->limp == LIMP_TUMBLE) {
                    if ((p->limp ? q : p)->mode == BODY_WALK) collidePair(p, q);    /* whoever walks into it kicks it away */
                } else
                if (p->limp && q->limp) limpPair(p, q, h);
                else if (p->limp) trample(q, p, h);
                else if (q->limp) trample(p, q, h);
                else collidePair(p, q);
            }
        for (int i = 0; i < n; i++) { bodyStep(b[i], h); lean(b[i], h); }
        for (int i = 0; i < n; i++) if (b[i]->limp && b[i]->arm > 0) swingArms(b[i], b, n, h);
    }
}
