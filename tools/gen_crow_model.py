#!/usr/bin/env python3
"""Generates the zombie crow: assets/models/monsters/crow.obj (+ .mtl).

Anatomy of a common raven enlarged by ~20% to read it in flight:
teardrop body with deep chest, round head, strong beak with arched
culmen and nasal bristles, wings with coverts, secondaries and
"fingered" primaries, fan tail. Zombie and evil: half a stripped skull with
the empty socket, glowing red eyes, hooked beak that gapes, exposed ribs and
vertebrae, torn wings with exposed hand bones, outstretched claws.

Final model space: meters, +Y up, beak towards +Z, body at y=0.14.
Parts (pivots and animations in assets/models/monsters/crow.parts):
  c_body c_skin c_ribs c_tail c_legs c_talons   body (body animation)
  c_head c_skull c_beak c_eyes                  head (head); c_jaw lower jaw (jaw)
  c_wingL c_wingR c_wingRb                      wings (and exposed bones), rotate around the shoulder

Usage:  python3 tools/gen_crow_model.py
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_weapon_models as g  # noqa: E402
from gen_weapon_models import Obj, sweep, norm, sub, cross, dot  # noqa: E402

Y = 0.14
SHL = (0.050, Y + 0.040, 0.045)          # left shoulder


def loft(o, mat, secs, ring=20, xf=lambda p: p):
    """surface from elliptical sections along Z: secs = [(z, cy, rx, ry), ...];
    per-vertex normals from the grid (smooth)"""
    P = [[(math.cos(k * 2 * math.pi / ring) * rx, cy + math.sin(k * 2 * math.pi / ring) * ry, z)
          for k in range(ring)] for z, cy, rx, ry in secs]
    n = len(P)
    def N(i, k):
        a = sub(P[min(i + 1, n - 1)][k], P[max(i - 1, 0)][k])
        b = sub(P[i][(k + 1) % ring], P[i][(k - 1) % ring])
        v = cross(b, a)
        c = (0, secs[i][1], secs[i][0])
        if dot(v, sub(P[i][k], c)) < 0:
            v = tuple(-x for x in v)
        l = math.sqrt(dot(v, v))
        if l > 1e-12:
            return tuple(x / l for x in v)
        return (0, 0, -1) if i == 0 else (0, 0, 1)                  # pole: along the axis
    for i in range(n - 1):
        for k in range(ring):
            q = [(i, k), (i, (k + 1) % ring), (i + 1, (k + 1) % ring), (i + 1, k)]
            pts, nr = [P[a][b] for a, b in q], [N(a, b) for a, b in q]
            if dot(cross(sub(pts[1], pts[0]), sub(pts[3], pts[0])), nr[0]) < 0:
                pts.reverse(); nr.reverse()
            o.face(mat, [xf(p) for p in pts], nr, lambda p: p)


def feather(o, mat, root, d, up, length, width, lift=0.006, tip=0.35, fray=0.0, rnd=None):
    """feather: blade with curved rachis. d = direction, up = plane normal;
    full width for most of it, rounded tip (tip = share of
    narrowing), fray = edge fraying"""
    d, up = norm(d), norm(up)
    s = norm(cross(up, d))
    K = 7
    left, right, rach = [], [], []
    for j in range(K + 1):
        t = j / K
        w = width * (math.sqrt(max(0.0, 1 - ((t - (1 - tip)) / tip) ** 2)) if t > 1 - tip else 1.0)
        w *= 0.55 + 0.45 * min(1.0, t * 5)                          # narrow base
        if fray and rnd and j > 1:
            w *= 1 - fray * rnd.random()
        c = tuple(root[i] + d[i] * length * t + up[i] * lift * math.sin(math.pi * t) - up[i] * 0.25 * lift * t * t
                  for i in range(3))
        rach.append(c)
        left.append(tuple(c[i] - s[i] * w * 0.42 - up[i] * w * 0.08 for i in range(3)))   # narrow inner vane
        right.append(tuple(c[i] + s[i] * w * 0.58 - up[i] * w * 0.08 for i in range(3)))  # and camber downwards
    for j in range(K):
        for a, b in ((left, rach), (rach, right)):
            q = [a[j], b[j], b[j + 1], a[j + 1]]
            nn = norm(cross(sub(q[1], q[0]), sub(q[3], q[0])))
            if dot(nn, up) < 0:
                q.reverse(); nn = tuple(-x for x in nn)
            o.face(mat, q, [nn] * 4, lambda p: p)


def wing(o, side, rnd, bones_part=None, cur_name=None):
    m = (lambda p: p) if side > 0 else (lambda p: (-p[0], p[1], p[2]))
    up = (0, 1, 0)
    # leading edge: shoulder, elbow, wrist, hand
    arm = [SHL, (0.16, Y + 0.055, 0.075), (0.27, Y + 0.05, 0.06), (0.33, Y + 0.045, 0.045)]
    sweep(o, "feather", [m(p) for p in arm], 0.011, 8)
    def along(t):                                               # point on the wing, t 0 shoulder .. 1 hand
        i = min(2, int(t * 3)); f = t * 3 - i
        return tuple(arm[i][j] + (arm[i + 1][j] - arm[i][j]) * f for j in range(3))
    # secondaries: backwards, under the coverts
    for k in range(11):
        t = 0.08 + 0.62 * k / 10
        r = along(t)
        ang = math.radians(4 + 10 * t)
        feather(o, "feather", m((r[0], r[1] - 0.004, r[2] - 0.005)), m((math.sin(ang), -0.04, -math.cos(ang))), up,
                (0.175 + 0.02 * t) * rnd.uniform(0.7, 1.0), 0.042, fray=0.3, rnd=rnd)
    # primaries: fanned from the hand, the last 6 separated ("fingers")
    missing = {2, 6} if side > 0 else {1, 4, 7, 8, 9}            # fallen feathers; on the right the tip is just bone
    for k in range(10):
        if k in missing:
            continue
        t = k / 9
        r = along(0.72 + 0.28 * t)
        ang = math.radians(18 + 64 * t)
        L = 0.22 + 0.11 * math.sin(math.pi * min(1.0, t * 1.3)) + (0.03 if k >= 7 else 0)
        W = 0.040 if k < 4 else 0.026
        feather(o, "feather", m((r[0], r[1] - 0.006 + 0.0015 * k, r[2])), m((math.sin(ang), 0.02 * t, -math.cos(ang))),
                up, L * rnd.uniform(0.8, 1.0), W, lift=0.012, tip=0.5 if k >= 4 else 0.35, fray=0.3, rnd=rnd)
    if bones_part:                                               # bony fingers in place of the missing primaries
        o.part(bones_part)
        for k in (7, 8, 9):
            t = k / 9
            r = along(0.72 + 0.28 * t)
            ang = math.radians(18 + 64 * t)
            d = (math.sin(ang), -0.05, -math.cos(ang))
            L = 0.17 + 0.03 * (k - 7)
            sweep(o, "bone", [m(r), m(tuple(r[i] + d[i] * L * 0.55 for i in range(3))),
                              m(tuple(r[i] + d[i] * L + (0, -0.012, 0)[i] for i in range(3)))], 0.0032, 6)
        sweep(o, "bone", [m(p) for p in ((0.22, Y + 0.052, 0.066), (0.33, Y + 0.045, 0.045))], 0.006, 8)  # metacarpus
        o.part(cur_name)
    # coverts: short rows over the bases
    for row, (lo, hi, L, dy) in enumerate(((0.05, 0.95, 0.085, 0.006), (0.1, 0.9, 0.05, 0.011))):
        for k in range(12):
            t = lo + (hi - lo) * k / 11
            r = along(t)
            ang = math.radians(6 + 30 * t)
            feather(o, "feather", m((r[0], r[1] + dy, r[2] + 0.004)), m((math.sin(ang), -0.08, -math.cos(ang))), up,
                    L * rnd.uniform(0.85, 1.1), 0.034, lift=0.004)


def crow():
    rnd = random.Random(77)
    o = Obj("crow", "tools/gen_crow_model.py", "monsters")
    o.part("c_body")
    loft(o, "feather", [(-0.115, Y + 0.012, 0.0, 0.0), (-0.11, Y + 0.012, 0.02, 0.016), (-0.08, Y + 0.008, 0.045, 0.040),
                        (-0.03, Y, 0.063, 0.060), (0.02, Y - 0.006, 0.068, 0.070), (0.065, Y - 0.002, 0.060, 0.066),
                        (0.10, Y + 0.012, 0.046, 0.052), (0.13, Y + 0.026, 0.038, 0.042), (0.145, Y + 0.032, 0.0, 0.0)],
         22)
    for k in range(10):                                           # chest and flank feathers, a bit ruffled
        a = math.radians(rnd.uniform(200, 340))
        z = rnd.uniform(-0.04, 0.07)
        r = (math.cos(a) * 0.06, Y + math.sin(a) * 0.062, z)
        feather(o, "feather", r, (0, -0.25, -1), (math.cos(a), math.sin(a), 0), 0.05, 0.03, lift=0.003)
    for k in range(7):                                            # bristling throat
        a = math.radians(250 + k * 6)
        feather(o, "feather", (math.cos(a) * 0.03, Y + 0.012 + math.sin(a) * 0.02, 0.135), (0, -0.4, -1),
                (math.cos(a), math.sin(a), 0.2), 0.045, 0.012, lift=0.002)
    o.part("c_skin")                                              # plucked patches: rotten skin on the flanks
    for s_, z0, z1, h in ((-1, -0.035, 0.055, 0.036), (1, 0.0, 0.05, 0.026)):
        loft(o, "skin", [(z0, Y - 0.004, 0.0, 0.0), (z0 + 0.006, Y - 0.004, 0.064, h), ((z0 + z1) / 2, Y - 0.008, 0.07, h * 1.1),
                         (z1 - 0.006, Y - 0.008, 0.064, h), (z1, Y - 0.008, 0.0, 0.0)], 14,
             xf=lambda p, s_=s_: (s_ * (abs(p[0]) + 0.0015), p[1], p[2]) if p[0] * s_ > 0 else (s_ * (0.045 + abs(p[0]) * 0.2), p[1], p[2]))
    o.part("c_ribs")
    for s_, ks in ((-1, range(5)), (1, range(2, 5))):             # ribs piercing the skin
        for k in ks:
            z = -0.025 + k * 0.016
            sweep(o, "bone", [(s_ * 0.045, Y + 0.024, z), (s_ * 0.072, Y + 0.006, z), (s_ * 0.075, Y - 0.014, z + 0.003),
                              (s_ * 0.062, Y - 0.034, z + 0.007)], 0.003, 6)
    for k in range(6):                                            # vertebrae on the plucked back
        z = -0.06 + k * 0.022
        sweep(o, "bone", [(0, Y + 0.058 + 0.004 * math.sin(k), z - 0.007), (0, Y + 0.068, z), (0, Y + 0.058, z + 0.007)],
              0.0045, 6)
    o.part("c_head")
    loft(o, "feather", [(0.11, Y + 0.03, 0.0, 0.0), (0.115, Y + 0.03, 0.03, 0.032), (0.14, Y + 0.040, 0.040, 0.042),
                        (0.17, Y + 0.046, 0.042, 0.043), (0.195, Y + 0.046, 0.036, 0.037), (0.212, Y + 0.042, 0.024, 0.026),
                        (0.218, Y + 0.040, 0.0, 0.0)], 20)
    o.part("c_skull")                                             # right half of the head: stripped skull
    loft(o, "bone", [(0.12, Y + 0.032, 0.0, 0.0), (0.125, Y + 0.032, 0.031, 0.034), (0.145, Y + 0.041, 0.0415, 0.0435),
                     (0.17, Y + 0.047, 0.0435, 0.0445), (0.195, Y + 0.047, 0.0375, 0.0385), (0.21, Y + 0.043, 0.026, 0.028),
                     (0.215, Y + 0.041, 0.0, 0.0)], 16,
         xf=lambda p: (p[0] - 0.0012, p[1], p[2]) if p[0] < 0 else (-0.004 + p[0] * 0.1, p[1], p[2]))
    loft(o, "hole", [(-0.006, 0, 0.0, 0.0), (-0.004, 0, 0.012, 0.011), (0.004, 0, 0.012, 0.011), (0.006, 0, 0.0, 0.0)], 12,
         xf=lambda p: (-0.0395 - p[2] * 0.4, Y + 0.056 + p[1], 0.186 + p[0]))      # empty socket
    o.part("c_beak")                                              # hooked upper mandible
    loft(o, "beak", [(0.203, Y + 0.044, 0.0, 0.0), (0.205, Y + 0.044, 0.0135, 0.012), (0.228, Y + 0.043, 0.0112, 0.0105),
                     (0.252, Y + 0.040, 0.0084, 0.0088), (0.272, Y + 0.035, 0.0058, 0.0072), (0.287, Y + 0.027, 0.0034, 0.0058),
                     (0.296, Y + 0.016, 0.0018, 0.0040), (0.298, Y + 0.008, 0.0008, 0.0018), (0.298, Y + 0.004, 0.0, 0.0)], 14)
    o.part("c_jaw")                                               # lower mandible: gapes to caw
    loft(o, "beak", [(0.203, Y + 0.030, 0.0, 0.0), (0.205, Y + 0.030, 0.0120, 0.0060), (0.235, Y + 0.029, 0.0095, 0.0052),
                     (0.262, Y + 0.027, 0.0055, 0.0040), (0.280, Y + 0.025, 0.0022, 0.0022), (0.284, Y + 0.025, 0.0, 0.0)], 12)
    for s in (-1, 1):                                             # nasal bristles above the base of the beak
        for k in range(3):
            feather(o, "feather", (s * (0.004 + k * 0.004), Y + 0.054, 0.203), (0, -0.25, 1), (s * 0.3, 1, 0.2),
                    0.030 - k * 0.005, 0.008, lift=0.001)
    o.part("c_eyes")
    for s in (-1, 1):
        loft(o, "glow", [(-0.007, 0, 0.0, 0.0), (-0.006, 0, 0.005, 0.005), (0.0, 0, 0.0085, 0.0085),
                         (0.005, 0, 0.005, 0.005), (0.006, 0, 0.0, 0.0)], 10,
             xf=lambda p, s=s: (s * (0.034 + p[2] * 0.6), Y + 0.056 + p[1], 0.187 + p[0]))
    o.part("c_tail")                                              # 12 tail feathers, rounded tail
    for k in range(12):
        if k in (3, 8, 10):
            continue                                              # torn tail feathers
        t = k / 11 - 0.5
        ang = math.radians(t * 46)
        L = 0.19 - 0.035 * (2 * t) ** 2
        feather(o, "feather", (t * 0.03, Y + 0.012 + 0.002 * abs(t), -0.085), (math.sin(ang), 0.06, -math.cos(ang)),
                (0, 1, 0), L * rnd.uniform(0.75, 1.0), 0.036, lift=0.006, fray=0.35, rnd=rnd)
    for k in range(8):                                            # tail coverts
        t = k / 7 - 0.5
        feather(o, "feather", (t * 0.04, Y + 0.028, -0.07), (t * 0.5, 0.0, -1), (0, 1, 0), 0.07, 0.03, lift=0.003)
    o.part("c_legs")                                              # legs stretched forward, ready to grab
    for s_ in (-1, 1):
        sweep(o, "beak", [(s_ * 0.022, Y - 0.05, 0.0), (s_ * 0.028, Y - 0.085, 0.02), (s_ * 0.03, Y - 0.12, 0.05)],
              0.005, 6)
    o.part("c_talons")
    for s_ in (-1, 1):
        base = (s_ * 0.03, Y - 0.12, 0.05)
        for a in (-28, 0, 28, 180):                               # three toes forward, one back, hooked nails
            ra = math.radians(a)
            dx, dz = math.sin(ra), math.cos(ra)
            sweep(o, "claw", [base, (base[0] + dx * 0.022, base[1] - 0.004, base[2] + dz * 0.022),
                              (base[0] + dx * 0.038, base[1] - 0.012, base[2] + dz * 0.036),
                              (base[0] + dx * 0.044, base[1] - 0.026, base[2] + dz * 0.038)], 0.0032, 6)
    for side, nm, bp in ((1, "c_wingL", None), (-1, "c_wingR", "c_wingRb")):
        o.part(nm)
        wing(o, side, rnd, bp, nm)
    o.write()


if __name__ == "__main__":
    g.MATS.update({"feather": (0.06, 0.06, 0.07), "skin": (0.32, 0.22, 0.22), "bone": (0.70, 0.67, 0.58),
                   "beak": (0.08, 0.075, 0.075), "glow": (0.9, 0.15, 0.08), "claw": (0.2, 0.19, 0.17)})
    crow()
