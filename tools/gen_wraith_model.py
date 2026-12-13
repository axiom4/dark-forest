#!/usr/bin/env python3
"""Generates the wraith model: assets/models/monsters/wraith.obj (+ .mtl).

Final model space: meters, +Y up, front towards +Z, base at y=0.
Parts (pivots and animations in assets/models/monsters/wraith.parts):
  w_cloak   folded cloak with a torn hem: the game fades it where it gets
            wider than the body (the hem)
  w_cowl    the hood round the head
  w_hood    darkness of the hood, eye sockets
  w_skull   skull with jaws and teeth
  w_ribs    ribs showing on the chest
  w_eyes    eyes (glowing)
  w_armL/R  outstretched sleeves, w_clawsL/R bony claws ("reach" animation)

Usage:  python3 tools/gen_wraith_model.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_weapon_models import Obj, cross, ident, norm  # noqa: E402

RINGS, SEG = 18, 96
# cloak profile, from the neck down: height, half width, half depth
PROFILE = [(1.80, .15, .14), (1.68, .30, .20), (1.55, .39, .23), (1.20, .31, .23), (.85, .37, .33),
           (.45, .55, .52), (.08, .78, .78)]


def ellipse_pts(c, rx, ry, n, z):
    return [(c[0] + math.cos(k * 2 * math.pi / n) * rx, c[1] + math.sin(k * 2 * math.pi / n) * ry, z)
            for k in range(n)]


def ball(o, mat, c, r):
    ellipsoid(o, mat, c, (r, r, r), 8, 6)


def grid(o, mat, P, nu, nv, inside):
    """surface P(u, v), u and v in 0..1; smooth normals turned away from inside(point)"""
    def N(u, v):
        e = 1e-3
        a, b = P(u + e, v), P(u - e, v)
        c, d = P(u, min(1, v + e)), P(u, max(0, v - e))
        n = norm(cross([a[i] - b[i] for i in range(3)], [c[i] - d[i] for i in range(3)]))
        p, q = P(u, v), inside(P(u, v))
        return n if sum(n[i] * (p[i] - q[i]) for i in range(3)) >= 0 else (-n[0], -n[1], -n[2])
    for i in range(nu):
        for j in range(nv):
            uv = [(i / nu, j / nv), ((i + 1) / nu, j / nv), ((i + 1) / nu, (j + 1) / nv), (i / nu, (j + 1) / nv)]
            pts, nrm = [P(*t) for t in uv], [N(*t) for t in uv]
            g = cross([pts[2][k] - pts[0][k] for k in range(3)], [pts[3][k] - pts[1][k] for k in range(3)])
            if sum(g[k] * sum(n[k] for n in nrm) for k in range(3)) < 0:
                pts, nrm = pts[::-1], nrm[::-1]
            o.face(mat, pts, nrm, ident)


def ellipsoid(o, mat, c, r, nu=14, nv=10):
    def P(u, v):
        a, b = u * 2 * math.pi, .02 + v * (math.pi - .04)
        return (c[0] + r[0] * math.sin(b) * math.cos(a), c[1] + r[1] * math.cos(b), c[2] + r[2] * math.sin(b) * math.sin(a))
    grid(o, mat, P, nu, nv, lambda p: c)


def tube(o, mat, pts, radii, sides=8):
    for i in range(len(pts) - 1):
        o.cyl(mat, pts[i], pts[i + 1], radii[i], radii[i + 1], sides)


def shred(o, mat, a, b, tip):
    """a torn strip of cloth, seen from both sides"""
    n = norm(cross([b[i] - a[i] for i in range(3)], [tip[i] - a[i] for i in range(3)]))
    o.face(mat, [a, b, tip], [n] * 3, ident)
    o.face(mat, [tip, b, a], [(-n[0], -n[1], -n[2])] * 3, ident)


def profile(v):
    """(y, rx, rz) at v = 0 (neck) .. 1 (hem), smoothed through PROFILE"""
    t = v * (len(PROFILE) - 1)
    i = min(int(t), len(PROFILE) - 2)
    f = t - i
    p = [PROFILE[max(0, min(len(PROFILE) - 1, i + k))] for k in (-1, 0, 1, 2)]
    return tuple(.5 * (2 * p[1][j] + (p[2][j] - p[0][j]) * f + (2 * p[0][j] - 5 * p[1][j] + 4 * p[2][j] - p[3][j]) * f * f
                       + (3 * p[1][j] - p[0][j] - 3 * p[2][j] + p[3][j]) * f ** 3) for j in range(3))


def cloak_at(u, v):
    an = u * 2 * math.pi
    y, rx, rz = profile(v)
    # deep folds that open towards the hem, never quite regular
    fold = 1 + (.02 + .15 * v ** 1.4) * math.sin(9 * an + 1.3 * math.sin(2 * an) + 1.5 * v) + .05 * v * math.sin(23 * an)
    # the hem ends in long points with torn notches between them
    saw = abs(((u * 13 + .15 * math.sin(an * 3)) % 1) - .5) * 2
    tat = v ** 5 * (.34 * (1 - saw) + .07 * math.sin(an * 31) - .03)
    return (math.cos(an) * rx * fold, y + tat, math.sin(an) * rz * fold)


HEAD = (0, 2.02, .10)


def cowl_at(u, v):
    """the hood: a shell round the head, open at the front, peaked behind, draped on the shoulders"""
    a = u * 2 * math.pi
    th = .80 + v * 2.25
    sx, sy = math.cos(a), math.sin(a)
    low, up = max(0, -sy), max(0, sy)
    rim = 1 + .06 * math.sin(a * 11) * (1 - v) ** 3
    x = .205 * math.sin(th) * sx * (1 + .55 * low) * rim
    y = .255 * math.sin(th) * sy * rim + .10 * up ** 3 * math.sin(math.pi * v) ** 2
    z = .25 * math.cos(th) - .16 * up ** 2 * math.sin(math.pi * v) ** 4
    return (HEAD[0] + x, HEAD[1] + y, HEAD[2] + z)


def wraith():
    o = Obj("wraith", "tools/gen_wraith_model.py", "monsters")
    o.part("w_cloak")
    grid(o, "cloth", cloak_at, SEG, RINGS, lambda p: (0, p[1], 0))
    o.part("w_cowl")
    grid(o, "hood", cowl_at, 36, 14, lambda p: HEAD)
    o.part("w_hood")                                     # the darkness inside, sockets and nose
    pts = ellipse_pts((0, 2.0), .17, .215, 20, .13)
    o.face("black", pts, [(0, 0, 1)] * 20, ident)
    for s in (-1, 1):
        ellipsoid(o, "black", (s * .042, 2.015, .278), (.031, .027, .018))
    ellipsoid(o, "black", (0, 1.965, .29), (.012, .022, .012), 8, 6)
    o.part("w_skull")
    ellipsoid(o, "bone", (0, 2.035, .19), (.092, .105, .10))                    # cranium
    ellipsoid(o, "bone", (0, 1.955, .225), (.062, .045, .062))                  # upper jaw
    tube(o, "bone", [(-.088, 2.045, .25), (-.045, 2.048, .292), (0, 2.035, .295), (.045, 2.048, .292), (.088, 2.045, .25)],
         [.010, .016, .014, .016, .010], 6)                                     # brow
    for s in (-1, 1):
        ellipsoid(o, "bone", (s * .062, 1.972, .245), (.022, .018, .028), 8, 6)  # cheekbones
    jaw = [(-.062, 1.93, .21), (-.038, 1.862, .27), (0, 1.85, .285), (.038, 1.862, .27), (.062, 1.93, .21)]
    tube(o, "bone", jaw, [.012, .014, .016, .014, .012], 6)                      # hanging lower jaw
    for i in range(-3, 4):
        x, z = i * .014, .287 - .004 * i * i
        o.cyl("bone", (x, 1.93, z), (x, 1.905 - .008 * (abs(i) == 2), z), .0055, .001, 5)
        o.cyl("bone", (x, 1.862, z - .008), (x, 1.884 + .006 * (abs(i) == 2), z - .006), .005, .001, 5)
    o.part("w_eyes")
    for s in (-1, 1):
        ball(o, "glow", (s * .042, 2.015, .296), .012)
    o.part("w_ribs")                                     # seen where the cloak is torn open on the chest
    def front(x, y):                                     # a point just off the cloak
        v = next(k / 200 for k in range(201) if profile(k / 200)[0] <= y)
        _, rx, rz = profile(v)
        return (x, y, rz * math.sqrt(max(0, 1 - (x / rx) ** 2)) * 1.07 + .012)
    tube(o, "bone", [front(0, y) for y in (1.58, 1.46, 1.34, 1.24)], [.022, .019, .015, .008], 6)
    for k, (y, w) in enumerate([(1.55, .17), (1.47, .18), (1.39, .165), (1.31, .14), (1.23, .10)]):
        for s in (-1, 1):
            tube(o, "bone", [front(s * w * t, y - .075 * t * t) for t in (0, .35, .7, 1)], [.014, .013, .010, .004], 6)
    for s, nm in ((1, "L"), (-1, "R")):
        sh, el, wr = (s * .27, 1.56, -.18), (s * .37, 1.40, .27), (s * .24, 1.45, .58)
        o.part("w_arm" + nm)
        tube(o, "cloth", [sh, el, wr], [.115, .095, .135], 14)                   # sleeve, wide at the cuff
        ellipsoid(o, "cloth", el, (.095, .095, .095), 10, 8)
        for k in range(9):                                                       # torn cuff and hanging cloth
            a0, a1 = [math.pi * (1 + k / 9 + j / 9 * 1.0) for j in (0, 1)]
            rim = [(wr[0] + .132 * math.cos(a), wr[1] + .132 * math.sin(a), wr[2]) for a in (a0, a1)]
            drop = .10 + .16 * ((k * 5) % 7) / 7 * math.sin(math.pi * (k + .5) / 9) + .05 * (k % 2)
            mid = [(rim[0][i] + rim[1][i]) / 2 for i in range(3)]
            shred(o, "cloth", rim[0], rim[1], (mid[0], mid[1] - drop, mid[2] - .06))
        o.part("w_claws" + nm)
        hd = (s * .22, 1.45, .74)
        for off in (-.022, .022):                                                # radius and ulna
            o.cyl("bone", (wr[0] + off, wr[1], wr[2] - .08), (hd[0] + off * .7, hd[1], hd[2]), .019, .015, 7)
        ellipsoid(o, "bone", (hd[0], hd[1] - .005, hd[2] + .02), (.048, .022, .042), 10, 8)
        for f in range(-2, 2):
            x = hd[0] + s * (f + .5) * .030
            long = 1 - .12 * abs(f + .5)
            pts = [(x, hd[1], hd[2] + .03), (x + s * (f + .5) * .018, hd[1] + .012, hd[2] + .03 + .11 * long),
                   (x + s * (f + .5) * .030, hd[1] - .045, hd[2] + .03 + .19 * long),
                   (x + s * (f + .5) * .036, hd[1] - .135 * long, hd[2] + .03 + .215 * long)]
            tube(o, "bone", pts, [.016, .013, .010, .0015], 6)
            for p, r in zip(pts[1:3], (.016, .013)):
                ball(o, "bone", p, r)                                            # knuckles
        thumb = [(hd[0] - s * .04, hd[1] - .01, hd[2]), (hd[0] - s * .095, hd[1] - .04, hd[2] + .07),
                 (hd[0] - s * .09, hd[1] - .11, hd[2] + .12)]
        tube(o, "bone", thumb, [.016, .011, .0015], 6)
    o.write()


if __name__ == "__main__":
    import gen_weapon_models as g
    g.MATS.update({"cloth": (0.10, 0.11, 0.14), "hood": (0.07, 0.075, 0.10), "black": (0.0, 0.0, 0.0), "bone": (0.62, 0.61, 0.54), "glow": (1.0, 0.15, 0.05)})
    wraith()
