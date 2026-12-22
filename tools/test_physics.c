/* Test of src/physics.c on a fake terrain: make test */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "forest.h"

static float slope, water;
static Prop prop, *nearProp;
static int wallI = -1;

int indoor;
float groundH(float x, float z) { (void)z; return slope * (x - 50); }
float waterDepth(float x, float z) { (void)x; (void)z; return water; }
int cellChar(int i, int j) { (void)j; return i == wallI ? 'C' : '.'; }
int cellWall(int i, int j) { return cellChar(i, j) != '.'; }
int propsNear(float x, float z, Prop **o) { (void)x; (void)z; if (nearProp) o[0] = nearProp; return nearProp != 0; }

static Body body(float x, float mass) {
    Body b = {0};
    b.x = x; b.z = 50; b.y = groundH(x, 50); b.mass = mass; b.r = 0.4f; b.h = 1.8f;
    b.accel = 16; b.brake = 20; b.ground = 1;
    return b;
}
static void run(Body *a, Body *b, float t, float dt) {
    Body *l[2] = {a, b};
    for (float s = 0; s < t - dt / 2; s += dt) physicsStep(l, b ? 2 : 1, dt);
}

int main(void) {
    /* starts and stops gradually, same at 30 and 144 fps */
    float end[2];
    for (int k = 0; k < 2; k++) {
        Body b = body(50, 80); b.wx = 5.4f;
        float dt = k ? 1 / 144.0f : 1 / 30.0f;
        run(&b, 0, 0.1f, dt); assert(b.vx > 1 && b.vx < 2.5f);
        run(&b, 0, 1, dt);    assert(fabsf(b.vx - 5.4f) < 0.05f);
        float x = b.x; b.wx = 0;
        run(&b, 0, 1, dt);    assert(fabsf(b.vx) < 0.01f && b.x - x > 0.5f && b.x - x < 1.2f);
        end[k] = b.x;
    }
    assert(fabsf(end[0] - end[1]) < 0.15f);

    /* slower uphill, faster downhill, standing still on a slope does not slide */
    slope = 0.4f;
    Body u = body(50, 80), d = u, s = u;
    u.wx = 5; d.wx = -5;
    run(&u, 0, 1, 1 / 60.0f); run(&d, 0, 1, 1 / 60.0f); run(&s, 0, 2, 1 / 60.0f);
    assert(u.vx > 2 && u.vx < 3.5f && d.vx < -5.1f && fabsf(s.x - 50) < 0.01f && u.ground && d.ground);
    slope = 1.5f; Body r = body(50, 80); r.wx = 5;          /* too steep: slides down */
    run(&r, 0, 1, 1 / 60.0f); assert(r.x < 49);
    slope = 0;

    /* jump: 0.9 m, then lands */
    Body j = body(50, 80); j.vy = 4.2f; j.ground = 0;
    float top = 0;
    for (int i = 0; i < 120; i++) { run(&j, 0, 1 / 60.0f, 1 / 60.0f); top = fmaxf(top, j.y); }
    assert(top > 0.8f && top < 0.95f && j.ground && j.y == 0 && j.land > 4);

    /* wall: stops at one radius, slides sideways, even at 10 fps while running */
    wallI = 14; Body w = body(50, 80); w.wx = 8; w.wz = 3;
    run(&w, 0, 2, 0.1f); assert(w.x < 55.61f && w.x > 55.5f && w.vz > 2.5f);
    wallI = -1;

    /* tree hit head on: goes around it; low boulder: you climb it by jumping and step off */
    prop = (Prop){.x = 53, .z = 50, .r = 0.6f, .h = 99}; nearProp = &prop;
    Body t = body(50, 80); t.wx = 5; run(&t, 0, 3, 1 / 60.0f); assert(t.x > 55);
    prop.h = 0.6f;
    Body m = body(52.9f, 80); m.y = 1; m.ground = 0;
    run(&m, 0, 1, 1 / 60.0f); assert(m.ground && fabsf(m.y - 0.6f) < 1e-3f);
    int air = 0;
    m.wx = 3;
    for (int i = 0; i < 60; i++) { run(&m, 0, 1 / 60.0f, 1 / 60.0f); air += !m.ground; }
    assert(air > 10 && m.ground && m.y == 0 && m.x > 54);
    nearProp = 0;

    /* collision: momentum conserved, the light one flies off, no penetration */
    Body a = body(50, 150), b = body(50.75f, 35);
    a.vx = 4; a.accel = a.brake = b.accel = b.brake = 0.001f;
    run(&a, &b, 1 / 60.0f, 1 / 60.0f);
    assert(fabsf(150 * a.vx + 35 * b.vx - 600) < 2 && b.vx > a.vx && a.vx > 2.5f);
    Body e = body(50, 80), f = body(50.1f, 80);
    run(&e, &f, 1, 1 / 60.0f); assert(f.x - e.x > 0.75f);

    /* water: slows whoever lands in it at speed */
    Body g = body(50, 80), n = g; g.vx = n.vx = 8; g.brake = n.brake = 1;
    run(&n, 0, 0.5f, 1 / 60.0f); water = 0.6f; run(&g, 0, 0.5f, 1 / 60.0f); water = 0;
    assert(g.vx < n.vx - 2);

    /* corpse: falls on the side of the push and stays lying; alive: straightens up */
    Body k = body(50, 70), v = k; k.limp = 1; k.brake = 6;
    bodyPush(&k, 200, 0); bodyPush(&v, 200, 0);
    run(&k, 0, 0.2f, 1 / 60.0f); assert(k.tx > 0.1f && k.tx < 1.2f);
    run(&k, 0, 3, 1 / 60.0f); run(&v, 0, 3, 1 / 60.0f);
    assert(fabsf(k.tx - 1.54f) < 0.02f && fabsf(k.vx) < 0.01f && fabsf(v.tx) < 0.01f);
    slope = 0.6f; Body q = body(50, 35); q.limp = 1; q.brake = 6; q.vx = 7;   /* pushed uphill: scrapes, does not take off */
    for (int i = 0; i < 60; i++) { run(&q, 0, 1 / 60.0f, 1 / 60.0f); assert(q.y - groundH(q.x, 50) < 0.01f); }
    slope = 0;

    /* falls towards a trunk: slides along it, does not pass through, ends up lying */
    prop = (Prop){.x = 51.2f, .z = 50, .r = 0.5f, .h = 99}; nearProp = &prop;
    for (int side = 0; side < 2; side++) {
        Body z = body(50, 70); z.h = 2.4f; z.limp = LIMP_FALL; z.brake = 6; z.z = 50 + side * 0.3f;
        bodyPush(&z, 150, 0);
        run(&z, 0, 4, 1 / 60.0f);
        float a = sqrtf(z.tx * z.tx + z.tz * z.tz), worst = 9;
        for (int k = 0; k <= 4; k++)
            worst = fminf(worst, hypotf(z.x + z.tx / a * sinf(a) * 0.6f * k - 51.2f, z.z + z.tz / a * sinf(a) * 0.6f * k - 50));
        assert(a > 1.4f && worst > 0.5f);
    }
    /* falls onto a tombstone: stays resting on it */
    prop.h = 1.15f; prop.x = 51.4f;
    Body y = body(50, 70); y.h = 2.4f; y.limp = LIMP_FALL; y.brake = 6; bodyPush(&y, 100, 0);
    run(&y, 0, 3, 1 / 60.0f); assert(y.tx > 0.6f && y.tx < 1.3f && fabsf(y.tvx) < 0.3f);
    nearProp = 0;
    /* back to the wall, wall in front: no explosion */
    wallI = 13; Body o = body(51.5f, 70); o.h = 2.4f; o.limp = LIMP_FALL; o.brake = 6; bodyPush(&o, 100, 0);
    run(&o, 0, 4, 1 / 60.0f); assert(o.x + sinf(o.tx) * 2.4f < 52.05f && o.tx > 1.4f);
    wallI = -1;
    /* two corpses on the same spot end up side by side, one on top of the other stays raised */
    Body c1 = body(50, 70), c2 = body(50, 70); c2.z = 50.1f;
    c1.h = c2.h = 2.4f; c1.limp = c2.limp = LIMP_FALL; c1.brake = c2.brake = 6; c1.tvx = c2.tvx = 1;
    run(&c1, &c2, 3, 1 / 60.0f); assert(c2.z - c1.z > 0.3f && c1.tx > 1.4f);
    Body d1 = body(50, 70), d2 = body(51.7f, 70); d1.h = d2.h = 2.4f; d1.limp = d2.limp = LIMP_FALL; d1.brake = d2.brake = 6;
    d2.z = 48.9f; d2.tz = 1.5f; d1.tvx = 1;
    run(&d1, &d2, 3, 1 / 60.0f); assert(d1.tx > 1 && d1.tx < 1.5f);
    /* you walk slower over a body */
    Body e1 = body(50.7f, 80); e1.wx = 5; run(&e1, &d2, 0.12f, 1 / 120.0f); Body e2 = body(51.3f, 80); e2.wx = 5;
    run(&e2, &d2, 0.3f, 1 / 120.0f); assert(e2.vx < 3.5f);
    /* arms: fixed length, hands never inside trunk, ground or another body; still at the end */
    prop = (Prop){.x = 51.6f, .z = 50.3f, .r = 0.5f, .h = 99}; nearProp = &prop;
    for (int v = 0; v < 8; v++) {
        Body r1 = body(50, 70); r1.h = 2.55f; r1.limp = LIMP_FALL; r1.brake = 6;
        Body r2 = body(50.9f, 70); r2.z = 48.6f; r2.h = 2.55f; r2.limp = LIMP_FALL; r2.brake = 6; r2.tz = 1.5f;
        bodyPush(&r1, 200 * cosf(v * 0.3f), 200 * sinf(v * 0.3f));
        bodyLimbs(&r1, 0.43f, 0.68f, 0.47f, 1.85f, v * 0.8f); bodyLimbs(&r2, 0.43f, 0.68f, 0.47f, 1.85f, 0);
        float dt = v & 1 ? 1 / 60.0f : 1 / 144.0f;
        for (int t = 0; t < 5 / dt; t++) {
            float was[2][3], ewas[2][3];
            memcpy(was, r1.hand, sizeof(was)); memcpy(ewas, r1.elb, sizeof(ewas));
            run(&r1, &r2, dt, dt);
            for (int i = 0; i < 2; i++) {
                float *q = r1.hand[i], *w = was[i], *e = r1.elb[i], *o = r1.pole[i], *x = ewas[i];
                float fx = q[0] - e[0], fy = q[1] - e[1], fz = q[2] - e[2];
                assert(fabsf(sqrtf(fx * fx + fy * fy + fz * fz) - 0.68f) < 1e-3f);       /* the forearm does not stretch */
                assert(fx * o[0] + fy * o[1] + fz * o[2] > -0.06f);                       /* the elbow does not bend backwards */
                assert(isfinite(q[0] + q[1] + q[2]) && hypotf(q[0] - r1.x, q[2] - r1.z) < 4);
                if (t < 4 / dt) continue;                     /* at steady state */
                float l[3] = {i ? -0.47f : 0.47f, 1.85f, 0}, sh[3];
                bodyWorld(&r1, l, sh);
                assert(hypotf(sh[0] - 51.6f, sh[2] - 50.3f) > 0.55f && sh[1] + 0.2f > 0.05f);    /* nor the shoulders */
                assert(q[1] > -0.06f && hypotf(q[0] - 51.6f, q[2] - 50.3f) > 0.45f);
                assert(e[1] > -0.06f && hypotf(e[0] - 51.6f, e[2] - 50.3f) > 0.45f);
                assert(fabsf(e[0] - x[0]) + fabsf(e[1] - x[1]) + fabsf(e[2] - x[2]) < 0.005f);
                assert(fabsf(q[0] - w[0]) + fabsf(q[1] - w[1]) + fabsf(q[2] - w[2]) < 0.005f);   /* does not tremble */
            }
        }
    }
    nearProp = 0;
    /* walking into a corpse's arm brushes it aside, slows you and you get past */
    Body h1 = body(50, 70), h2 = body(51.85f, 80);
    h1.h = 2.55f; h1.limp = LIMP_FALL; h1.brake = 6; h1.tx = 1.54f;
    bodyLimbs(&h1, 0.43f, 0.68f, 0.47f, 1.85f, 1.57f);
    h2.z = 53; run(&h1, &h2, 3, 1 / 60.0f);
    float hz = fmaxf(h1.hand[0][2], h1.hand[1][2]), slow = 9, near = 9;
    int side = h1.hand[1][2] > h1.hand[0][2];
    h2.x = h1.hand[side][0]; h2.z = hz + 1.2f; h2.wz = -3;
    for (int t = 0; t < 60; t++) {
        run(&h1, &h2, 1 / 60.0f, 1 / 60.0f);
        near = fminf(near, hypotf(h1.hand[side][0] - h2.x, h1.hand[side][2] - h2.z));
        if (t > 20) slow = fminf(slow, -h2.vz);
    }
    assert(near > 0.2f && slow < 2.2f && h2.z < hz && fabsf(h1.hand[side][2] - hz) > 0.05f);
    /* walking through a corpse against a trunk goes over it, never inside, and does not get stuck */
    prop = (Prop){.x = 52.6f, .z = 50.9f, .r = 0.3f, .h = 99}; nearProp = &prop;
    for (int v = 0; v < 40; v++) {
        Body c = body(50, 70), w = body(50.2f + (v / 2) * 0.17f, 80);
        c.h = 2.55f; c.limp = LIMP_FALL; c.brake = 6; c.tx = 0.3f;
        bodyLimbs(&c, 0.43f, 0.68f, 0.47f, 1.85f, v * 0.9f);
        float s = v & 1 ? 1 : -1;
        w.z = 50 + 3 * s; run(&c, &w, 2, 1 / 60.0f); w.wz = -5 * s;
        for (int t = 0; t < 180; t++) {
            float y = w.y;
            run(&c, &w, 1 / 60.0f, 1 / 60.0f);
            assert(fabsf(w.y - y) < 0.13f);                      /* goes up and down without jolts */
            for (int k = 0; k < 10; k++) {
                float *e = c.elb[k & 1], *q = c.hand[k & 1], f = (k / 2) * 0.25f, p[3];
                for (int j = 0; j < 3; j++) p[j] = e[j] + (q[j] - e[j]) * f;
                if (hypotf(p[0] - w.x, p[2] - w.z) < 0.08f) assert(w.y > p[1] - 0.03f || p[1] > w.y + w.h);
            }
        }
        assert(s * (w.z - 50) < -2);
    }
    nearProp = 0;
    /* two nearby corpses: at the end shoulders do not sink into each other and all is still */
    for (int v = 0; v < 60; v++) {
        Body m1 = body(50, 70), m2 = body(50 + cosf(v * 1.3f), 70), *mm[2] = {&m1, &m2};
        m2.z = 50 + sinf(v * 1.3f);
        for (int i = 0; i < 2; i++) {
            mm[i]->h = 2.55f; mm[i]->limp = LIMP_FALL; mm[i]->brake = 6;
            mm[i]->tvx = cosf(v * 2.1f + i * 1.9f) * 1.5f; mm[i]->tvz = sinf(v * 2.1f + i * 1.9f) * 1.5f;
            bodyLimbs(mm[i], 0.43f, 0.68f, 0.47f, 1.85f, v * 0.7f + i * v);
        }
        run(&m1, &m2, 5, 1 / 60.0f);
        float f1 = m1.face, x1 = m1.x, x2 = m2.x;
        run(&m1, &m2, 0.2f, 1 / 60.0f);
        assert(fabsf(m1.face - f1) + fabsf(m1.x - x1) + fabsf(m2.x - x2) < 0.01f);
        for (int i = 0; i < 4; i++) {
            float l1[3] = {i & 1 ? -0.47f : 0.47f, 1.85f, 0}, l2[3] = {i & 2 ? -0.47f : 0.47f, 1.85f, 0}, s1[3], s2[3];
            bodyWorld(&m1, l1, s1); bodyWorld(&m2, l2, s2);
            s1[0] -= s2[0]; s1[1] -= s2[1]; s1[2] -= s2[2];
            assert(sqrtf(s1[0] * s1[0] + s1[1] * s1[1] + s1[2] * s1[2]) > 0.22f);
        }
    }
    /* piles of brutes: none stays upright leaning on another, heads do not interpenetrate */
    for (int v = 0; v < 40; v++) {
        Body pb[4], *pp[4];
        for (int i = 0; i < 4; i++) {
            float g = v * 1.7f + i * 2.3f;
            pp[i] = &pb[i];
            pb[i] = body(50 + (i & 1) * 1.1f, 150); pb[i].z = 50 + (i / 2) * 1.1f;
            pb[i].h = 3.25f; pb[i].limp = LIMP_FALL; pb[i].brake = 6; pb[i].tvx = cosf(g) * 1.5f; pb[i].tvz = sinf(g) * 1.5f;
            pb[i].head[1] = 2.62f; pb[i].head[2] = 0.1f; pb[i].headR = 0.34f;
            pb[i].horn[0] = 0.39f; pb[i].horn[1] = 3.2f; pb[i].horn[2] = 0.16f;
            bodyLimbs(pp[i], 0.43f, 0.89f, 0.64f, 2.15f, g * 1.3f);
        }
        for (int t = 0; t < 360; t++) physicsStep(pp, 4, 1 / 60.0f);
        for (int i = 0; i < 4; i++) {
            assert(hypotf(pb[i].tx, pb[i].tz) > 0.9f);
            for (int j = 0; j < i; j++) {
                float q1[3], q2[3];
                bodyWorld(pp[i], pb[i].head, q1); bodyWorld(pp[j], pb[j].head, q2);
                for (int k = 0; k < 3; k++) q1[k] -= q2[k];
                assert(sqrtf(q1[0] * q1[0] + q1[1] * q1[1] + q1[2] * q1[2]) > 0.55f);
            }
        }
    }
    /* on the flank of a corpse the foot tilts, far away it stays flat */
    Body n1 = body(50, 70); n1.h = 2.55f; n1.limp = LIMP_FALL; n1.brake = 6; n1.tx = 1.5f;
    run(&n1, 0, 2, 1 / 60.0f);
    LegGeo lg[2] = {{0.1f, 1, 0, 0.56f, 0, 0.14f, 0, 1}, {-0.1f, 1, 0, 0.56f, 0, 0.14f, 0, 1}};
    LegGait gait = {0.44f, 1.78f, 0.12f, {1, 1}, {0, 0.5f}};
    float tilt[2];
    for (int i = 0; i < 2; i++) {
        float lz = i ? 45 : 49.7f;
        Body st = body(51.2f, 80); st.z = lz; run(&n1, &st, 0.5f, 1 / 60.0f);
        LegFrame fr = {st.x, st.y, lz, st.y, 0, 0, 0};
        LegPose po[2];
        legsWalk(&fr, lg, &gait, 2, 0, 0, 0, 0, po);
        tilt[i] = po[0].foot + po[0].hip + po[0].knee;       /* foot relative to the horizon */
    }
    assert(tilt[0] < -0.3f && fabsf(tilt[1]) < 0.02f);       /* the climb is ahead: toe up */
    /* dead crow: falls onto the body and stays; kicked by a walker, flies off */
    Body g1 = body(50, 70), g2 = body(51.2f, 3); g1.h = 2.55f; g1.limp = LIMP_FALL; g1.brake = 6; g1.tx = 1.5f;
    g2.y = 3; g2.ground = 0; g2.limp = LIMP_TUMBLE; g2.h = 0.4f; g2.brake = 6;
    run(&g1, &g2, 2, 1 / 60.0f); assert(g2.ground && g2.y > 0.25f && g2.y < 0.6f);
    Body k1 = body(50, 80), k2 = body(51.5f, 3); k1.wx = 5; k2.limp = LIMP_TUMBLE; k2.h = 0.4f; k2.brake = 6;
    run(&k1, &k2, 0.6f, 1 / 60.0f); assert(k2.x > 51.8f && k2.x - k1.x > 0.7f && k1.vx > 4.5f);
    assert(limpK(100) == 0 && limpK(80) == 0 && limpK(57.5f) == 0.5f && limpK(35) == 1 && limpK(0) == 1);

    puts("physics: ok");
    return 0;
}
