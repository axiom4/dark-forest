/* The headset's geometry, with no OpenXR or GL in it so tools/test_xrmath.c can check the signs on a desktop.
 * Conventions: tracking space is OpenXR's (x right, y up, -z forward); game yaw turns left when it grows and
 * the player looks along (-sin yaw, -cos yaw); pitch grows looking down. Matrices are column-major. */
#ifndef XRMATH_H
#define XRMATH_H
#include <math.h>

/* where the orientation q = (x, y, z, w) points: forward = q * (0, 0, -1) */
static inline void qYawPitch(float x, float y, float z, float w, float *yaw, float *pitch) {
    float fx = -2 * (x * z + w * y), fy = -2 * (y * z - w * x), fz = -(1 - 2 * (x * x + y * y));
    *yaw = atan2f(-fx, -fz);
    *pitch = -asinf(fmaxf(-1, fminf(1, fy)));
}

/* the pose (orientation q, position p) as a column-major matrix */
static inline void poseMatrix(float x, float y, float z, float w, const float p[3], float *a) {
    float r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y),
                  2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
                  2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)};
    for (int i = 0; i < 16; i++) a[i] = 0;
    for (int c = 0; c < 3; c++) for (int k = 0; k < 3; k++) a[c * 4 + k] = r[k * 3 + c];
    a[12] = p[0]; a[13] = p[1]; a[14] = p[2]; a[15] = 1;
}

/* view * pose: a controller seen from an eye (view = eye <- tracking) */
static inline void mul4(const float *view, const float *a, float *out) {
    for (int c = 0; c < 4; c++) for (int k = 0; k < 4; k++) {
        float v = 0;
        for (int j = 0; j < 4; j++) v += view[j * 4 + k] * a[c * 4 + j];
        out[c * 4 + k] = v;
    }
}

/* the stick's (fwd, strafe) when the body is to move along a direction d radians to the left of where the head looks */
static inline void moveRelative(float d, float *fwd, float *strafe) {
    float c = cosf(d), s = sinf(d), f = *fwd, st = *strafe;
    *fwd = f * c + st * s; *strafe = -f * s + st * c;
}

/* a world point relative to the player (x, y, z) into eye space: the body's turn undone, then the head's pose */
static inline void worldToEye(const float *view, float bodyYaw, float x, float y, float z, float out[3]) {
    float c = cosf(bodyYaw), s = sinf(bodyYaw), x2 = x * c - z * s, z2 = x * s + z * c;
    for (int k = 0; k < 3; k++) out[k] = view[k] * x2 + view[4 + k] * y + view[8 + k] * z2 + view[12 + k];
}

/* the inverse of a rigid transform (rotation and translation only) */
static inline void rigidInverse(const float *m, float *o) {
    for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) o[c * 4 + r] = m[r * 4 + c];
    for (int r = 0; r < 3; r++) o[12 + r] = -(o[r] * m[12] + o[4 + r] * m[13] + o[8 + r] * m[14]);
    o[3] = o[7] = o[11] = 0; o[15] = 1;
}
#endif
