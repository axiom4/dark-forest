#!/usr/bin/env python3
"""OBJ+MTL writer and shapes shared by the pure Python generators of the hero and of the monsters
(gen_hero_model.py, gen_wraith_model.py, gen_crow_model.py, gen_bat_model.py).

Game coordinates: meters, +Y up, front towards -Z. The loader rotates by 180 degrees around Y, so
Obj writes (-x, y, -z). The weapons themselves are made in Blender: gen_weapons_blend.py.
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
    """smooth tube along a polyline (rings oriented on the average tangent); r: one radius, or one per point"""
    radii = r if isinstance(r, (list, tuple)) else [r] * len(pts)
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
            ring.append((tuple(p[j] + n[j] * radii[i] for j in range(3)), n))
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
