#!/usr/bin/env python3
"""Generates the weapon OBJ+MTL models: assets/models/weapons/w_axe, w_pistol, w_shotgun.

Pure Python (no Blender), but the files open and edit in Blender.
Each animated part is a separate OBJ object ("o name"): the C code moves it
around fixed pivots, so keep names and origins if you edit the models.

Game coordinates: meters, +Y up, barrel/edge towards -Z. As for monsters,
the loader rotates by 180° around Y, so here we write (-x, y, -z).

Parts:
  w_pistol:  Colt-style revolver: frame, grip, cylinder (centered
             on the axis, rotates around Z), hammer (pivot at origin),
             gate, round (centered cartridge)
  w_shotgun: receiver, stock, barrels and forend (hinge at y=0.05 z=-0.075),
             rimL, rimR, shell (centered at origin)
  w_axe:     handle, head, blood

Usage:  python3 tools/gen_weapon_models.py
"""
import math
import os

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "models")

MATS = {
    "metal": (0.30, 0.31, 0.34), "darkm": (0.14, 0.14, 0.16), "wood": (0.38, 0.24, 0.13),
    "grip": (0.22, 0.14, 0.09), "black": (0.06, 0.06, 0.06), "hole": (0.02, 0.02, 0.02),
    "brass": (0.75, 0.60, 0.30), "lead": (0.42, 0.42, 0.44), "red": (0.55, 0.10, 0.08), "steel": (0.50, 0.52, 0.56),
    "blood": (0.20, 0.03, 0.03), "wrap": (0.18, 0.12, 0.08),
    # Colt: base colors; rust and grain come from the gun_rust and old_wood textures
    "csteel": (0.25, 0.25, 0.26), "cdark": (0.17, 0.17, 0.18), "cwood": (0.30, 0.20, 0.13),
    "cblue": (0.19, 0.19, 0.21), "edge": (0.50, 0.51, 0.53),
}


def rotx(deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return lambda p: (p[0], p[1] * c - p[2] * s, p[1] * s + p[2] * c)


def chain(*fs):
    def f(p):
        for g in reversed(fs):          # like glTranslate/glRotate: the last one is applied first
            p = g(p)
        return p
    return f


def tr(x, y, z):
    return lambda p: (p[0] + x, p[1] + y, p[2] + z)


ident = lambda p: p


class Obj:
    def __init__(self, name, src="tools/gen_weapon_models.py", kind="weapons"):   # kind: subfolder of assets/models
        self.kind = kind
        self.name, self.src, self.v, self.n, self.parts = name, src, [], [], []

    def part(self, name):
        self.cur = []
        self.parts.append((name, self.cur))

    def face(self, mat, pts, nrm, xf):
        """pts: vertices counterclockwise seen from outside; nrm: one normal per vertex."""
        idx = []
        for p, n in zip(pts, nrm):
            p2 = xf(p)
            o = xf((0, 0, 0))
            q = xf(n)
            n2 = (q[0] - o[0], q[1] - o[1], q[2] - o[2])    # rotation only
            self.v.append(p2)
            self.n.append(n2)
            idx.append(len(self.v))
        self.cur.append((mat, idx))

    def poly(self, mat, pts, n, xf):
        """flat face with normal n; orders the vertices counterclockwise towards n"""
        if dot(cross(sub(pts[1], pts[0]), sub(pts[2], pts[0])), n) < 0:
            pts = pts[::-1]
        self.face(mat, pts, [n] * len(pts), xf)

    def box(self, mat, c, h, xf=ident, bevel=0.003):
        """box with chamfered edges: 6 faces, 12 chamfers, 8 corner triangles.
        The chamfer shrinks on thin pieces (at most 40% of the shortest side)."""
        cx, cy, cz = c
        b = min(bevel, 0.4 * min(h))
        H = h
        P = lambda q: (cx + q[0], cy + q[1], cz + q[2])
        for ax in range(3):                                   # faces
            u, w = [(1, 2), (2, 0), (0, 1)][ax]
            for s in (-1, 1):
                pts = []
                for su, sw in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                    q = [0, 0, 0]
                    q[ax] = s * H[ax]; q[u] = su * (H[u] - b); q[w] = sw * (H[w] - b)
                    pts.append(P(q))
                n = [0, 0, 0]; n[ax] = s
                self.poly(mat, pts, tuple(n), xf)
        if b <= 0:
            return
        for e in range(3):                                    # chamfers along axis e
            a1, a2 = [(1, 2), (2, 0), (0, 1)][e]
            for s1 in (-1, 1):
                for s2 in (-1, 1):
                    pts = []
                    for se in (-1, 1):
                        q1 = [0, 0, 0]; q1[e] = se * (H[e] - b); q1[a1] = s1 * H[a1]; q1[a2] = s2 * (H[a2] - b)
                        q2 = [0, 0, 0]; q2[e] = se * (H[e] - b); q2[a1] = s1 * (H[a1] - b); q2[a2] = s2 * H[a2]
                        pts += [P(q1), P(q2)]
                    pts = [pts[0], pts[1], pts[3], pts[2]]
                    n = [0, 0, 0]; n[a1] = s1; n[a2] = s2
                    self.poly(mat, pts, norm(tuple(n)), xf)
        for sx in (-1, 1):                                    # corners
            for sy in (-1, 1):
                for sz in (-1, 1):
                    sg = (sx, sy, sz)
                    pts = []
                    for k in range(3):
                        q = [sg[i] * (H[i] - b) for i in range(3)]
                        q[k] = sg[k] * H[k]
                        pts.append(P(q))
                    self.poly(mat, pts, norm(sg), xf)

    def cyl(self, mat, p0, p1, r0, r1, sides, xf=ident, caps=True):
        d = [p1[i] - p0[i] for i in range(3)]
        L = math.sqrt(sum(x * x for x in d))
        d = [x / L for x in d]
        a = (0, 1, 0) if abs(d[1]) < 0.9 else (1, 0, 0)
        u = norm(cross(d, a))
        w = cross(d, u)
        ring = []
        for k in range(sides):
            an = k * 2 * math.pi / sides
            ring.append([u[i] * math.cos(an) + w[i] * math.sin(an) for i in range(3)])
        for k in range(sides):
            n0, n1 = ring[k], ring[(k + 1) % sides]
            pts = [tuple(p0[i] + n0[i] * r0 for i in range(3)), tuple(p1[i] + n0[i] * r1 for i in range(3)),
                   tuple(p1[i] + n1[i] * r1 for i in range(3)), tuple(p0[i] + n1[i] * r0 for i in range(3))]
            nrm = [tuple(n0), tuple(n0), tuple(n1), tuple(n1)]
            if dot(cross(sub(pts[1], pts[0]), sub(pts[3], pts[0])), n0) < 0:
                pts.reverse(); nrm.reverse()
            self.face(mat, pts, nrm, xf)
        if caps:
            for p, r, s in ((p0, r0, -1), (p1, r1, 1)):
                pts = [tuple(p[i] + ring[k][i] * r for i in range(3)) for k in range(sides)]
                nd = tuple(x * s for x in d)
                if dot(cross(sub(pts[1], pts[0]), sub(pts[2], pts[0])), nd) < 0:
                    pts.reverse()
                self.face(mat, pts, [nd] * sides, xf)

    def prism(self, mat, prof, x0, x1, xf=ident):
        """(y,z) profile extruded along X between x0 and x1 (axe blade)"""
        n = len(prof)
        for x, s in ((x1, 1), (x0, -1)):
            pts = [(x, y, z) for y, z in prof]
            if dot(cross(sub(pts[1], pts[0]), sub(pts[2], pts[0])), (s, 0, 0)) < 0:
                pts.reverse()
            self.face(mat, pts, [(s, 0, 0)] * n, xf)
        for k in range(n):
            (y0, z0), (y1, z1) = prof[k], prof[(k + 1) % n]
            nn = norm((0, z1 - z0, -(y1 - y0)))
            pts = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z1), (x0, y1, z1)]
            if dot(cross(sub(pts[1], pts[0]), sub(pts[3], pts[0])), nn) < 0:
                pts.reverse()
            c = [sum(p[i] for p in prof) / n for i in range(2)]
            if (y0 - c[0]) * nn[1] + (z0 - c[1]) * nn[2] < 0:
                nn = tuple(-x for x in nn)
            self.face(mat, pts, [nn] * 4, xf)

    def write(self):
        os.makedirs(os.path.join(OUT, self.kind), exist_ok=True)
        base = os.path.join(OUT, self.kind, self.name)
        with open(base + ".mtl", "w") as f:
            for m, c in MATS.items():
                f.write("newmtl %s\nKd %.3f %.3f %.3f\n\n" % (m, *c))
        with open(base + ".obj", "w") as f:
            f.write("# %s generated by %s\nmtllib %s.mtl\n" % (self.name, self.src, self.name))
            for x, y, z in self.v:
                f.write("v %.5f %.5f %.5f\n" % (-x, y, -z))
            for x, y, z in self.n:
                l = math.sqrt(x * x + y * y + z * z) or 1
                f.write("vn %.4f %.4f %.4f\n" % (-x / l, y / l, -z / l))
            for name, faces in self.parts:
                f.write("o %s\n" % name)
                last = None
                for mat, idx in faces:
                    if mat != last:
                        f.write("usemtl %s\n" % mat)
                        last = mat
                    # the flip (-x,-z) is a rotation: vertex order stays valid
                    f.write("f " + " ".join("%d//%d" % (i, i) for i in idx) + "\n")
        print("wrote", base + ".obj", len(self.v), "vertices")


def sub(a, b): return tuple(a[i] - b[i] for i in range(3))
def dot(a, b): return sum(a[i] * b[i] for i in range(3))
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def norm(a):
    l = math.sqrt(dot(a, a))
    return tuple(x / l for x in a)


def sweep(o, mat, pts, r, sides=10, xf=ident, caps=True):
    """smooth tube along a polyline (rings oriented on the average tangent)"""
    rings = []
    for i, p in enumerate(pts):
        a, b = pts[max(0, i - 1)], pts[min(len(pts) - 1, i + 1)]
        t = norm(sub(b, a))
        u = norm(cross(t, (1, 0, 0) if abs(t[0]) < 0.9 else (0, 1, 0)))
        w = cross(t, u)
        ring = []
        for k in range(sides):
            c, sn = math.cos(k * 2 * math.pi / sides), math.sin(k * 2 * math.pi / sides)
            n = tuple(u[j] * c + w[j] * sn for j in range(3))
            ring.append((tuple(p[j] + n[j] * r for j in range(3)), n))
        rings.append(ring)
    for r0, r1 in zip(rings, rings[1:]):
        for k in range(sides):
            q = [r0[k], r0[(k + 1) % sides], r1[(k + 1) % sides], r1[k]]
            pts4, nr = [a for a, _ in q], [b for _, b in q]
            if dot(cross(sub(pts4[1], pts4[0]), sub(pts4[3], pts4[0])), nr[0]) < 0:
                pts4.reverse(); nr.reverse()
            o.face(mat, pts4, nr, xf)
    if caps:
        for ring, end, nb in ((rings[0], pts[0], pts[1]), (rings[-1], pts[-1], pts[-2])):
            o.poly(mat, [a for a, _ in ring], norm(sub(end, nb)), xf)


def lathe(o, mat, prof, sides, xf=ident):
    """solid of revolution around the Z axis: prof = [(z, r), ...]"""
    for (z0, r0), (z1, r1) in zip(prof, prof[1:]):
        if r0 == 0 and r1 == 0:
            continue
        dz, dr = z1 - z0, r1 - r0
        l = math.hypot(dz, dr) or 1
        for k in range(sides):
            a0, a1 = k * 2 * math.pi / sides, (k + 1) * 2 * math.pi / sides
            P = lambda z, r, a: (math.cos(a) * r, math.sin(a) * r, z)
            N = lambda a: (math.cos(a) * dz / l, math.sin(a) * dz / l, -dr / l)
            pts = [P(z0, r0, a0), P(z0, r0, a1), P(z1, r1, a1), P(z1, r1, a0)]
            nr = [N(a0), N(a1), N(a1), N(a0)]
            if r0 == 0 or r1 == 0:                      # tip: triangle
                pts, nr = (pts[1:], nr[1:]) if r0 == 0 else (pts[:3], nr[:3])
            # the profile normal points outwards if the profile turns the right way: correct using the center
            c = (0, 0, (z0 + z1) / 2)
            m = tuple(sum(p[i] for p in pts) / len(pts) for i in range(3))
            if dot(sub(m, c), nr[0]) < 0 and abs(dz) > 1e-9:
                nr = [tuple(-x for x in n) for n in nr]
            if abs(dz) < 1e-9:                          # flat face
                nr = [(0, 0, -1 if dr > 0 else 1)] * len(pts)
            if dot(cross(sub(pts[1], pts[0]), sub(pts[2], pts[0])), nr[0]) < 0:
                pts.reverse(); nr.reverse()
            o.face(mat, pts, nr, xf)


def pistol():
    """single-action revolver like the 1873 Colt (7.5" barrel), no decorations.
    Barrel axis y=0.078, cylinder centered at (0, 0.064, -0.0335).
    Rust and grain come from the gun_rust / old_wood textures (shader)."""
    o = Obj("w_pistol")
    grip = chain(tr(0, 0.02, 0), rotx(-12))
    yb, yc = 0.078, 0.064
    at = tr
    o.part("frame")
    # recoil shield: disc around the back of the cylinder, blended into the backstrap
    lathe(o, "csteel", [(0.0, 0.0), (0.0, 0.0225), (-0.002, 0.0235), (-0.011, 0.0235), (-0.013, 0.0215), (-0.013, 0.0)],
          32, at(0, yc, 0.0))
    o.box("csteel", (0, 0.043, -0.004), (0.0115, 0.010, 0.008), bevel=0.004)
    o.box("csteel", (0, 0.0885, -0.031), (0.0072, 0.0034, 0.033), bevel=0.0025)  # top strap with rear sight notch
    o.box("cdark", (0, 0.0921, -0.010), (0.0013, 0.0004, 0.014))
    o.box("csteel", (0, 0.0365, -0.034), (0.0108, 0.0055, 0.024), bevel=0.003)   # bottom of the frame
    o.box("csteel", (0, 0.062, -0.0595), (0.0105, 0.021, 0.0055), bevel=0.0035)  # front of the frame
    lathe(o, "csteel", [(-0.054, 0.0), (-0.054, 0.0108), (-0.065, 0.0108), (-0.065, 0.0)], 24, at(0, yb, 0))
    o.box("csteel", (0, 0.052, 0.013), (0.0108, 0.017, 0.011), bevel=0.005)      # backstrap above the grip
    # barrel with muzzle crown and blade front sight
    lathe(o, "csteel", [(-0.064, 0.0), (-0.064, 0.0090), (-0.250, 0.0086), (-0.2555, 0.0083), (-0.2565, 0.0060),
                        (-0.2565, 0.0)], 28, at(0, yb, 0))
    o.cyl("hole", (0, yb, -0.2566), (0, yb, -0.2569), 0.0050, 0.0050, 16)
    o.prism("csteel", [(yb + 0.008, -0.2535), (yb + 0.0135, -0.249), (yb + 0.0135, -0.244), (yb + 0.008, -0.239)],
            -0.0011, 0.0011)
    # ejector housing with rod and button, cylinder pin
    ex = at(0.0068, yc + 0.0018, 0)
    lathe(o, "csteel", [(-0.064, 0.0), (-0.064, 0.0048), (-0.150, 0.0048), (-0.156, 0.0040), (-0.156, 0.0)], 16, ex)
    o.cyl("cdark", (0.0068, yc + 0.0018, -0.156), (0.0068, yc + 0.0018, -0.163), 0.0022, 0.0022, 10)
    lathe(o, "cdark", [(-0.163, 0.0), (-0.163, 0.0050), (-0.1665, 0.0050), (-0.1675, 0.0035), (-0.1675, 0.0)], 14, ex)
    lathe(o, "cdark", [(-0.0655, 0.0), (-0.0655, 0.0040), (-0.0715, 0.0040), (-0.0725, 0.0028), (-0.0725, 0.0)], 14,
          at(0, yc, 0))
    for y, z in ((0.050, -0.022), (0.040, 0.004), (0.054, 0.020), (yc - 0.012, -0.060)):    # screws
        o.cyl("cdark", (-0.0109, y, z), (-0.0116, y, z), 0.0024, 0.0024, 12)
        o.box("hole", (-0.0117, y, z), (0.0002, 0.0003, 0.0019))
    # trigger guard and trigger: smooth tubes
    gc, gr = (0.021, -0.043), 0.0185
    ring = [(0, gc[0] - gr * math.sin(math.radians(a)), gc[1] - gr * math.cos(math.radians(a))) for a in range(-10, 191, 10)]
    sweep(o, "csteel", [(0, 0.033, ring[0][2])] + ring + [(0, 0.033, ring[-1][2])], 0.0024, 12)
    trig = [(0, 0.033 - v * 0.027, -0.041 - 0.009 * math.sin(v * 2.2)) for v in (0.0, 0.25, 0.5, 0.75, 1.0)]
    sweep(o, "cdark", trig, 0.0022, 8)
    o.part("grip")
    # plow handle grip: superellipse sections along a curved spine; wooden grip panels
    rows, NR, NS = [], 24, 28
    for k in range(NS + 1):
        v = k / NS
        y = 0.016 - v * 0.112
        z = 0.008 + 0.010 * v * v + 0.005 * max(0.0, v - 0.86) / 0.14
        hw, hd = 0.0148 + 0.0022 * v, 0.0225 + 0.0032 * v * v
        row = []
        for i in range(NR + 1):
            a = i * 2 * math.pi / NR
            c, sn = math.cos(a), math.sin(a)
            e = 0.7                                                 # superellipse: flat sides, round edges
            px_ = math.copysign(abs(c) ** e, c) * hw
            pz_ = math.copysign(abs(sn) ** e, sn) * hd
            nn = norm((math.copysign(abs(c) ** (2 - e), c) / hw + 1e-9, 0.0, math.copysign(abs(sn) ** (2 - e), sn) / hd))
            row.append(((px_, y, z + pz_), nn))
        rows.append(row)
    for r0, r1 in zip(rows, rows[1:]):
        for i in range(NR):
            q = [r0[i], r0[i + 1], r1[i + 1], r1[i]]
            pts4, nr = [a for a, _ in q], [b for _, b in q]
            if dot(cross(sub(pts4[1], pts4[0]), sub(pts4[3], pts4[0])), nr[0]) < 0:
                pts4.reverse(); nr.reverse()
            side = abs(sum(n[0] for n in nr) / 4) > 0.6
            o.face("cwood" if side else "csteel", pts4, nr, grip)
    o.poly("csteel", [a for a, _ in rows[-1][:-1]], (0, -1, 0), grip)
    o.part("cylinder")                                                             # centered on the axis, rotates around Z
    lathe(o, "csteel", [(0.0205, 0.0), (0.0205, 0.0195), (0.0195, 0.0210), (-0.0185, 0.0210), (-0.0205, 0.0192),
                        (-0.0205, 0.0)], 40)
    for k in range(6):
        a = math.radians(30 + k * 60)
        cx, cy = math.cos(a) * 0.0128, math.sin(a) * 0.0128
        o.cyl("hole", (cx, cy, -0.0206), (cx, cy, -0.0209), 0.0050, 0.0050, 14)    # chambers
        lathe(o, "brass", [(0.0205, 0.0), (0.0205, 0.0058), (0.0212, 0.0058), (0.0214, 0.0048), (0.0214, 0.0)], 14,
              at(cx, cy, 0))                                                       # case heads
        o.cyl("cdark", (cx, cy, 0.0214), (cx, cy, 0.0216), 0.0016, 0.0016, 8)      # primer
        b = math.radians(k * 60)
        o.box("hole", (math.cos(b) * 0.0209, math.sin(b) * 0.0209, 0.007), (0.0011, 0.0011, 0.0028))   # notches
    o.part("hammer")                                                               # pivot at origin, cocked
    o.box("csteel", (0, 0.010, 0.005), (0.0046, 0.013, 0.0065), bevel=0.003)
    sweep(o, "csteel", [(0, 0.017, 0.006), (0, 0.025, 0.010), (0, 0.030, 0.016), (0, 0.032, 0.024), (0, 0.0322, 0.028)],
          0.0046, 14)
    for k in range(5):
        o.box("cdark", (0, 0.0362 - k * 0.0002, 0.014 + k * 0.0028), (0.0034, 0.0004, 0.0005))
    o.part("gate")                                                                 # loading gate (on the right)
    o.box("csteel", (0, 0.009, 0), (0.0018, 0.009, 0.0052), bevel=0.0014)
    o.part("round")                                                                # cartridge, centered, points towards -Z
    lathe(o, "brass", [(0.019, 0.0), (0.019, 0.0065), (0.017, 0.0065), (0.017, 0.0057), (-0.012, 0.0057),
                       (-0.012, 0.0)], 14)
    lathe(o, "lead", [(-0.012, 0.0), (-0.012, 0.0055), (-0.018, 0.0050), (-0.022, 0.0028), (-0.0225, 0.0)], 14)
    o.write()


def shell(o, xf=ident):
    o.cyl("red", (0, 0, 0), (0, 0, -0.06), 0.0105, 0.0105, 7, xf)
    o.cyl("brass", (0, 0, 0.008), (0, 0, 0), 0.012, 0.012, 7, xf)


def tube(o, mat, pts, rads, sides=20, ref=(1, 0, 0), xf=ident, caps=True):
    """tube along a polyline with superellipse section: rads[i] = (ru, rw, e),
    ru along ref (projected), rw along the other axis; e < 1 = flat sides"""
    rings = []
    for i, p in enumerate(pts):
        a, b = pts[max(0, i - 1)], pts[min(len(pts) - 1, i + 1)]
        t = norm(sub(b, a))
        u = norm(sub(ref, tuple(t[k] * dot(ref, t) for k in range(3))))
        w = cross(t, u)
        ru, rw, e = rads[i]
        ring = []
        for k in range(sides):
            an = k * 2 * math.pi / sides
            c, s = math.cos(an), math.sin(an)
            pu, pw = math.copysign(abs(c) ** e, c) * ru, math.copysign(abs(s) ** e, s) * rw
            nu = math.copysign(abs(c) ** (2 - e), c) / max(ru, 1e-6)
            nw = math.copysign(abs(s) ** (2 - e), s) / max(rw, 1e-6)
            ring.append((tuple(p[j] + u[j] * pu + w[j] * pw for j in range(3)),
                         norm(tuple(u[j] * nu + w[j] * nw for j in range(3)))))
        rings.append(ring)
    for r0, r1 in zip(rings, rings[1:]):
        for k in range(sides):
            q = [r0[k], r0[(k + 1) % sides], r1[(k + 1) % sides], r1[k]]
            pts4, nr = [a for a, _ in q], [b for _, b in q]
            if dot(cross(sub(pts4[1], pts4[0]), sub(pts4[3], pts4[0])), nr[0]) < 0:
                pts4.reverse(); nr.reverse()
            o.face(mat, pts4, nr, xf)
    if caps:
        for ring, end, nb in ((rings[0], pts[0], pts[1]), (rings[-1], pts[-1], pts[-2])):
            o.poly(mat, [a for a, _ in ring], norm(sub(end, nb)), xf)


def smooth01(a, b, x):
    t = max(0.0, min(1.0, (x - a) / (b - a)))
    return t * t * (3 - 2 * t)


def axe_handle_z(y):
    """handle axis: tilted and with the belly of bent wood"""
    return 0.02 - 0.14 * (y + 0.08) + 0.010 * math.sin(math.pi * (y + 0.08) / 0.56)


def axe_head(o, E, tilt):
    """forged head in the y-z plane: star-shaped profile around C, thickness
    tapering from the eye (3.7 cm) to the edge (1-2 mm); bright honed band, blood"""
    out = [(0.030, 0.045), (0.034, 0.020), (0.034, -0.020), (0.030, -0.045), (0.0, -0.050), (-0.03, -0.048),
           (-0.07, -0.052), (-0.12, -0.068), (-0.17, -0.095), (-0.205, -0.125), (-0.222, -0.100), (-0.235, -0.050),
           (-0.240, 0.0), (-0.238, 0.040), (-0.230, 0.075), (-0.20, 0.072), (-0.15, 0.062), (-0.10, 0.055),
           (-0.05, 0.050), (0.0, 0.050)]
    # resample the closed outline by arc length
    L = [0.0]
    cl = out + [out[0]]
    for a, b in zip(cl, cl[1:]):
        L.append(L[-1] + math.dist(a, b))
    M = 84
    O = []
    for k in range(M):
        s = L[-1] * k / M
        i = next(j for j in range(len(L) - 1) if L[j + 1] >= s)
        f = (s - L[i]) / (L[i + 1] - L[i])
        O.append((cl[i][0] + (cl[i + 1][0] - cl[i][0]) * f, cl[i][1] + (cl[i + 1][1] - cl[i][1]) * f))
    C = (-0.10, -0.005)
    th = lambda dz: 0.0007 + 0.0178 * smooth01(-0.235, -0.03, dz) ** 1.6
    ct, st = math.cos(tilt), math.sin(tilt)

    def P(dz, dy, x):                                          # head plane → game, rotated with the handle
        return (x, E[1] + dy * ct - dz * st, E[2] + dz * ct + dy * st)
    K = 12
    for side in (1, -1):
        G = [[None] * M for _ in range(K + 1)]
        for k in range(K + 1):
            s = (k / K) ** 0.85
            for j in range(M):
                dz, dy = C[0] + s * (O[j][0] - C[0]), C[1] + s * (O[j][1] - C[1])
                G[k][j] = (dz, dy)
        def V(k, j):
            dz, dy = G[k][j]
            return P(dz, dy, side * th(dz))
        def N(k, j):
            if k == 0:
                return (side, 0.0, 0.0)
            a = sub(V(min(K, k + 1), j), V(k - 1, j))
            b = sub(V(k, (j + 1) % M), V(k, (j - 1) % M))
            n = norm(cross(a, b))
            return n if n[0] * side > 0 else tuple(-x for x in n)
        for k in range(K):
            for j in range(M):
                q = [(k, j), (k, (j + 1) % M), (k + 1, (j + 1) % M), (k + 1, j)]
                dz = G[k + 1][j][0]
                mat = "edge" if k >= K - 2 and dz < -0.195 else "csteel"
                pts = [V(*a) for a in q]
                nr = [N(*a) for a in q]
                if k == 0:
                    pts, nr = pts[1:], nr[1:]
                if dot(cross(sub(pts[1], pts[0]), sub(pts[2], pts[0])), nr[0]) < 0:
                    pts.reverse(); nr.reverse()
                o.face(mat, pts, nr, ident)
    for j in range(M):                                          # rim: from the thin edge to the flat poll
        a, b = O[j], O[(j + 1) % M]
        d = (b[0] - a[0], b[1] - a[1])
        nn = norm(sub(P(a[0] + d[1], a[1] - d[0], 0), P(a[0], a[1], 0)))
        pts = [P(a[0], a[1], th(a[0])), P(b[0], b[1], th(b[0])), P(b[0], b[1], -th(b[0])), P(a[0], a[1], -th(a[0]))]
        mat = "edge" if a[0] < -0.195 else "csteel"
        if dot(cross(sub(pts[1], pts[0]), sub(pts[2], pts[0])), nn) < 0:
            pts.reverse()
        o.face(mat, pts, [nn] * 4, ident)
    return P, th


def axe():
    """old lumberjack axe: curved ash handle with oval section and
    flared knob, forged head with poll, eye, tapered cheeks, beard and
    honed curved edge; wedge on top, dried blood on the blade"""
    o = Obj("w_axe")
    o.part("handle")
    ys = [-0.088, -0.086, -0.082, -0.076, -0.066, -0.05, -0.03, 0.0, 0.05, 0.10, 0.16, 0.22, 0.28, 0.34, 0.40, 0.45,
          0.472, 0.478]
    rad = {-0.088: (0.008, 0.012), -0.086: (0.0145, 0.019), -0.082: (0.0150, 0.0215), -0.076: (0.0145, 0.0215),
           -0.066: (0.0132, 0.0198), -0.05: (0.0122, 0.0182), -0.03: (0.0118, 0.0176), 0.0: (0.0117, 0.0175),
           0.05: (0.0116, 0.0173), 0.10: (0.0114, 0.0170), 0.16: (0.0111, 0.0163), 0.22: (0.0107, 0.0156),
           0.28: (0.0105, 0.0152), 0.34: (0.0106, 0.0152), 0.40: (0.0110, 0.0150), 0.45: (0.0110, 0.0150),
           0.472: (0.0105, 0.0145), 0.478: (0.007, 0.010)}
    pts = [(0.0, y, axe_handle_z(y)) for y in ys]
    tube(o, "cwood", pts, [(rad[y][0], rad[y][1], 0.9) for y in ys], 22, ref=(1, 0, 0))
    o.box("cdark", (0, 0.4755, axe_handle_z(0.4755)), (0.0016, 0.003, 0.0125), bevel=0.0008)   # wedge
    o.part("head")
    yE = 0.405
    E = (0.0, yE, axe_handle_z(yE))
    tilt = math.atan2(axe_handle_z(yE + 0.01) - axe_handle_z(yE - 0.01), 0.02)
    P, th = axe_head(o, E, -tilt)
    o.part("blood")                                             # dried blood on both cheeks
    rnd = __import__("random").Random(9)
    for side in (1, -1):
        for cz, cy, R in ((-0.185, -0.01, 0.030), (-0.205, 0.035, 0.016), (-0.16, -0.05, 0.014)):
            ring = []
            for k in range(18):
                a = k * 2 * math.pi / 18
                r = R * rnd.uniform(0.55, 1.05) * (1.6 if math.sin(a) < -0.7 else 1.0)   # drips at the bottom
                dz, dy = cz + math.cos(a) * r, cy + math.sin(a) * r
                dz = max(dz, -0.232)
                ring.append(P(dz, dy, side * (th(dz) + 0.0005)))
            c = P(cz, cy, side * (th(cz) + 0.0005))
            for k in range(18):
                tri = [c, ring[k], ring[(k + 1) % 18]]
                o.poly("blood", tri, (side, 0.0, 0.0), ident)
    o.write()


def shotgun():
    """side-by-side double barrel with external hammers, break action: browned barrels
    with rib and reinforced breech, action with rounded shoulders, opening
    lever, swan-neck hammers, trigger guard and two triggers; English-style
    stock with slim wrist and buttplate; thin forend"""
    o = Obj("w_shotgun")
    o.part("receiver")
    zs = [-0.075, -0.07, -0.03, 0.02, 0.055, 0.066]
    tube(o, "cblue", [(0, 0.056, z) for z in zs],
         [(0.029, 0.034, 0.32), (0.030, 0.034, 0.32), (0.030, 0.034, 0.32), (0.030, 0.033, 0.35),
          (0.028, 0.032, 0.4), (0.026, 0.031, 0.45)], 28, ref=(1, 0, 0))
    tube(o, "cblue", [(0, 0.037, z) for z in (-0.13, -0.12, -0.075)], [(0.017, 0.009, 0.5)] * 3, 16)   # action table
    for s in (-1, 1):                                            # rounded shoulders behind the barrels
        lathe(o, "cblue", [(-0.078, 0.0), (-0.078, 0.0205), (-0.070, 0.0225), (-0.060, 0.0195), (-0.052, 0.012),
                           (-0.048, 0.0)], 20, tr(s * 0.019, 0.07, 0))
    tube(o, "cdark", [(0.0, 0.0915, 0.040), (0.006, 0.0915, 0.052), (0.020, 0.091, 0.064), (0.030, 0.090, 0.068)],
         [(0.0045, 0.0026, 0.5)] * 4, 10, ref=(0, 0, 1))         # opening lever
    o.box("cdark", (0, 0.0905, 0.072), (0.003, 0.0015, 0.004), bevel=0.001)   # safety
    for s in (-1, 1):                                            # swan-neck hammers
        tube(o, "cdark", [(s * 0.026, 0.066, 0.030), (s * 0.028, 0.082, 0.036), (s * 0.027, 0.096, 0.047),
                          (s * 0.025, 0.104, 0.060)], [(0.0035, 0.0055, 0.7), (0.0032, 0.005, 0.7),
                                                       (0.003, 0.0045, 0.7), (0.003, 0.004, 0.7)], 10, ref=(1, 0, 0))
        o.box("cdark", (s * 0.025, 0.106, 0.066), (0.0035, 0.0025, 0.007), bevel=0.0015)   # checkered spur
        o.box("cblue", (s * 0.0305, 0.060, 0.040), (0.0012, 0.020, 0.030), bevel=0.001)   # sidelock plate
    guard = [(0, 0.024, -0.008), (0, 0.008, -0.010), (0, -0.003, 0.004), (0, -0.006, 0.028), (0, -0.002, 0.050),
             (0, 0.010, 0.062), (0, 0.022, 0.066), (0, 0.020, 0.100), (0, 0.016, 0.125)]
    sweep(o, "cdark", guard, 0.0026, 10)                         # trigger guard and tang
    for z in (0.010, 0.030):                                     # two triggers
        sweep(o, "cdark", [(0, 0.024, z), (0, 0.012, z - 0.002), (0, 0.003, z + 0.005)], 0.0022, 8)
    o.part("stock")
    secs = [(0.062, 0.056, 0.026, 0.032, 0.5), (0.075, 0.053, 0.020, 0.027, 0.7), (0.10, 0.049, 0.0165, 0.0225, 0.85),
            (0.13, 0.045, 0.0175, 0.026, 0.8), (0.17, 0.036, 0.020, 0.036, 0.75), (0.22, 0.024, 0.0215, 0.046, 0.7),
            (0.265, 0.014, 0.022, 0.053, 0.65), (0.282, 0.012, 0.0215, 0.053, 0.6)]
    tube(o, "cwood", [(0, cy, z) for z, cy, _, _, _ in secs], [(hw, hh, e) for _, _, hw, hh, e in secs], 26,
         ref=(1, 0, 0))
    tube(o, "cdark", [(0, 0.012, 0.282), (0, 0.0115, 0.290)], [(0.0218, 0.0535, 0.6)] * 2, 26, ref=(1, 0, 0))   # buttplate
    o.part("barrels")
    for s in (-1, 1):
        x = s * 0.019
        lathe(o, "cblue", [(-0.0752, 0.0), (-0.0752, 0.0205), (-0.135, 0.0205), (-0.152, 0.0190), (-0.40, 0.0178),
                           (-0.712, 0.0168), (-0.719, 0.0168), (-0.7205, 0.0155), (-0.7205, 0.0)], 26, tr(x, 0.07, 0))
        o.cyl("hole", (x, 0.07, -0.7206), (x, 0.07, -0.7209), 0.0098, 0.0098, 16)          # bores
        o.cyl("hole", (x, 0.07, -0.0749), (x, 0.07, -0.0746), 0.0105, 0.0105, 16)          # chambers
    zz = [-0.078, -0.40, -0.715]
    tube(o, "cdark", [(0, 0.0872, z) for z in zz], [(0.0055, 0.0032, 0.3), (0.0048, 0.0030, 0.3), (0.0040, 0.0028, 0.3)],
         8, ref=(1, 0, 0))                                         # rib
    tube(o, "cdark", [(0, 0.0545, z) for z in (-0.17, -0.715)], [(0.006, 0.004, 0.4)] * 2, 8, ref=(1, 0, 0))
    o.box("cblue", (0, 0.045, -0.105), (0.008, 0.009, 0.026), bevel=0.003)                 # barrel lumps
    lathe(o, "brass", [(-0.0035, 0.0), (-0.0035, 0.0012), (0.0, 0.0022), (0.0035, 0.0012), (0.0035, 0.0)], 10,
          tr(0, 0.0925, -0.705))                                   # bead sight
    o.part("forend")
    fz = [-0.425, -0.418, -0.40, -0.33, -0.26, -0.238, -0.232]
    fr = [(0.010, 0.006, 0.7), (0.018, 0.012, 0.7), (0.026, 0.016, 0.75), (0.028, 0.017, 0.75), (0.027, 0.017, 0.75),
          (0.026, 0.016, 0.7), (0.024, 0.015, 0.7)]
    tube(o, "cwood", [(0, 0.044 + 0.002 * (z + 0.33) / 0.1, z) for z in fz], fr, 22, ref=(1, 0, 0))
    tube(o, "cblue", [(0, 0.045, -0.232), (0, 0.045, -0.212)], [(0.022, 0.012, 0.6)] * 2, 18, ref=(1, 0, 0))   # iron
    for s, n in ((-1, "rimL"), (1, "rimR")):
        o.part(n)
        o.cyl("brass", (s * 0.019, 0.07, -0.072), (s * 0.019, 0.07, -0.078), 0.012, 0.012, 14)
    o.part("shell")
    shell(o)
    o.write()


if __name__ == "__main__":
    pistol()
    shotgun()
    axe()
