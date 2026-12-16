/* LEGS: gait, footing on the terrain and bending of hip, knee and ankle.
 *
 * The foot on the ground stays still in the world while the body advances, the other
 * lifts and moves forward. Each foot finds the ground height under itself;
 * the pelvis drops enough for both to reach. Local space:
 * front +Z, Y up. */
#include "forest.h"

/* world -> body local (position, lean around the feet, orientation) */
static void toLocal(const LegFrame *f, float x, float y, float z, int isDir, float o[3]) {
    if (!isDir) { x -= f->x; y -= f->y; z -= f->z; }
    float a = sqrtf(f->tx * f->tx + f->tz * f->tz);
    if (a > 1e-3f) {                                    /* inverse rotation around (tz,0,-tx) */
        float kx = f->tz / a, kz = -f->tx / a, c = cosf(a), s = -sinf(a), d = (kx * x + kz * z) * (1 - c);
        float nx = x * c - kz * y * s + kx * d, ny = y * c + (kz * x - kx * z) * s, nz = z * c + kx * y * s + kz * d;
        x = nx; y = ny; z = nz;
    }
    float c = cosf(f->face), s = sinf(f->face);
    o[0] = x * c - z * s; o[1] = y; o[2] = x * s + z * c;
}

void dirLocal(const LegFrame *f, const float w[3], float o[3]) { toLocal(f, w[0], w[1], w[2], 1, o); }

/* two bones: angles that bring the ankle to local (x,y,z) */
static void solve(const LegGeo *g, const float t[3], float pitch, float tilt, LegPose *p) {
    float dx = t[0] - g->hx, dy = t[1] - g->hy, dz = t[2] - g->hz;
    float a = hypotf(g->hy - g->ky, g->kz - g->hz), b = hypotf(g->ky - g->ay, g->az - g->kz);
    float v = sqrtf(dx * dx + dy * dy), r = hypotf(v, dz);
    p->roll = atan2f(dx, fmaxf(0.05f, -dy));
    float beta = atan2f(dz, v);
    r = fminf((a + b) * 0.998f, fmaxf(fabsf(a - b) + 0.08f, r));
    float th = beta + g->bend * acosf(fmaxf(-1, fminf(1, (a * a + r * r - b * b) / (2 * a * r))));
    float sh = beta - g->bend * acosf(fmaxf(-1, fminf(1, (b * b + r * r - a * a) / (2 * b * r))));
    /* GL rotates down towards -Z: opposite sign; the model's rest pose is removed */
    p->hip = atan2f(g->kz - g->hz, g->hy - g->ky) - th;
    float low = atan2f(g->az - g->kz, g->ky - g->ay) - sh;
    p->knee = low - p->hip;
    p->foot = fminf(0.9f, fmaxf(-0.45f, pitch - low));      /* how far an ankle bends */
    p->footRoll = tilt - p->roll;
}

/* surface under the foot: ground or corpse */
static float footing(float x, float z, float y) { return fmaxf(groundH(x, z), corpseTop(x, z, y)); }

/* Gait of n legs. phase 0 = the first touches ground; (vx,vz) = velocity in the world;
 * amt 0 still .. 1 walking. Returns how much to lower the model. */
float legsWalk(const LegFrame *f, const LegGeo *g, const LegGait *q, int n, float phase,
               float vx, float vz, float amt, LegPose *out) {
    float tgt[4][3], pit[4], rol[4], drop = 0.03f * amt, sp = hypotf(vx, vz);
    float c = cosf(f->face), s = sinf(f->face), leg = g[0].hy - g[0].ay;
    float ux = sp > 0.05f ? vx / sp : 0, uz = sp > 0.05f ? vz / sp : 0;
    float side = ux * c - uz * s;                       /* sideways the step is shorter: legs do not cross */
    float k = amt * (1 - 0.4f * fabsf(side));
    int over = corpseTop(f->x, f->z, f->gy) > groundH(f->x, f->z);      /* is stepping over a corpse */
    for (int i = 0; i < n; i++) {
        float A = q->step * q->amp[i] * k, duty = (2 * q->step * q->amp[i] + LEGROLL) / q->cycle;
        float ph = phase / 6.2831853f + q->off[i], z, lift = 0, heel = 0;
        ph -= floorf(ph);
        if (ph < duty) {
            float u = ph / duty;
            z = A * (1 - 2 * u);
            heel = fmaxf(0, (u - 0.7f) / 0.3f);         /* the heel lifts off */
        } else {
            float u = (ph - duty) / (1 - duty);
            z = A * (2 * u * u * (3 - 2 * u) - 1);
            lift = q->lift * sinf(u * 3.14159265f);
            heel = fmaxf(0, 1 - u * 2.5f);
        }
        lift *= amt; heel *= amt * (1 - fabsf(side));
        float wx = f->x + g[i].hx * c + g[i].az * s + ux * z, wz = f->z - g[i].hx * s + g[i].az * c + uz * z;
        Body foot = {.x = wx, .y = f->gy + 0.25f, .z = wz};
        int onProp;
        float y = bodyFloor(&foot, &onProp), gx = 0, gz = 0;
        int step = over || corpseTop(wx, wz, foot.y) > groundH(wx, wz);
        if (fabsf(y - f->gy) > (step ? 0.65f : 0.45f)) { y = f->gy; onProp = 1; }            /* past the edge of a boulder: hanging */
        if (!onProp) {
            gx = (footing(wx + 0.15f, wz, foot.y) - footing(wx - 0.15f, wz, foot.y)) / 0.3f;
            gz = (footing(wx, wz + 0.15f, foot.y) - footing(wx, wz - 0.15f, foot.y)) / 0.3f;
            float slope = hypotf(gx, gz);
            if (step && slope > 0.7f) { gx *= 0.7f / slope; gz *= 0.7f / slope; }       /* on a corpse the foot bends up to 35 degrees */
        }
        float nl[3];
        toLocal(f, wx, y + g[i].ay + lift + heel * 0.08f * leg, wz, 0, tgt[i]);
        toLocal(f, -gx, 1, -gz, 1, nl);
        pit[i] = atan2f(nl[2], nl[1]) + heel * 0.55f;
        rol[i] = -atan2f(nl[0], nl[1]);
        /* the pelvis drops until this leg reaches */
        float dx = tgt[i][0] - g[i].hx, dz = tgt[i][2] - g[i].hz;
        float L = 0.995f * (hypotf(g[i].hy - g[i].ky, g[i].kz - g[i].hz) + hypotf(g[i].ky - g[i].ay, g[i].az - g[i].kz));
        float reach = sqrtf(fmaxf(0.1f * L * L, L * L - dx * dx - dz * dz));
        drop = fmaxf(drop, g[i].hy - tgt[i][1] - reach);
    }
    drop = fminf(drop, 0.3f * leg);
    for (int i = 0; i < n; i++) {
        tgt[i][1] += drop;
        solve(&g[i], tgt[i], pit[i], rol[i], &out[i]);
    }
    return drop;
}

/* legs without ground: ankle moved by (dy, dz) from the rest pose */
void legsLoose(const LegGeo *g, int n, float dy, float dz, LegPose *out) {
    for (int i = 0; i < n; i++) {
        float t[3] = {g[i].hx, g[i].ay + dy, g[i].az + dz * (i & 1 ? 1 : 0.6f)};
        solve(&g[i], t, 0, 0, &out[i]);
    }
}

/* airborne in the pounce: front paws stretched forward, hind paws pushed back,
 * slightly tucked (dy) */
void legsReach(const LegGeo *g, int n, float dy, float dz, LegPose *out) {
    for (int i = 0; i < n; i++) {
        float t[3] = {g[i].hx, g[i].ay + dy, g[i].az + (g[i].hz > 0 ? dz : -dz)};
        solve(&g[i], t, 0, 0, &out[i]);
    }
}

void legsBlend(LegPose *a, const LegPose *b, int n, float k) {
    float *x = (float *)a;
    const float *y = (const float *)b;
    for (int i = 0; i < n * (int)(sizeof(LegPose) / sizeof(float)); i++) x[i] += (y[i] - x[i]) * k;
}

/* rotates around a joint; d = +1 model with front +Z, -1 with front -Z */
static void joint(float x, float y, float z, float pitch, float roll, int d) {
    gfxTranslatef(d * x, y, d * z);
    gfxRotatef(d * roll * 57.29578f, 0, 0, 1);
    gfxRotatef(d * pitch * 57.29578f, 1, 0, 0);
    gfxTranslatef(-d * x, -y, -d * z);
}
void legHip(const LegGeo *g, const LegPose *p, int d)   { joint(g->hx, g->hy, g->hz, p->hip, p->roll, d); }
void legKnee(const LegGeo *g, const LegPose *p, int d)  { joint(g->hx, g->ky, g->kz, p->knee, 0, d); }
void legAnkle(const LegGeo *g, const LegPose *p, int d) { joint(g->hx, g->ay, g->az, p->foot, p->footRoll, d); }
