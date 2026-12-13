#!/usr/bin/env python3
"""Generates the wraith model: assets/models/monsters/wraith.obj (+ .mtl).

Final model space: meters, +Y up, front towards +Z, base at y=0.
Parts (pivots and animations in assets/models/monsters/wraith.parts):
  w_cloak   cone cloak, regular rings: the game ripples it
            vertex by vertex ("cloak" animation) and fades it towards the hem
  w_hood    darkness of the hood
  w_skull   skull
  w_eyes    eyes (glowing)
  w_armL/R  outstretched sleeves, w_clawsL/R bony claws ("reach" animation)

Usage:  python3 tools/gen_wraith_model.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_weapon_models import Obj, norm  # noqa: E402

RINGS, SEG = 12, 32
TOP, H = 2.35, 2.3              # cloak top and height


def ellipse_pts(c, rx, ry, n, z):
    return [(c[0] + math.cos(k * 2 * math.pi / n) * rx, c[1] + math.sin(k * 2 * math.pi / n) * ry, z)
            for k in range(n)]


def dome(o, mat, c, rx, ry, rz, n=14, m=6):
    """half ellipsoid facing +Z"""
    def P(i, j):
        th, ph = j * math.pi / 2 / m, i * 2 * math.pi / n
        d = (math.cos(ph) * math.sin(th), math.sin(ph) * math.sin(th), math.cos(th))
        return (c[0] + d[0] * rx, c[1] + d[1] * ry, c[2] + d[2] * rz), norm((d[0] / rx, d[1] / ry, d[2] / rz))
    for i in range(n):
        for j in range(m):
            q = [P(i, j), P(i, j + 1), P(i + 1, j + 1), P(i + 1, j)]
            o.face(mat, [a for a, _ in q][::-1], [b for _, b in q][::-1], lambda p: p)


def ball(o, mat, c, r):
    for s in (1, -1):
        dome(o, mat, c, r, r, s * r, 8, 4)


def wraith():
    o = Obj("wraith", "tools/gen_wraith_model.py", "monsters")
    o.part("w_cloak")
    ring = []
    for r in range(RINGS + 1):
        v = r / RINGS
        row = []
        for k in range(SEG + 1):
            an = k * 2 * math.pi / SEG
            rad = 0.18 + v * 0.62
            tat = v * v * 0.35 * math.sin(k * 16 / SEG * 2.3)   # fixed frayed hem
            p = (math.cos(an) * rad, TOP - v * H + tat, math.sin(an) * rad)
            n = norm((math.cos(an) * 2.3, 0.62, math.sin(an) * 2.3))
            row.append((p, n))
        ring.append(row)
    for r in range(RINGS):
        for k in range(SEG):
            q = [ring[r][k], ring[r][k + 1], ring[r + 1][k + 1], ring[r + 1][k]]
            o.face("cloth", [a for a, _ in q], [b for _, b in q], lambda p: p)
    o.part("w_hood")
    pts = ellipse_pts((0, 1.98), 0.19, 0.22, 16, 0.27)
    o.face("black", pts, [(0, 0, 1)] * 16, lambda p: p)
    o.part("w_skull")
    dome(o, "bone", (0, 1.95, 0.29), 0.11, 0.14, 0.07)
    o.part("w_eyes")
    for s in (-1, 1):
        ball(o, "glow", (s * 0.045, 1.98, 0.37), 0.016)
    for s, nm in ((1, "L"), (-1, "R")):
        sh, hd = (s * 0.32, 1.52, 0.0), (s * 0.22, 1.45, 0.65)
        o.part("w_arm" + nm)
        o.cyl("cloth", sh, hd, 0.13, 0.06, 10)
        o.part("w_claws" + nm)
        for f in range(-2, 3):
            kn = (hd[0] + s * f * 0.05, hd[1] - 0.08, 0.92)
            tip = (hd[0] + s * f * 0.07, hd[1] - 0.22, 0.98)
            o.cyl("bone", hd, kn, 0.011, 0.009, 5)
            o.cyl("bone", kn, tip, 0.009, 0.003, 5)
    o.write()


if __name__ == "__main__":
    import gen_weapon_models as g
    g.MATS.update({"cloth": (0.10, 0.11, 0.14), "bone": (0.62, 0.61, 0.54), "glow": (1.0, 0.15, 0.05)})
    wraith()
