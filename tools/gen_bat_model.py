#!/usr/bin/env python3
"""Generates the vampire bat: assets/models/monsters/bat.obj (+ .mtl).

An oversized common vampire bat (wingspan ~1.2 m): stocky fur-covered
body, pug-like head with a nose leaf, large pointed ears, gaping mouth
with two blade fangs, glowing red eyes. Wings of taut membrane
between the forearm and four bony fingers, scalloped trailing edge, torn and
holed; clawed thumb. Short legs with hooked claws.

Final model space: meters, +Y up, muzzle towards +Z, body at y=0.14.
Parts (pivots and animations in assets/models/monsters/bat.parts):
  v_body v_legs                     body (body)
  v_head v_ears v_nose v_mouth      head (head); v_fangs fangs (head)
  v_jaw                             lower jaw with teeth (jaw)
  v_eyes v_headsock                 eyes (head, glowing) in their black sockets
  v_wingL v_wingR v_boneL v_boneR   wing membranes and bones, rotate at the shoulder

Usage:  python3 tools/gen_bat_model.py
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_weapon_models as g  # noqa: E402
from gen_weapon_models import Obj, sweep, norm, sub, cross, dot  # noqa: E402
from gen_crow_model import loft, feather, tilt  # noqa: E402

Y = 0.14
SH = (0.042, Y + 0.030, 0.035)            # left shoulder


def lerp(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def resample(pl, n):
    """n equidistant points along the polyline"""
    L = [0.0]
    for a, b in zip(pl, pl[1:]):
        L.append(L[-1] + math.dist(a, b))
    out = []
    for k in range(n):
        s = L[-1] * k / (n - 1)
        i = max(0, min(len(pl) - 2, next((j for j in range(len(L) - 1) if L[j + 1] >= s), len(pl) - 2)))
        f = (s - L[i]) / max(1e-9, L[i + 1] - L[i])
        out.append(lerp(pl[i], pl[i + 1], f))
    return out


def membrane(o, A, B, rnd, n=14, m=11, sag=0.28, droop=0.014, holes=0.0):
    """membrane between two polylines starting at the same point (the wrist):
    free edge between the tips scalloped towards the wrist, belly sagging
    downwards, tears (holes = chance of a hole near the edge)"""
    A, B = resample(A, n), resample(B, n)
    W = A[0]
    G = [[None] * (m + 1) for _ in range(n)]
    for i in range(n):
        for j in range(m + 1):
            t = j / m
            p = lerp(A[i], B[i], t)
            k = sag * math.sin(math.pi * t) * (i / (n - 1)) ** 2 * rnd.uniform(0.85, 1.15)
            p = lerp(p, W, k)
            p = (p[0], p[1] - droop * math.sin(math.pi * t) * math.sin(math.pi * i / (n - 1)), p[2])
            if 0 < i < n - 1 and 0 < j < m:                       # wrinkled skin, not a taut sheet
                p = (p[0], p[1] + rnd.uniform(-0.0025, 0.0025), p[2])
            G[i][j] = p
    grid_of = G
    torn = set()
    if holes:                                                     # tears: jagged holes towards the edge
        for _ in range(int(holes * n * m * 0.25)):
            i, j = rnd.randrange(n // 2, n - 1), rnd.randrange(1, m - 1)
            for _ in range(rnd.randrange(1, 4)):
                torn.add((i, j))
                i = max(n // 2, min(n - 2, i + rnd.choice((-1, 0, 1))))
                j = max(0, min(m - 1, j + rnd.choice((-1, 1))))
    for i in range(n - 1):
        for j in range(m):
            if (i, j) in torn:
                continue
            q = [G[i][j], G[i][j + 1], G[i + 1][j + 1], G[i + 1][j]]
            nn = cross(sub(q[1], q[0]), sub(q[3], q[0]))
            if math.sqrt(dot(nn, nn)) < 1e-12:
                nn = cross(sub(q[2], q[1]), sub(q[0], q[1]))
            if math.sqrt(dot(nn, nn)) < 1e-12:
                continue
            nn = norm(nn)
            if nn[1] < 0:
                q.reverse(); nn = tuple(-x for x in nn)
            o.face("membrane", q, [nn] * 4, lambda p: p)
    return grid_of


def wing(o, side, rnd, mem, bone, vein):
    a = tilt(SH[2])
    m = (lambda p: a(p)) if side > 0 else (lambda p: a((-p[0], p[1], p[2])))
    elbow = (0.17, Y + 0.050, -0.030)
    wrist = (0.31, Y + 0.045, 0.055)
    fingers = [                                                     # finger 2..5: knuckle, joint, tip
        [wrist, (0.42, Y + 0.040, 0.070), (0.52, Y + 0.030, 0.055)],
        [wrist, (0.45, Y + 0.035, 0.030), (0.60, Y + 0.012, -0.030)],
        [wrist, (0.40, Y + 0.025, -0.060), (0.47, Y + 0.008, -0.170)],
        [wrist, (0.33, Y + 0.020, -0.090), (0.33, Y + 0.004, -0.205)],
    ]
    body = [wrist, elbow, (0.06, Y + 0.010, -0.050), (0.045, Y - 0.020, -0.105)]
    o.part(mem)
    front = [SH, (0.16, Y + 0.052, 0.070), wrist]                  # propatagium in front of the arm
    membrane(o, [m(p) for p in (SH, elbow, wrist)], [m(p) for p in front], rnd, n=6, m=3, sag=0.0, droop=0.004)
    sheets = [membrane(o, [m(p) for p in a], [m(p) for p in b], rnd, holes=0.10) for a, b in zip(fingers, fingers[1:])]
    sheets.append(membrane(o, [m(p) for p in fingers[-1]], [m(p) for p in body], rnd, n=10, sag=0.22, holes=0.08))
    o.part(vein)                                                   # blood vessels branching from the arm, both faces
    for G in sheets:
        n, k = len(G), len(G[0]) - 1
        for j0, j1 in ((0.25, 0.1), (0.5, 0.6), (0.75, 0.9)):
            path = [G[i][min(k, max(0, round((j0 + (j1 - j0) * i / n + rnd.uniform(-0.07, 0.07)) * k)))]
                    for i in range(1, n - 2, 2)]
            for dy in (0.0022, -0.0022):
                sweep(o, "vein", [(p[0], p[1] + dy, p[2]) for p in path], 0.0019, 4)
    o.part(bone)
    sweep(o, "bone", [m(SH), m(elbow)], 0.0085, 8)                  # humerus
    sweep(o, "bone", [m(elbow), m(wrist)], 0.0065, 8)               # forearm
    for f in fingers:
        sweep(o, "bone", [m(f[0]), m(f[1])], 0.0040, 6)
        sweep(o, "bone", [m(f[1]), m(f[2])], 0.0028, 6)
        sweep(o, "bone", [m(lerp(f[1], f[0], 0.04)), m(lerp(f[1], f[2], 0.04))], 0.0050, 6)   # swollen knuckle
    thumb = [wrist, (0.325, Y + 0.055, 0.085), (0.330, Y + 0.050, 0.102)]
    sweep(o, "bone", [m(p) for p in thumb[:2]], 0.0045, 6)
    sweep(o, "claw", [m(thumb[1]), m(thumb[2]), m((0.326, Y + 0.036, 0.110))], 0.0026, 6)   # claw


def ear(o, s):
    """pointed spoon-shaped ear, turned outwards and back"""
    base = (s * 0.030, Y + 0.068, 0.118)
    up, out, fwd = norm((s * 0.45, 1.0, -0.25)), (s * 1.0, 0.0, 0.25), norm((s * -0.2, 0.15, 1.0))
    K, J = 8, 6
    G = []
    for i in range(K + 1):
        v = i / K
        w = 0.026 * math.sin(math.pi * min(1.0, 0.18 + v * 0.95)) * (1 - v) ** 0.35
        row = []
        for j in range(J + 1):
            u = j / J * 2 - 1
            cup = -0.012 * (1 - u * u) * math.sin(math.pi * min(1.0, v * 1.1))
            p = tuple(base[k] + up[k] * 0.085 * v + out[k] * w * u + fwd[k] * cup for k in range(3))
            row.append(p)
        G.append(row)
    for i in range(K):
        for j in range(J):
            q = [G[i][j], G[i][j + 1], G[i + 1][j + 1], G[i + 1][j]]
            nn = cross(sub(q[1], q[0]), sub(q[3], q[0]))
            if math.sqrt(dot(nn, nn)) < 1e-12:
                continue
            nn = norm(nn)
            if dot(nn, fwd) < 0:
                q.reverse(); nn = tuple(-x for x in nn)
            o.face("ear", q, [nn] * 4, lambda p: p)
    sweep(o, "ear", [base, tuple(base[k] + up[k] * 0.03 for k in range(3))], 0.006, 6)   # tragus


def bat():
    rnd = random.Random(1897)
    o = Obj("bat", "tools/gen_bat_model.py", "monsters")
    o.part("v_body")
    loft(o, "fur", [(-0.105, Y - 0.010, 0.0, 0.0), (-0.10, Y - 0.010, 0.022, 0.020), (-0.07, Y - 0.004, 0.044, 0.040),
                    (-0.02, Y + 0.004, 0.056, 0.050), (0.03, Y + 0.010, 0.060, 0.052), (0.07, Y + 0.020, 0.050, 0.046),
                    (0.095, Y + 0.030, 0.036, 0.036), (0.105, Y + 0.034, 0.0, 0.0)], 22)
    for k in range(26):                                             # tufts of bristling fur on neck and chest
        a = math.radians(rnd.uniform(0, 360))
        z = rnd.uniform(0.02, 0.09)
        r = (math.cos(a) * 0.05, Y + 0.012 + math.sin(a) * 0.045, z)
        feather(o, "fur", r, (math.cos(a) * 0.35, math.sin(a) * 0.35, -1), (math.cos(a), math.sin(a), 0),
                rnd.uniform(0.025, 0.04), 0.012, lift=0.002, fray=0.4, rnd=rnd)
    o.part("v_ruff")                                                # mane: paler, matted fur round neck and chest
    for row, (z, r, L) in enumerate(((0.075, 0.046, 0.055), (0.050, 0.056, 0.060), (0.020, 0.056, 0.050))):
        for k in range(20):
            a = math.radians((k + 0.5 * row) * 18)
            out = (math.cos(a), math.sin(a), 0.0)
            feather(o, "fur", (out[0] * r, Y + 0.018 + out[1] * r * 0.88, z), (out[0] * 0.5, out[1] * 0.5, -1), out,
                    L * rnd.uniform(0.6, 1.15), 0.014, lift=0.006, tip=0.75, fray=0.5, rnd=rnd)
    o.part("v_legs")                                                # short legs, knees backwards
    for s in (-1, 1):
        hip, knee, ank = (s * 0.040, Y - 0.020, -0.090), (s * 0.070, Y - 0.045, -0.115), (s * 0.055, Y - 0.075, -0.085)
        sweep(o, "fur", [(s * 0.020, Y - 0.008, -0.055), hip, knee], [0.020, 0.013, 0.007], 10)      # the thigh starts inside the body
        sweep(o, "bone", [knee, ank], 0.0045, 6)
        for a in (-35, -12, 12, 35):                                # five hooked toes, four here
            ra = math.radians(a)
            d = (math.sin(ra), 0, math.cos(ra))
            sweep(o, "claw", [ank, tuple(ank[i] + d[i] * 0.018 + (0, -0.006, 0)[i] for i in range(3)),
                              tuple(ank[i] + d[i] * 0.026 + (0, -0.018, 0)[i] for i in range(3))], 0.0022, 5)
    o.part("v_head")                                                # round head, short muzzle
    loft(o, "fur", [(0.065, Y + 0.040, 0.0, 0.0), (0.07, Y + 0.040, 0.030, 0.030), (0.095, Y + 0.046, 0.042, 0.040),
                    (0.12, Y + 0.046, 0.040, 0.036), (0.14, Y + 0.040, 0.031, 0.028), (0.155, Y + 0.034, 0.022, 0.020),
                    (0.163, Y + 0.032, 0.0, 0.0)], 20)
    for s in (-1, 1):                                               # heavy brow and snarling wrinkles
        sweep(o, "fur", [(s * 0.004, Y + 0.056, 0.150), (s * 0.022, Y + 0.068, 0.143), (s * 0.040, Y + 0.062, 0.122)],
              0.0075, 8)
        for k in range(3):
            z = 0.146 - k * 0.012
            sweep(o, "fur", [(s * 0.008, Y + 0.047 - k * 0.002, z + 0.012), (s * (0.022 + k * 0.004), Y + 0.040, z + 0.004),
                             (s * (0.028 + k * 0.004), Y + 0.028, z - 0.004)], 0.0038, 6)
    o.part("v_ears")
    for s in (-1, 1):
        ear(o, s)
    o.part("v_earsin")                                              # ribbed pink inside
    for s in (-1, 1):
        base = (s * 0.030, Y + 0.068, 0.118)
        up, out = norm((s * 0.45, 1.0, -0.25)), (s * 1.0, 0.0, 0.25)
        for k in range(4):
            v, w = 0.2 + k * 0.17, 0.020 - k * 0.004
            c = tuple(base[i] + up[i] * 0.085 * v for i in range(3))
            sweep(o, "ear", [(c[0] - out[0] * w, c[1] + 0.004, c[2] + 0.001), (c[0], c[1] - 0.004, c[2] - 0.008),
                             (c[0] + out[0] * w, c[1] + 0.004, c[2] + 0.001)], 0.0016, 5)
    o.part("v_nose")                                                # horseshoe nose leaf and nostrils
    loft(o, "ear", [(-0.004, 0, 0.0, 0.0), (-0.003, 0, 0.014, 0.010), (0.003, 0, 0.012, 0.009), (0.004, 0, 0.0, 0.0)],
         12, xf=lambda p: (p[0], Y + 0.040 + p[1], 0.160 + p[2]))
    sweep(o, "ear", [(0, Y + 0.046, 0.163), (0, Y + 0.058, 0.166)], 0.0055, 6)      # the spear of the leaf
    sweep(o, "ear", [(0, Y + 0.056, 0.166), (0, Y + 0.071, 0.163)], 0.0028, 6)
    for s in (-1, 1):
        loft(o, "mouth", [(-0.002, 0, 0.0, 0.0), (0.0, 0, 0.003, 0.0025), (0.002, 0, 0.0, 0.0)], 8,
             xf=lambda p, s=s: (s * 0.005 + p[0], Y + 0.039 + p[1], 0.165 + p[2]))
    o.part("v_mouth")                                               # gaping red throat
    loft(o, "mouth", [(0.115, Y + 0.020, 0.0, 0.0), (0.12, Y + 0.020, 0.016, 0.012), (0.145, Y + 0.020, 0.018, 0.012),
                      (0.158, Y + 0.022, 0.0, 0.0)], 12)
    o.part("v_fangs")                                               # blade upper fangs and incisors
    for s in (-1, 1):
        root = (s * 0.010, Y + 0.026, 0.152)
        sweep(o, "fang", [root, (s * 0.0105, Y + 0.012, 0.155), (s * 0.0095, Y - 0.006, 0.149)], [0.0036, 0.0027, 0.0003], 8)
        for x, z, L in ((0.0035, 0.157, 0.009), (0.0145, 0.144, 0.010), (0.0175, 0.135, 0.008), (0.0190, 0.126, 0.006)):
            sweep(o, "fang", [(s * x, Y + 0.026, z), (s * x * 0.95, Y + 0.026 - L, z - 0.001)], [0.0020, 0.0003], 6)
    o.part("v_jaw")                                                 # open lower jaw with bottom teeth
    loft(o, "fur", [(0.105, Y + 0.012, 0.0, 0.0), (0.11, Y + 0.012, 0.024, 0.010), (0.135, Y + 0.006, 0.020, 0.008),
                    (0.152, Y + 0.002, 0.012, 0.006), (0.157, Y + 0.002, 0.0, 0.0)], 14)
    for s in (-1, 1):
        sweep(o, "fang", [(s * 0.008, Y + 0.006, 0.148), (s * 0.008, Y + 0.016, 0.150)], 0.0020, 5)
    o.part("v_headsock")                                            # black sockets round the eyes
    for s in (-1, 1):
        loft(o, "claw", [(-0.012, 0, 0.0, 0.0), (-0.010, 0, 0.0125, 0.0105), (0.0115, 0, 0.0115, 0.0100), (0.0125, 0, 0.0, 0.0)], 14,
             xf=lambda p, s=s: (s * (0.0225 + p[2]), Y + 0.052 + p[1], 0.134 + p[0]))
    o.part("v_eyes")
    for s in (-1, 1):
        loft(o, "glow", [(-0.007, 0, 0.0, 0.0), (-0.0045, 0, 0.0045, 0.0045), (0.0, 0, 0.0076, 0.0076),
                         (0.0045, 0, 0.0035, 0.0035), (0.007, 0, 0.0, 0.0)], 10,
             xf=lambda p, s=s: (s * (0.0325 + p[2] * 0.5), Y + 0.052 + p[1], 0.136 + p[0]))
    for side, mem, bone, vein in ((1, "v_wingL", "v_boneL", "v_veinL"), (-1, "v_wingR", "v_boneR", "v_veinR")):
        wing(o, side, rnd, mem, bone, vein)
    o.write()


if __name__ == "__main__":
    g.MATS.update({"fur": (0.16, 0.12, 0.11), "membrane": (0.20, 0.12, 0.11), "bone": (0.14, 0.10, 0.09),
                   "claw": (0.2, 0.19, 0.17), "ear": (0.22, 0.13, 0.12), "mouth": (0.35, 0.07, 0.07),
                   "fang": (0.85, 0.80, 0.66), "vein": (0.30, 0.05, 0.05), "glow": (0.9, 0.15, 0.08)})
    bat()
