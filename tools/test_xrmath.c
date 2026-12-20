/* The headset's signs and axes, checked on the desktop (src/xrmath.h): a wrong one only shows up on the device. */
#include "../src/xrmath.h"
#include <assert.h>
#include <stdio.h>

#define NEAR(a, b) (fabsf((a) - (b)) < 1e-4f)
static const float PI = 3.14159265f;

static void quat(float ax, float ay, float az, float deg, float q[4]) {      /* rotation by deg around an axis */
    float h = deg * PI / 360, s = sinf(h), n = sqrtf(ax * ax + ay * ay + az * az);
    q[0] = ax / n * s; q[1] = ay / n * s; q[2] = az / n * s; q[3] = cosf(h);
}

int main(void) {
    float q[4], yaw, pitch;
    quat(0, 1, 0, 0.0001f, q);
    qYawPitch(q[0], q[1], q[2], q[3], &yaw, &pitch);
    assert(NEAR(yaw, 0) && NEAR(pitch, 0));                           /* straight ahead */
    quat(0, 1, 0, 90, q);                                             /* turned left */
    qYawPitch(q[0], q[1], q[2], q[3], &yaw, &pitch);
    assert(NEAR(yaw, PI / 2) && NEAR(pitch, 0));
    quat(1, 0, 0, 30, q);                                             /* head tipped up: the game's pitch is negative */
    qYawPitch(q[0], q[1], q[2], q[3], &yaw, &pitch);
    assert(NEAR(yaw, 0) && NEAR(pitch, -30 * PI / 180));
    quat(1, 0, 0, -30, q);
    qYawPitch(q[0], q[1], q[2], q[3], &yaw, &pitch);
    assert(NEAR(pitch, 30 * PI / 180));                               /* looking down */

    /* the game's own heading: forward is (-sin yaw, -cos yaw); the stick forward with the left controller pointing left */
    float fwd = 1, strafe = 0;
    moveRelative(PI / 2, &fwd, &strafe);
    float dx = fwd * -sinf(0) + strafe * cosf(0), dz = fwd * -cosf(0) + strafe * -sinf(0);   /* head yaw 0 */
    assert(NEAR(dx, -1) && NEAR(dz, 0));                              /* moves to the left, where the hand points */
    fwd = 0; strafe = 1; moveRelative(PI / 2, &fwd, &strafe);         /* right stick: forward of the hand's right = ahead */
    assert(NEAR(fwd, 1) && NEAR(strafe, 0));
    fwd = 1; strafe = 0; moveRelative(0, &fwd, &strafe);
    assert(NEAR(fwd, 1) && NEAR(strafe, 0));                          /* hand where the head looks: nothing changes */

    /* a controller held 0.3 m to the right and 0.4 m ahead of an unmoved head, seen by that head */
    float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, pm[16], out[16], pos[3] = {0.3f, -0.2f, -0.4f};
    poseMatrix(0, 0, 0, 1, pos, pm);
    mul4(id, pm, out);
    assert(NEAR(out[12], 0.3f) && NEAR(out[13], -0.2f) && NEAR(out[14], -0.4f) && NEAR(out[0], 1) && NEAR(out[10], 1));
    float view[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -0.1f, 0, 0, 1};     /* the eye 0.1 m to the right of the origin */
    mul4(view, pm, out);
    assert(NEAR(out[12], 0.2f));

    /* the crosshair: a point straight ahead of the body is straight ahead of the eye, whichever way the body is turned */
    float p[3], eye[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    worldToEye(eye, 0, 0, 0, -5, p);
    assert(NEAR(p[0], 0) && NEAR(p[1], 0) && NEAR(p[2], -5));
    worldToEye(eye, PI / 2, -5, 0, 0, p);                              /* body turned left: its forward is world -x */
    assert(NEAR(p[0], 0) && NEAR(p[2], -5));
    worldToEye(eye, PI / 2, 0, 0, -5, p);                              /* ... so world -z is now on its right */
    assert(NEAR(p[0], 5) && NEAR(p[2], 0));
    /* two views from one: eye 1's space from eye 0's. Eyes 6 cm apart, looking ahead, the world point at the origin */
    float v0[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.03f, 0, 0, 1}, v1[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -0.03f, 0, 0, 1}, inv[16], d1[16];
    rigidInverse(v0, inv);
    mul4(v1, inv, d1);
    assert(NEAR(d1[12], -0.06f) && NEAR(d1[0], 1) && NEAR(d1[5], 1) && NEAR(d1[10], 1));
    float turned[16];                                                  /* the same with the head turned 90 degrees: inverse times itself is identity */
    quat(0, 1, 0, 90, q);
    float tp[3] = {0.2f, -0.1f, 0.4f}, ri[16], idn[16];
    poseMatrix(q[0], q[1], q[2], q[3], tp, turned);
    rigidInverse(turned, ri);
    mul4(turned, ri, idn);
    for (int i = 0; i < 16; i++) assert(NEAR(idn[i], i % 5 == 0 ? 1.0f : 0.0f));
    printf("xrmath: ok\n");
    return 0;
}
