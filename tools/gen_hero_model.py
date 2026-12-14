#!/usr/bin/env python3
"""Generates the hero: assets/models/player/hero.obj (+ .mtl).

A battered horror movie hero: messy black hair, strong jaw, blue work
shirt torn on the left side, leather straps, bare left arm,
steel gauntlet on the right, dark trousers and boots. The file is a whole standing body with
arms stretched down, so it opens and edits in Blender as is.

Face, torso and limbs are distance fields (blended ellipsoids and capsules) sampled
with rays from an inner axis: continuous surfaces, muscles and folds included.

Game coordinates: meters, +Y up, ground at y=0, looking towards -Z; as for
the weapons, the file stores (-x, y, -z). L = -X side.
Parts, moved by src/player.c (keep names and pivots):
  hips torso belly            pelvis, shirt and straps, skin under the tear
  shoulders chest             the same things above the chest (reflection only)
  head face                   skin; eyes, eyebrows, hair: pivot y=1.62 z=0.02
  thighL/R shinL/R            hip y=0.92, knee y=0.44, z=0
  uparmL/R                    shoulder (±0.220, 1.50, 0.04), elbow 0.34 m lower
  forearmL sleeveR            elbow (±0.220, 1.16, 0.04), wrist 0.27 m lower
  handL                       hand along the side (with the axe)
  handR                       steel gauntlet, file only: in game the right always holds the weapon

Usage:  python3 tools/gen_hero_model.py      (about ten seconds)
Then tools/gen_hero_blend.py -- --rebuild brings it into hero.blend (losing hand edits there).
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_weapon_models as g  # noqa: E402
from gen_weapon_models import Obj, tube, norm, sub, cross, dot  # noqa: E402

SHX, SHY, SHZ, UPARM, FOREARM = 0.220, 1.50, 0.04, 0.34, 0.27
CUT = 1.34                                       # above this only the reflection shows
X = (1, 0, 0)
sin, cos, pi = math.sin, math.cos, math.pi


# ---- distance fields -------------------------------------------------------
def ell(c, r):
    (cx, cy, cz), (a, b, d) = c, r
    def f(x, y, z):
        x, y, z = (x - cx) / a, (y - cy) / b, (z - cz) / d
        k0 = math.sqrt(x * x + y * y + z * z)
        k1 = math.sqrt((x / a) ** 2 + (y / b) ** 2 + (z / d) ** 2)
        return k0 * (k0 - 1) / k1 if k1 > 1e-9 else -min(a, b, d)
    return f


def cap(p, q, r0, r1=None):
    r1 = r0 if r1 is None else r1
    (ax, ay, az), (bx, by, bz) = p, sub(q, p)
    L = bx * bx + by * by + bz * bz
    def f(x, y, z):
        x, y, z = x - ax, y - ay, z - az
        t = max(0.0, min(1.0, (x * bx + y * by + z * bz) / L))
        return math.sqrt((x - t * bx) ** 2 + (y - t * by) ** 2 + (z - t * bz) ** 2) - r0 - (r1 - r0) * t
    return f


def field(prims, mirror=True):
    """prims: (shape, blend, sign); sign -1 = carve. mirror: symmetric in x"""
    def f(x, y, z):
        if mirror:
            x = abs(x)
        d = 1.0
        for p, k, s in prims:
            e = p(x, y, z)
            if s > 0:
                h = max(k - abs(d - e), 0.0) / k
                d = min(d, e) - h * h * k * 0.25
            else:
                e = -e
                h = max(k - abs(d - e), 0.0) / k
                d = max(d, e) + h * h * k * 0.25
        return d
    return f


def h3(i, j, k):
    n = (i * 374761393 + j * 668265263 + k * 2147483647) & 0xffffffff
    n = ((n ^ (n >> 13)) * 1274126177) & 0xffffffff
    return ((n ^ (n >> 16)) & 0xffff) / 65535.0


def noise(x, y, z):
    i, j, k = math.floor(x), math.floor(y), math.floor(z)
    u, v, w = (t * t * (3 - 2 * t) for t in (x - i, y - j, z - k))
    r = 0.0
    for a in (0, 1):
        for b in (0, 1):
            for c in (0, 1):
                r += h3(i + a, j + b, k + c) * (u if a else 1 - u) * (v if b else 1 - v) * (w if c else 1 - w)
    return r


def grad(f, p, e=0.0008):
    x, y, z = p
    return norm((f(x + e, y, z) - f(x - e, y, z) + 1e-12, f(x, y + e, z) - f(x, y - e, z), f(x, y, z + e) - f(x, y, z - e)))


def hit(f, o, d, rmax):
    """first surface coming from outside along the ray o + t*d"""
    t = rmax
    for _ in range(60):
        e = f(o[0] + d[0] * t, o[1] + d[1] * t, o[2] + d[2] * t)
        if e < 0.00008 or t <= 0.0005:
            break
        t -= e * 0.8
    t = max(t, 0.0005)
    return tuple(o[i] + d[i] * t for i in range(3))


def grid(o, P, N, mat, wrap=True, keep=None):
    """shared-vertex mesh; P[j][i] rows of points, mat(p) or name"""
    base, w, first = len(o.v), len(P[0]), len(o.cur)
    for r, q in zip(P, N):
        o.v += r
        o.n += q
    for j in range(len(P) - 1):
        for i in range(w if wrap else w - 1):
            k = (i + 1) % w
            c = [(j, i), (j, k), (j + 1, k), (j + 1, i)]
            pts = [P[a][b] for a, b in c]
            m = tuple(sum(p[t] for p in pts) / 4 for t in range(3))
            if keep and not keep(m):
                continue
            n = tuple(sum(N[a][b][t] for a, b in c) for t in range(3))
            if dot(cross(sub(pts[2], pts[0]), sub(pts[3], pts[1])), n) < 0:
                c.reverse()
            o.cur.append((mat if isinstance(mat, str) else mat(m), [base + a * w + b + 1 for a, b in c]))
    if keep:
        ease(o, o.cur[first:], base, w, len(P))


def ease(o, faces, base, w, rows):
    """smooths the line where the mesh was cut (not the first and last row, which join other parts)"""
    edges = {}
    for _, idx in faces:
        for a, b in zip(idx, idx[1:] + idx[:1]):
            key = (min(a, b), max(a, b))
            edges[key] = edges.get(key, 0) + 1
    near = {}
    for (a, b), n in edges.items():
        if n == 1:
            near.setdefault(a, []).append(b)
            near.setdefault(b, []).append(a)
    for _ in range(4):
        moved = {a: tuple((2 * o.v[a - 1][k] + o.v[n[0] - 1][k] + o.v[n[1] - 1][k]) / 4 for k in range(3))
                 for a, n in near.items() if len(n) == 2 and 0 < (a - base - 1) // w < rows - 1}
        for a, p in moved.items():
            o.v[a - 1] = p


def column(o, f, mat, ys, axis, nu, rmax=0.3, keep=None):
    """surface around an almost vertical axis: axis(y) -> (x, z)"""
    P, N = [], []
    for y in ys:
        x, z = axis(y)
        r = [hit(f, (x, y, z), (sin(2 * pi * i / nu), 0, -cos(2 * pi * i / nu)), rmax) for i in range(nu)]
        P.append(r)
        N.append([grad(f, p) for p in r])
    grid(o, P, N, mat, keep=keep)


def span(a, b, n):
    return [a + (b - a) * k / n for k in range(n + 1)]


def rings(o, mat, rows, sides=28, e=0.9, caps=True):
    """vertical tube from rows (y, z, rx, rz[, x])"""
    tube(o, mat, [(r[4] if len(r) > 4 else 0, r[0], r[1]) for r in rows],
         [(r[2], r[3], e) for r in rows], sides, ref=X, caps=caps)


# ---- torso -------------------------------------------------------------------
BODY = field([(ell((0, 1.28, 0.040), (0.160, 0.22, 0.104)), 0.01, 1), (ell((0, 1.06, 0.036), (0.142, 0.20, 0.092)), 0.06, 1),
              (ell((0, 0.92, 0.035), (0.164, 0.11, 0.108)), 0.05, 1),
              (ell((0.080, 1.362, -0.020), (0.090, 0.052, 0.027)), 0.026, 1),              # pectorals
              (cap((0.018, 1.304, -0.066), (0.125, 1.322, -0.033), 0.004), 0.018, -1),     # their lower edge
              (cap((0, 1.40, -0.068), (0, 1.02, -0.060), 0.005), 0.012, -1),               # midline
              (ell((0.031, 1.242, -0.058), (0.027, 0.027, 0.016)), 0.007, 1),              # abs
              (ell((0.030, 1.184, -0.058), (0.027, 0.026, 0.016)), 0.007, 1),
              (ell((0.029, 1.127, -0.056), (0.026, 0.026, 0.016)), 0.007, 1),
              (ell((0.028, 1.067, -0.052), (0.025, 0.030, 0.014)), 0.008, 1),
              (cap((0.082, 1.245, -0.040), (0.128, 1.275, 0.000), 0.009), 0.008, 1),       # serratus
              (cap((0.084, 1.212, -0.038), (0.126, 1.238, 0.002), 0.009), 0.008, 1),
              (cap((0.080, 1.175, -0.038), (0.070, 1.030, -0.052), 0.008), 0.012, -1),     # line of the obliques
              (ell((0.128, 1.30, 0.070), (0.050, 0.13, 0.050)), 0.035, 1),                 # lats
              (cap((0.03, 1.475, 0.035), (0.180, 1.465, 0.040), 0.044, 0.050), 0.045, 1),    # shoulders
              (cap((0.02, 1.585, 0.056), (0.150, 1.500, 0.050), 0.034, 0.028), 0.050, 1),   # trapezius
              (cap((0, 1.48, 0.045), (0, 1.70, 0.022), 0.064, 0.057), 0.034, 1),           # neck
              (cap((0.012, 1.505, -0.016), (0.056, 1.67, 0.020), 0.010, 0.012), 0.018, 1),  # sternocleidomastoids
              (ell((0, 1.600, -0.030), (0.010, 0.016, 0.009)), 0.014, 1),                   # Adam's apple
              (cap((0.016, 1.495, -0.016), (0.150, 1.505, 0.005), 0.008), 0.014, 1)])       # collarbones


def folds(x, y, z, a=1.0):
    """cloth folds: oblique ridges following broad noise"""
    w = noise(x * 9 + 3, y * 7, z * 9) * 5 + noise(x * 22, y * 18 + 5, z * 22) * 1.6
    s = sin(y * 46 + x * 30 * (1 if z < 0.04 else -1) + w * 2.2)
    return a * (0.0032 * s * abs(s) + 0.0055 * (noise(x * 17, y * 11, z * 17 + 9) - 0.5))


def SHIRT(x, y, z):
    tuck = max(0.0, 1 - abs(y - 1.00) / 0.07)                        # puffs above the belt
    return BODY(x, y, z) - 0.0095 - 0.010 * tuck - folds(x, y, z)


def torn(p):
    """where the shirt is missing: left side and shoulder, neckline (x < 0 = left)"""
    x, y, z = p
    j = (noise(x * 60, y * 60, z * 60) - 0.5) * 0.030 + (noise(x * 170, y * 170, z * 170) - 0.5) * 0.007
    side = x < -0.070 - 0.25 * (1.32 - y) * (y < 1.32) - 0.45 * max(0, y - 1.40) + j and 1.10 + j < y and z < 0.075 + j
    arm = x < -0.150 + j and y > 1.30 + j
    neck = z < 0.03 and abs(x - 0.004) < 0.010 + max(0, y - 1.33) * 0.40 + j * 0.35 and y > 1.33 + j
    return side or arm or neck or y > 1.545 + j * 0.3


def cloth(p):
    n = noise(p[0] * 14 + 7, p[1] * 12, p[2] * 14) + 0.35 * noise(p[0] * 45, p[1] * 45, p[2] * 45)
    return "shirt%d" % min(3, max(0, int((n - 0.35) * 5)))


def dirty(p):                                                        # patchy dirty skin
    n = noise(p[0] * 26 + 4, p[1] * 22, p[2] * 26) + 0.4 * noise(p[0] * 80, p[1] * 80, p[2] * 80)
    return "skin" if n < 0.85 else "grime1" if n < 1.0 else "grime2"


def strap(o, keys, w, f=None, mat="leather", lift=0.0015, th=0.0035, n=14):
    """strap resting on the torso: passes through the given points, projected onto the surface"""
    f = f or (lambda x, y, z: min(SHIRT(x, y, z), BODY(x, y, z)))
    pts = []
    for a, b in zip(keys, keys[1:]):
        pts += [tuple(a[i] + (b[i] - a[i]) * k / n for i in range(3)) for k in range(n)]
    pts.append(keys[-1])
    for _ in range(3):
        out = []
        for p in pts:
            d, q = f(*p), grad(f, p, 0.004)
            out.append(tuple(p[i] - q[i] * (d - lift) for i in range(3)))
        pts = out
        pts = [pts[0]] + [tuple((a[i] + 2 * b[i] + c[i]) / 4 for i in range(3)) for a, b, c in zip(pts, pts[1:], pts[2:])] + [pts[-1]]
    P, N = [], []
    for i, p in enumerate(pts):
        t, q = norm(sub(pts[min(i + 1, len(pts) - 1)], pts[max(i - 1, 0)])), grad(f, p, 0.006)
        s = norm(cross(t, q))
        at = lambda u, h: tuple(p[k] + s[k] * u * w + q[k] * h for k in range(3))
        P.append([at(-1, -0.004), at(-1, th * 0.6), at(-0.8, th), at(0.8, th), at(1, th * 0.6), at(1, -0.004)])
        mix = lambda a, b: norm(tuple(s[k] * a + q[k] * b for k in range(3)))
        N.append([mix(-1, 0), mix(-1, 0.6), mix(-0.2, 1), mix(0.2, 1), mix(1, 0.6), mix(1, 0)])
    grid(o, P, N, mat, wrap=False)
    return pts


def ring(o, c, r, t, mat="steel", n=20):
    """ring resting on the chest"""
    q = grad(SHIRT, c, 0.01)
    u = norm(cross((0, 1, 0), q))
    v = cross(q, u)
    P, N = [], []
    for i in range(n):
        a = 2 * pi * i / n
        e = tuple(u[k] * cos(a) + v[k] * sin(a) for k in range(3))
        N.append([tuple(e[k] * cos(b) + q[k] * sin(b) for k in range(3)) for b in span(0, 2 * pi * 7 / 8, 7)])
        P.append([tuple(c[k] + q[k] * 0.006 + e[k] * r + m[k] * t for k in range(3)) for m in N[-1]])
    grid(o, P + P[:1], N + N[:1], mat)


def wound(o, f, a, b, w=0.0016):
    """scratch: line of dried blood on the skin"""
    pts = []
    for t in span(0, 1, 7):
        p = tuple(a[i] + (b[i] - a[i]) * t for i in range(3))
        for _ in range(4):
            d, q = f(*p), grad(f, p)
            p = tuple(p[i] - q[i] * (d + 0.0004) for i in range(3))
        pts.append(p)
    tube(o, "blood", pts, [(w * (0.25 + sin(pi * t)), w * 0.8, 1) for t in span(0, 1, 7)], 6, ref=(0.3, 1, 0.2))


def body(o):
    ax = lambda y: (0, 0.04 if y < 1.5 else 0.04 - (y - 1.5) * 0.12)
    low, high = span(0.93, CUT, 84), span(CUT, 1.565, 46)
    have = lambda p: not torn(p)
    bare = lambda p: torn((p[0] * 0.93, p[1], p[2])) or torn(p) or p[2] < 0.05 and p[0] < 0.04 and p[1] > 1.08
    o.part("torso")
    column(o, SHIRT, cloth, low, ax, 144, keep=have)
    top = [hit(SHIRT, (0, CUT - 0.001, 0.04), (sin(2 * pi * i / 48), 0, -cos(2 * pi * i / 48)), 0.3) for i in range(48)]
    top = [(p[0] * 0.95, p[1], 0.04 + (p[2] - 0.04) * 0.93) for p in top]
    o.poly("shirt0", top, (0, 1, 0), g.ident)                        # cap: in first person the torso is seen from above
    o.part("belly")
    column(o, BODY, dirty, span(1.04, CUT, 56), ax, 112, keep=bare)
    for a, b in (((-0.135, 1.27, 0.0), (-0.085, 1.22, -0.05)), ((-0.14, 1.24, 0.0), (-0.095, 1.195, -0.05)),
                 ((-0.14, 1.205, 0.0), (-0.11, 1.175, -0.04))):
        wound(o, BODY, a, b, 0.0022)
    o.part("shoulders")
    column(o, SHIRT, cloth, high, ax, 144, keep=have)
    for s in (-1, 1):                                                # open collar
        P, N = [], []
        for v in span(0, 1, 5):
            r = []
            for u in span(0, 1, 18):
                a = 0.42 + (pi - 0.42) * u                           # from the front to the nape
                w = (0.030 + 0.016 * (1 - u) ** 2) * v
                r.append((s * sin(a) * (0.068 + w * 1.0), 1.560 - 0.028 * (1 - u) ** 2 - w * (0.55 + 0.5 * (1 - u)) + 0.012 * sin(pi * v),
                          0.040 - cos(a) * (0.070 + w * 0.75)))
            P.append(r)
        for j in range(6):
            N.append([norm((p[0], 0.06, p[2] - 0.04)) for p in P[j]])
        grid(o, P, N, "shirt2", wrap=False)
    o.part("chest")
    column(o, BODY, dirty, span(CUT, 1.69, 56), ax, 112, keep=lambda p: bare(p) or p[1] > 1.49)
    wound(o, BODY, (-0.10, 1.43, -0.05), (-0.045, 1.385, -0.07), 0.002)
    wound(o, BODY, (-0.115, 1.415, -0.05), (-0.065, 1.375, -0.07), 0.0016)

    # straps: two braces, a diagonal one and the chest band, like a back holster
    hub = (0.012, 1.295, -0.085)
    runs = [([(0.100, 1.00, -0.08), (0.098, 1.18, -0.08), (0.098, CUT, -0.08)], 0.0135),
            ([(-0.140, 1.135, -0.04), (-0.075, 1.21, -0.08), hub], 0.0125), ([hub, (0.052, CUT, -0.08)], 0.0125),
            ([(0.165, 1.265, 0.02), (0.105, 1.285, -0.07), hub], 0.0125),
            ([(0.165, 1.265, 0.02), (0.10, 1.27, 0.14), (-0.10, 1.20, 0.14), (-0.155, 1.14, 0.04), (-0.140, 1.135, -0.04)], 0.0125),
            ([(0.02, CUT, 0.14), (-0.05, 1.18, 0.14), (-0.10, 1.00, 0.13)], 0.0135)]
    tops = [([(0.098, CUT, -0.08), (0.100, 1.45, -0.05), (0.100, 1.54, 0.04), (0.07, 1.46, 0.13), (0.02, CUT, 0.14)], 0.0135),
            ([(0.052, CUT, -0.08), (0.078, 1.44, -0.06), (0.094, 1.50, -0.02)], 0.0125)]
    o.cur = next(f for n, f in o.parts if n == "torso")
    for k, w in runs:
        strap(o, k, w)
    c = strap(o, [hub, (0.013, 1.294, -0.085)], 0.010, n=2)[0]
    ring(o, c, 0.017, 0.0028)
    for p in ((0.099, 1.10, -0.08), (0.100, 1.215, -0.08), (-0.060, 1.228, -0.08)):      # buckles
        for _ in range(4):
            d, q = SHIRT(*p), grad(SHIRT, p, 0.006)
            p = tuple(p[i] - q[i] * (d - 0.002) for i in range(3))
        ring(o, p, 0.0150, 0.0020, n=4)
    for k in range(3):                                               # buttons
        p = hit(SHIRT, (0.004, 1.06 + 0.085 * k, 0.04), (0, 0, -1), 0.3)
        o.cyl("button", p, (p[0], p[1], p[2] - 0.003), 0.0055, 0.005, 12)
    # belt
    rings(o, "leather", [(y, 0.035, 0.168 + d, 0.112 + d) for y, d in ((0.925, 0.004), (0.929, 0.010), (0.967, 0.010), (0.971, 0.004))], 48, 1.0)
    zf = 0.035 - 0.122
    for c, h in (((-0.024, 0.948), (0.0035, 0.024)), ((0.024, 0.948), (0.0035, 0.024)), ((0, 0.9685), (0.027, 0.0035)),
                 ((0, 0.9275), (0.027, 0.0035)), ((0.004, 0.948), (0.020, 0.0022))):
        o.box("steel", (c[0], c[1], zf - 0.002), (h[0], h[1], 0.003), bevel=0.0015)
    for k in range(6):                                               # belt loops
        a = 0.55 + k * (2 * pi - 1.1) / 5
        x, z = sin(a) * 0.179, 0.035 - cos(a) * 0.123
        o.cyl("pants1", (x, 0.918, z), (x, 0.978, z), 0.0055, 0.0055, 8)
    o.cur = next(f for n, f in o.parts if n == "shoulders")
    for k, w in tops:
        strap(o, k, w)


# ---- head --------------------------------------------------------------------
# here z is the forward depth (f = -z): easier for sculpting a face
EYE = (0.0315, 1.7850, 0.0715)
FACE = field([
    (ell((0, 1.812, -0.014), (0.073, 0.083, 0.096)), 0.01, 1),               # skull
    (cap((0, 1.750, -0.030), (0, 1.640, -0.024), 0.054, 0.053), 0.030, 1),   # nape: goes into the neck
    (ell((0, 1.768, 0.028), (0.0590, 0.088, 0.060)), 0.030, 1),              # facial mass
    (cap((0.0500, 1.718, 0.006), (0.0240, 1.6840, 0.066), 0.0130, 0.0125), 0.012, 1),   # jaw
    (ell((0, 1.6815, 0.0765), (0.0240, 0.0170, 0.0190)), 0.010, 1),          # chin
    (cap((0.0090, 1.7985, 0.0830), (0.0480, 1.8030, 0.0655), 0.0090, 0.0078), 0.007, 1),   # brow ridge
    (ell((0.0455, 1.7620, 0.0570), (0.0170, 0.0100, 0.0190)), 0.010, 1),     # cheekbone
    (ell((0, 1.7140, 0.0700), (0.0270, 0.0230, 0.0210)), 0.018, 1),          # mouth (relief)
    (ell((0.0610, 1.7330, 0.0620), (0.0080, 0.0130, 0.0120)), 0.020, -1),    # hollow cheek
    (ell((0.0320, 1.7860, 0.0930), (0.0185, 0.0110, 0.0145)), 0.012, -1),    # eye socket
    (cap((0, 1.7990, 0.0830), (0, 1.7540, 0.1030), 0.0065, 0.0085), 0.010, 1),     # bridge of the nose
    (ell((0, 1.7475, 0.1060), (0.0092, 0.0085, 0.0100)), 0.006, 1),          # tip
    (ell((0.0115, 1.7440, 0.0940), (0.0062, 0.0066, 0.0095)), 0.006, 1),     # wings of the nose
    (ell((0.0062, 1.7375, 0.1000), (0.0032, 0.0030, 0.0050)), 0.002, -1),    # nostrils
    (cap((0.0185, 1.7430, 0.0900), (0.0300, 1.7150, 0.0800), 0.0020), 0.008, -1),    # nasolabial fold
    (cap((0, 1.7330, 0.0960), (0, 1.7235, 0.0960), 0.0022), 0.006, -1),      # philtrum
    (cap((0.0040, 1.7180, 0.0895), (0.0215, 1.7130, 0.0790), 0.0038, 0.0020), 0.004, 1),   # upper lip
    (cap((0, 1.7055, 0.0890), (0.0180, 1.7090, 0.0795), 0.0050, 0.0025), 0.005, 1),        # lower lip
    (cap((0, 1.7122, 0.0975), (0.0250, 1.7105, 0.0820), 0.0016, 0.0010), 0.003, -1),       # mouth line
    (cap((0, 1.6975, 0.0960), (0.0120, 1.6980, 0.0920), 0.0030), 0.008, -1),               # under the lip
    (cap((0, 1.6860, 0.0975), (0, 1.6780, 0.0965), 0.0018), 0.005, -1),      # dimple
    (ell(EYE, (0.0152, 0.0140, 0.0146)), 0.004, 1),                          # eyelids
    (ell((0.0318, 1.7838, 0.0880), (0.0128, 0.0036, 0.0120)), 0.0015, -1),   # lid margin
    (cap((0.0200, 1.7745, 0.0850), (0.0420, 1.7725, 0.0760), 0.0012), 0.005, -1),          # eye bags
    (cap((0.0055, 1.8010, 0.0960), (0.0045, 1.8130, 0.0950), 0.0012), 0.005, -1)])         # frown


def HEAD(x, y, z):
    return FACE(x, y, -z)


def hairline(p):
    """> 0 inside the hair (roughly meters)"""
    x, y, f = abs(p[0]), p[1], -p[2]
    front = y - 1.848 - 0.25 * max(0, x - 0.035) + 0.006 * sin(p[0] * 120)
    side = min(y - (1.742 if f < -0.035 else 1.760), 0.016 - f + max(0, y - 1.800) * 0.9)   # temples and sideburns
    back = min(y - 1.690, -0.045 - f)
    return max(front, side, back)


def skinface(p):
    x, y, f = abs(p[0]), p[1], -p[2]
    if x < 0.0225 and f > 0.074 and abs(y - 1.7118 + x * 0.06) < 0.0075 * (1 - (x / 0.0235) ** 2) + 0.0008:
        return "mouth" if abs(y - 1.7119) < 0.0012 else "lip"
    if (x - EYE[0]) ** 2 / 0.019 ** 2 + (y - 1.7845) ** 2 / 0.011 ** 2 < 1 and f > 0.06:
        return "grime2" if abs(y - 1.7838) < 0.0056 else "grime1"     # dark-ringed eyes
    jaw = min(1.737 + 0.30 * max(0, x - 0.028) - y, 0.030 if f > -0.005 else 0)            # two-day stubble
    jaw = min(jaw, 0.010 + 0.5 * abs(y - 1.7118) if x < 0.026 else 1)
    n = noise(p[0] * 150, y * 150, f * 150) * 0.012
    if jaw + n > 0.016:
        return "beard2"
    if jaw + n > 0.007:
        return "beard1"
    return dirty(p)


def head(o):
    o.part("head")
    C, nu, P, N = (0, 1.772, 0.004), 132, [], []
    for v in span(0.02, pi - 0.02, 118):
        v = v - 0.16 * sin(2 * v)                                    # denser on the face
        row = []
        for i in range(nu):
            a = 2 * pi * i / nu
            a -= 0.45 * sin(a)                                       # same at the front (a = 0)
            row.append(hit(HEAD, C, (sin(v) * sin(a), cos(v), -sin(v) * cos(a)), 0.17))
        P.append(row)
        N.append([grad(HEAD, p, 0.0005) for p in row])
    # under the jaw the skull would stand out around the neck as a slab: the neck (chest) shows there
    grid(o, P, N, skinface, keep=lambda p: p[1] > 1.70 or p[2] > 0.02 or (p[1] > 1.655 and p[2] < -0.030))
    for s in (-1, 1):                                                # ears: concha, helix, lobe
        E = field([(ell((0, 0, 0), (0.0065, 0.0285, 0.0165)), 0.004, 1), (ell((0.006, 0.001, -0.002), (0.0055, 0.0185, 0.0095)), 0.004, -1),
                   (cap((0.004, -0.004, 0.005), (0.005, 0.016, 0.002), 0.0024), 0.004, 1), (ell((0.002, -0.023, -0.003), (0.0045, 0.0085, 0.0070)), 0.005, 1)], False)
        ry = lambda p: (s * (0.0725 + p[0] + 0.30 * p[2] + 0.04 * p[1]), 1.768 + p[1], 0.010 + p[2] + 0.20 * p[1])
        P, N = [], []
        for v in span(0.06, pi - 0.06, 26):
            row = [hit(E, (-0.004, 0, 0), (sin(v) * cos(2 * pi * i / 30), cos(v), sin(v) * sin(2 * pi * i / 30)), 0.05) for i in range(30)]
            P.append([ry(p) for p in row])
            z = ry((0, 0, 0))
            N.append([norm(sub(ry(grad(E, p)), z)) for p in row])
        grid(o, P, N, "skin")
    wound(o, HEAD, (0.050, 1.765, -0.066), (0.037, 1.742, -0.076), 0.0011)
    wound(o, HEAD, (0.055, 1.758, -0.060), (0.044, 1.738, -0.070), 0.0009)
    wound(o, HEAD, (-0.030, 1.835, -0.086), (-0.044, 1.818, -0.076), 0.0011)

    o.part("face")
    for s in (-1, 1):
        c = (s * EYE[0], EYE[1], -EYE[2])
        P, N = [], []
        for v in span(0, 1.5, 20):                                   # eyeball: pupil, iris, sclera
            N.append([(sin(v) * cos(a), sin(v) * sin(a), -cos(v)) for a in span(0, 2 * pi * 27 / 28, 27)])
            P.append([tuple(c[k] + n[k] * 0.01265 for k in range(3)) for n in N[-1]])
        grid(o, P, N, lambda p, c=c: (lambda r: "dark" if r < 0.0024 else "iris" if r < 0.0056 else "eye")(math.hypot(p[0] - c[0], p[1] - c[1] + 0.0008)))
        lid = [hit(HEAD, (s * x, y, 0), (0, 0, -1), 0.2) for x, y in ((0.0190, 1.7850), (0.0250, 1.7880), (0.0320, 1.7890), (0.0390, 1.7878), (0.0450, 1.7845))]
        tube(o, "dark", lid, [(r, r, 1) for r in (0.0005, 0.0009, 0.0011, 0.0011, 0.0005)], 6, ref=(0, 1, 0))      # eyelashes
        rnd = random.Random(5)
        for k in range(84):                                          # thick eyebrows, hair by hair
            t = k / 83
            x, y = 0.0095 + 0.0430 * t, 1.7965 + 0.0130 * sin(min(1, t * 1.15) * pi * 0.58) - 0.005 * t * t
            y += rnd.uniform(-1, 1) * 0.0040 * (1 - 0.60 * t)
            a = hit(HEAD, (s * x, y, 0), (0, 0, -1), 0.2)
            b = hit(HEAD, (s * (x + 0.0065), y + 0.0030 * (1 - 1.7 * t), 0), (0, 0, -1), 0.2)
            tube(o, "hair0", [a, (b[0], b[1], b[2] - 0.0014)], [(0.0013, 0.0013, 1), (0.0004, 0.0004, 1)], 4, ref=(0, 1, 0), caps=False)
    hair(o)


def hair(o):
    """wavy cap plus flat curved locks, messy, with a few tufts on the forehead"""
    def CAP(x, y, z):
        h = hairline((x, y, z))
        t = max(0.0, min(1.0, h / 0.022))
        lump = noise(x * 48, y * 30, z * 34) * 0.010 + noise(x * 120, y * 50, z * 80) * 0.004
        return HEAD(x, y, z) + 0.003 - t * (0.010 + lump + 0.010 * max(0, (y - 1.82) / 0.08))
    P, N, C = [], [], (0, 1.790, 0.012)
    for v in span(0.02, 2.35, 62):
        row = [hit(CAP, C, (sin(v) * sin(2 * pi * i / 96), cos(v), -sin(v) * cos(2 * pi * i / 96)), 0.17) for i in range(96)]
        P.append(row)
        N.append([grad(CAP, p) for p in row])
    grid(o, P, N, lambda p: "hair%d" % int(noise(p[0] * 90, p[1] * 40, p[2] * 60) * 2.2), keep=lambda p: hairline(p) > -0.001)
    rnd = random.Random(11)
    n = 0
    while n < 460:
        a, v = rnd.uniform(0, 2 * pi), math.acos(rnd.uniform(-0.55, 1))
        p = hit(HEAD, C, (sin(v) * sin(a), cos(v), -sin(v) * cos(a)), 0.17)
        h = hairline(p)
        if h < 0.001:
            continue
        n += 1
        q = grad(HEAD, p, 0.004)
        top = max(0, (p[1] - 1.80) / 0.095)
        f = -p[2]
        # from the left parting to the right and back; drops low behind, falls over the forehead
        flow = norm((0.75 * (1 if p[0] > -0.028 else -1) + rnd.uniform(-0.7, 0.7), -0.75 + 0.45 * top + rnd.uniform(-0.3, 0.3),
                     (-0.55 if f > 0.035 else 0.65) + rnd.uniform(-0.5, 0.5)))
        fringe = f > 0.048 and h < 0.030
        L = rnd.uniform(0.030, 0.056) * (0.55 + 0.6 * top) * (1.45 if fringe else 1)
        lift, pts, d = rnd.uniform(0.30, 1.15) * (0.45 + 0.6 * top), [], flow
        c = tuple(p[k] + q[k] * 0.004 for k in range(3))
        for k in range(6):
            pts.append(c)
            q = grad(HEAD, c, 0.004)
            u = k / 5
            d = norm(tuple(d[i] - q[i] * dot(d, q) + q[i] * (lift * (1 - 1.5 * u)) + (0, -0.22 * u * (2 if fringe else 1), 0)[i] for i in range(3)))
            c = tuple(c[i] + d[i] * L / 5 for i in range(3))
            e = HEAD(*c)
            if e < 0.004:
                c = tuple(c[i] + q[i] * (0.004 - e) for i in range(3))
        w = rnd.uniform(0.0028, 0.0052)
        side = norm(cross(q, sub(pts[-1], pts[0])))
        tube(o, "hair%d" % rnd.choice((0, 0, 1, 1, 2)), pts, [(w * s, w * s * 0.45, 1) for s in (0.8, 1, 0.95, 0.75, 0.45, 0.08)], 6, ref=side, caps=False)


# ---- limbs -------------------------------------------------------------------
def legs(o):
    def wrinkle(x, y, z):
        knee = math.exp(-((y - 0.44) / 0.07) ** 2) + 0.8 * math.exp(-((y - 0.36) / 0.04) ** 2) + 0.5 * math.exp(-((y - 0.84) / 0.05) ** 2)
        s = sin(y * 150 + 9 * noise(x * 20, y * 8, z * 20) + x * 25)
        return 0.0026 * knee * s + folds(x, y * 0.6, z, 0.8)
    tint = lambda p: "pants%d" % min(2, int(noise(p[0] * 16, p[1] * 12 + 3, p[2] * 16) * 2.6 + 0.2 + (p[1] < 0.5) * 0.4))
    hip = field([(ell((0, 0.915, 0.035), (0.166, 0.085, 0.110)), 0.01, 1), (cap((0.085, 0.90, 0.020), (0.105, 0.78, 0.004), 0.084, 0.080), 0.03, 1),
                 (ell((0.068, 0.875, 0.078), (0.070, 0.075, 0.052)), 0.04, 1)])
    o.part("hips")
    column(o, lambda x, y, z: hip(x, y, z) - 0.004 - folds(x, y, z, 0.6), tint, span(0.835, 0.955, 22), lambda y: (0, 0.03), 84)
    for s, n in ((-1, "L"), (1, "R")):
        x0 = s * 0.10
        ax = lambda y: (x0 + s * 0.01 * min(1, max(0, (0.92 - y) / 0.4)), 0.004)
        thigh = field([(cap((s * 0.098, 0.90, 0.012), (s * 0.110, 0.45, 0.0), 0.078, 0.053), 0.01, 1),
                       (ell((s * 0.112, 0.72, -0.022), (0.056, 0.15, 0.055)), 0.03, 1),        # quadriceps
                       (ell((s * 0.100, 0.74, 0.035), (0.052, 0.14, 0.048)), 0.03, 1),
                       (ell((s * 0.110, 0.455, -0.024), (0.040, 0.045, 0.034)), 0.02, 1)], False)
        o.part("thigh" + n)
        column(o, lambda x, y, z: thigh(x, y, z) - 0.006 - wrinkle(x, y, z), tint, span(0.955, 0.405, 70), ax, 44, 0.2)
        shin = field([(cap((s * 0.11, 0.45, 0.0), (s * 0.11, 0.30, 0.010), 0.050, 0.047), 0.01, 1), (ell((s * 0.11, 0.34, 0.028), (0.044, 0.09, 0.042)), 0.02, 1)], False)
        o.part("shin" + n)
        column(o, lambda x, y, z: shin(x, y, z) - 0.006 - wrinkle(x, y, z), tint, span(0.470, 0.300, 30), lambda y: (s * 0.11, 0.004), 44, 0.2)
        x = s * 0.11
        calf = field([(cap((x, 0.35, 0.010), (x, 0.06, 0.012), 0.062, 0.047), 0.01, 1), (ell((x, 0.27, 0.030), (0.050, 0.09, 0.045)), 0.02, 1)], False)
        def leather(X_, y, z):                                       # wrinkles at the ankle
            return calf(X_, y, z) - 0.003 * math.exp(-((y - 0.13) / 0.05) ** 2) * sin(y * 190 + z * 40 + 4 * noise(X_ * 30, y * 20, z * 30)) \
                - 0.002 * noise(X_ * 40, y * 25, z * 40)
        worn = lambda p: "boot%d" % int(noise(p[0] * 35, p[1] * 25, p[2] * 35) * 1.7)
        column(o, leather, worn, span(0.335, 0.045, 46), lambda y: (x, 0.010), 40, 0.2)
        rings(o, "boot0", [(0.326, 0.011, 0.060, 0.064, x), (0.330, 0.011, 0.067, 0.072, x), (0.342, 0.011, 0.067, 0.072, x),
                           (0.345, 0.011, 0.060, 0.065, x)], 36, 1.0)
        foot = [(0.072, 0.050, 0.030, 0.026), (0.060, 0.054, 0.042, 0.036), (0.0, 0.060, 0.047, 0.044), (-0.04, 0.064, 0.047, 0.048),
                (-0.08, 0.060, 0.048, 0.044), (-0.12, 0.052, 0.052, 0.036), (-0.16, 0.047, 0.053, 0.031), (-0.20, 0.044, 0.048, 0.028),
                (-0.225, 0.041, 0.038, 0.023), (-0.240, 0.037, 0.024, 0.016), (-0.246, 0.035, 0.008, 0.006)]
        tube(o, "boot1", [(x, y, z) for z, y, _, _ in foot], [(a, b, 0.92) for _, _, a, b in foot], 28)
        for k in range(5):                                           # laces
            z, y = -0.045 - 0.016 * k, 0.1115 - 0.0052 * k - 0.0006 * k * k
            tube(o, "dark", [(x - 0.018, y - 0.004, z + 0.004), (x, y, z), (x + 0.018, y - 0.004, z - 0.004)], [(0.0022, 0.0022, 1)] * 3, 6, ref=(0, 1, 0))
        sole = [(0.078, 0.030), (0.066, 0.046), (0.0, 0.050), (-0.06, 0.047), (-0.13, 0.056), (-0.19, 0.055), (-0.232, 0.040), (-0.252, 0.016)]
        tube(o, "sole", [(x, 0.017, z) for z, _ in sole], [(w, 0.009, 0.4) for _, w in sole], 20)
        o.box("sole", (x, 0.008, 0.030), (0.043, 0.008, 0.042), bevel=0.003)                 # heel


def gauntlet(o, x, w):
    """right steel gauntlet; in game it is replaced by the version with
    gripping fingers (buildSteelSDF in src/player.c)"""
    o.part("handR")
    H = lambda dx, dy, dz: (x - dx, w + dy, SHZ + dz)
    cuff = [(0.072, 0.034), (0.076, 0.039), (0.074, 0.043), (0.066, 0.0425), (0.064, 0.040), (0.018, 0.029), (0.010, 0.027)]
    rings(o, "gaunt", [(w + y, SHZ, r * 0.94, r, x) for y, r in cuff], 32, 1.0, caps=False)
    plates = [((0.014, 0.027, 0.028), (-0.022, 0.025, 0.034)), ((-0.012, 0.022, 0.034), (-0.044, 0.022, 0.040)),
              ((-0.034, 0.020, 0.040), (-0.094, 0.018, 0.043))]
    for (y0, a0, b0), (y1, a1, b1) in plates:                        # lames on the back, one over another
        tube(o, "gaunt", [H(0.002, y0, -0.003), H(0.002, (y0 + y1) / 2, -0.004), H(0.003, y1, -0.004)],
             [(a0, b0, 0.9), ((a0 + a1) / 2, (b0 + b1) / 2, 0.9), (a1, b1, 0.85)], 28)
    def finger(p, a, side, L, r, bend):
        for q in (0.46, 0.31, 0.25):
            d = (-sin(a) * cos(side), -cos(a), -sin(side))
            e = tuple(p[k] + d[k] * L * q for k in range(3))
            at = lambda t: tuple(p[k] + (e[k] - p[k]) * t for k in range(3))
            tube(o, "dark", [p, e], [(r * 0.78, r * 0.78, 1)] * 2, 12)
            tip = q == 0.25
            tube(o, "gaunt", [at(t) for t in (0.06, 0.12, 0.80, 0.88, 1.0 if tip else 0.90)],
                 [(r * k, r * k, 1) for k in (0.88, 1.0, 1.0 if tip else 1.10, 0.85 if tip else 1.10, 0.25 if tip else 0.95)], 16)
            o.cyl("gaunt", (p[0], p[1], p[2] - r * 1.06), (p[0], p[1], p[2] + r * 1.06), 0.0042, 0.0042, 12)
            p, r, a = e, r * 0.93, a + bend
    for k, (z, L) in enumerate(((-0.034, 0.072), (-0.0125, 0.082), (0.009, 0.077), (0.0285, 0.062))):
        ball(o, "gaunt", H(0.000, -0.088, z), 0.0125, 0.0125, 0.0108)
        finger(H(0.004, -0.090, z), 0.14 + 0.04 * k, 0, L, 0.0104 - 0.0004 * k, 0.16 + 0.07 * k)
    finger(H(0.006, -0.024, -0.026), 0.20, 0.42, 0.085, 0.0120, 0.05)


def ball(o, mat, c, rx, ry, rz, n=10):
    a = span(0.05, pi - 0.05, n)
    rings(o, mat, [(c[1] - ry * cos(t), c[2], rx * sin(t), rz * sin(t), c[0]) for t in a], 16, 1.0)


def arms(o):
    for s, n in ((-1, "L"), (1, "R")):
        x, e, w = s * SHX, SHY - UPARM, SHY - UPARM - FOREARM
        up = field([(cap((x, SHY - 0.02, SHZ), (x, e, SHZ), 0.047, 0.039), 0.01, 1),
                    (ell((x + s * 0.006, SHY - 0.028, SHZ), (0.064, 0.078, 0.068)), 0.012, 1),        # deltoid
                    (ell((x, 1.325, SHZ - 0.027), (0.041, 0.068, 0.042)), 0.006, 1),                  # biceps
                    (ell((x + s * 0.008, 1.355, SHZ + 0.028), (0.042, 0.080, 0.042)), 0.006, 1),      # triceps
                    (ell((x, e + 0.005, SHZ + 0.016), (0.030, 0.034, 0.026)), 0.016, 1)], False)
        lo = field([(cap((x, e + 0.005, SHZ), (x, w, SHZ), 0.040, 0.0200), 0.01, 1),
                    (ell((x + s * 0.016, e - 0.052, SHZ - 0.014), (0.035, 0.078, 0.040)), 0.008, 1),  # extensors
                    (ell((x - s * 0.014, e - 0.064, SHZ + 0.010), (0.034, 0.080, 0.038)), 0.008, 1),  # flexors
                    (cap((x, w + 0.05, SHZ - 0.008), (x, w, SHZ - 0.012), 0.016, 0.0155), 0.014, 1),
                    (cap((x, w + 0.05, SHZ + 0.008), (x, w, SHZ + 0.011), 0.016, 0.0150), 0.014, 1)], False)
        ax = lambda y: (x, SHZ)
        o.part("uparm" + n)
        ys = [SHY + 0.0435, SHY + 0.042, SHY + 0.039] + span(SHY + 0.034, e - 0.028, 58) + [e - 0.032, e - 0.036, e - 0.040]
        if s < 0:
            column(o, up, dirty, ys, ax, 44, 0.2)
            wound(o, up, (x - 0.06, 1.40, 0.02), (x - 0.04, 1.365, -0.02), 0.002)
            wound(o, up, (x - 0.06, 1.385, 0.02), (x - 0.04, 1.350, -0.02), 0.0016)
        else:
            column(o, lambda a, b, c: up(a, b, c) - 0.0075 - folds(a, b, c, 1.2), cloth, [SHY + 0.053, SHY + 0.049] + ys + [e - 0.039, e - 0.043, e - 0.047, e - 0.050], ax, 44, 0.2)
        if s < 0:
            o.part("forearmL")
            column(o, lo, dirty, [e + 0.050, e + 0.047, e + 0.043, e + 0.036] + span(e + 0.028, w - 0.006, 46), ax, 40, 0.2)
        else:
            o.part("sleeveR")                                        # ends inside the gauntlet cuff
            column(o, lambda a, b, c: lo(a, b, c) - 0.0075 - folds(a, b, c, 1.2), cloth, [e + 0.060, e + 0.056, e + 0.052, e + 0.047, e + 0.042] + span(e + 0.035, w + 0.058, 44), ax, 44, 0.2)
        if s > 0:
            gauntlet(o, x, w)
            continue
        o.part("handL")                                              # palm towards the thigh, thumb forward
        H = lambda dx, dy, dz: (x - s * dx, w + dy, SHZ + dz)
        tube(o, "skin", [H(0, 0.012, 0), H(0, 0, 0), H(0, -0.025, -0.002), H(0.002, -0.060, -0.004), H(0.005, -0.092, -0.004), H(0.007, -0.102, -0.004)],
             [(0.019, 0.026, 1), (0.019, 0.026, 1), (0.018, 0.034, 0.9), (0.017, 0.041, 0.85), (0.014, 0.041, 0.8), (0.009, 0.037, 0.8)], 24)
        for k, (z, L) in enumerate(((-0.034, 0.072), (-0.013, 0.082), (0.008, 0.076), (0.027, 0.060))):
            c = 0.10 + 0.05 * k                                      # more bent towards the little finger
            p, a, pts = H(0.004, -0.088, z), 0.10 + c, []
            for q in (0.0, 0.45, 0.30, 0.22, 0.03):
                p = (p[0] - s * sin(a) * L * q, p[1] - cos(a) * L * q, p[2])
                a += c * 2 * (q > 0)
                pts.append(p)
            tube(o, "skin", pts, [(r, r, 1) for r in (0.0100, 0.0092, 0.0085, 0.0075, 0.0030)], 14)
        tube(o, "skin", [H(0.004, -0.022, -0.022), H(0.012, -0.050, -0.044), H(0.017, -0.078, -0.052), H(0.021, -0.100, -0.053),
                         H(0.022, -0.104, -0.053)], [(r, r, 1) for r in (0.014, 0.0135, 0.0105, 0.0085, 0.003)], 14)


def proportions(o):
    """shoulders higher and head bigger than sculpted: shortens the neck"""
    owner = {}
    for name, faces in o.parts:
        for _, idx in faces:
            for i in idx:
                owner[i - 1] = name
    for i, name in owner.items():
        x, y, z = o.v[i]
        if name in ("torso", "belly", "shoulders", "chest"):
            t = max(0.0, min(1.0, (y - 1.10) / 0.32))
            o.v[i] = (x, y + 0.035 * t * t * (3 - 2 * t), z)
        elif name in ("head", "face"):
            o.v[i] = (x * 1.10, 1.800 + (y - 1.800) * 1.07, z * 1.07)


def compact(o):
    """merges equal vertices and removes unused ones: file almost halved"""
    seen, v, n = {}, [], []
    for k, (name, faces) in enumerate(o.parts):
        out = []
        for mat, idx in faces:
            new = []
            for i in idx:
                key = tuple(round(c, 5) for c in o.v[i - 1]) + tuple(round(c, 2) for c in o.n[i - 1])
                if key not in seen:
                    v.append(o.v[i - 1]); n.append(o.n[i - 1])
                    seen[key] = len(v)
                new.append(seen[key])
            if len(set(new)) == len(new):
                out.append((mat, new))
        out.sort(key=lambda f: f[0])                                 # fewer usemtl lines
        o.parts[k] = (name, out)
    o.v, o.n = v, n


def check(o):
    """the game moves parts by name and rests the feet at y=0"""
    want = {"hips", "torso", "belly", "shoulders", "chest", "head", "face", "sleeveR", "forearmL"}
    want |= {p + s for p in ("thigh", "shin", "uparm", "hand") for s in "LR"}
    assert {n for n, _ in o.parts} == want and all(f for _, f in o.parts)
    ys = [p[1] for p in o.v]
    assert abs(min(ys)) < 0.005 and 1.88 < max(ys) < 2.00, (min(ys), max(ys))
    assert len(g.MATS) <= 32                                         # limit of the loader in src/model.c
    assert all(mat in g.MATS for _, faces in o.parts for mat, _ in faces)
    assert all(math.isfinite(c) for p in o.v + o.n for c in p)


if __name__ == "__main__":
    g.MATS.clear()
    g.MATS.update({"skin": (0.56, 0.39, 0.29), "grime1": (0.52, 0.36, 0.265), "grime2": (0.47, 0.32, 0.235),
                   "beard1": (0.45, 0.32, 0.25), "beard2": (0.36, 0.265, 0.215), "lip": (0.48, 0.23, 0.20),
                   "mouth": (0.10, 0.045, 0.04), "blood": (0.36, 0.015, 0.01),
                   "eye": (0.72, 0.70, 0.66), "iris": (0.17, 0.11, 0.06), "dark": (0.020, 0.017, 0.017),
                   "hair0": (0.035, 0.027, 0.023), "hair1": (0.070, 0.050, 0.038), "hair2": (0.120, 0.088, 0.062),
                   "shirt0": (0.085, 0.115, 0.215), "shirt1": (0.098, 0.132, 0.245), "shirt2": (0.112, 0.150, 0.275), "shirt3": (0.126, 0.168, 0.300),
                   "pants0": (0.105, 0.090, 0.075), "pants1": (0.125, 0.108, 0.090), "pants2": (0.145, 0.126, 0.105),
                   "leather": (0.255, 0.125, 0.052), "steel": (0.68, 0.66, 0.60), "gaunt": (0.44, 0.45, 0.50), "button": (0.45, 0.43, 0.40),
                   "boot0": (0.130, 0.082, 0.050), "boot1": (0.165, 0.105, 0.065), "sole": (0.045, 0.040, 0.038)})
    hero = Obj("hero", "tools/gen_hero_model.py", "player")
    body(hero)
    head(hero)
    legs(hero)
    arms(hero)
    proportions(hero)
    compact(hero)
    check(hero)
    hero.write()
