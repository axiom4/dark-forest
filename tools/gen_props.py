"""The props, as Blender objects: assets/models/props/props.blend and the .obj the game loads (+ props.mtl):
tombstones, boulders, pebble, lantern, stump, log, mushrooms, bones, gate, menhir, mound of the buried; for the church pillar, pew, altar, candelabrum, main door.

If props.blend exists it is only exported again, keeping what was edited by hand; --rebuild makes it
from scratch. The trees are in tools/gen_trees.py. The game expects the pivots and sizes used here:
feet at y = 0, lantern glass at y = 2.22, menhir 2.4 m tall, collisions in src/map.c.

Usage:  blender -b --factory-startup -P tools/gen_props.py [-- --rebuild]
"""
import math
import os
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector, noise

DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets", "models", "props")
BLEND = os.path.join(DIR, "props.blend")
UP = Vector((0, 1, 0))                      # game coordinates, +Y up, everywhere but in the Blender mesh
# material -> texture in assets/textures, emission, texture repeats per meter
MATS = {"stone": ("stone", None, 0.9), "rock": ("rock", None, 0.7), "bark": ("bark", None, 1.0),
        "wood": ("old_wood", None, 1.2), "iron": ("gun_rust", None, 2.0), "earth": ("white", None, 1.0),     # no texture: the mound is drawn without
        "plain": ("white", None, 1.0), "glow": ("white", (0.25, 0.93, 0.75), 1.0)}
MOSS = (0.34, 0.52, 0.20)


def V(x, y, z):
    return Vector((x, y, z))


def lerp(a, b, k):
    return tuple(p + (q - p) * max(0.0, min(1.0, k)) for p, q in zip(a, b))


class Prop:
    def __init__(self, seed):
        self.rnd = random.Random(seed)
        self.v, self.col, self.f, self.uv, self.mat = [], [], [], [], []

    def paint(self, p, n, col, moss, dirt):
        """mottled colour: moss where it looks up, darker towards the ground"""
        k = 1 + 0.22 * noise.noise(p * 3.1) + 0.12 * noise.noise(p * 11.0)
        c = tuple(x * k for x in col)
        if moss:
            c = lerp(c, MOSS, (n.y - 0.25 + noise.noise(p * 4.3 + V(7, 0, 0))) * 1.6 * moss)
        if dirt:
            c = tuple(x * (1 - dirt * max(0.0, min(1.0, (0.3 - p.y) / 0.3))) for x in c)
        return c

    def add(self, bm, mat, col, moss=0.0, dirt=0.0):
        """appends a bmesh (game coordinates); texture projected along the face's main axis"""
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bm.normal_update()
        bm.verts.index_update()
        base, rep = len(self.v), MATS[mat][2]
        for v in bm.verts:
            self.v.append(v.co.copy())
            self.col.append(col(v.co) if callable(col) else self.paint(v.co, v.normal, col, moss, dirt))
        for f in bm.faces:
            axis = max(range(3), key=lambda i: abs(f.normal[i]))
            u, w = ((2, 1), (0, 2), (0, 1))[axis]
            self.f.append([base + v.index for v in f.verts])
            self.uv.append([(v.co[u] * rep, v.co[w] * rep) for v in f.verts])
            self.mat.append(mat)
        bm.free()

    # ---- shapes ----

    def box(self, c, half, mat, col, bevel=0.02, rough=0.0, turn=None, cuts=0, **kw):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=2)
        bmesh.ops.scale(bm, vec=half, verts=bm.verts)
        if bevel:
            bmesh.ops.bevel(bm, geom=bm.edges[:], offset=bevel, segments=1, affect="EDGES", profile=0.5)
        self.finish(bm, c, mat, col, rough, turn, cuts, **kw)

    def finish(self, bm, c, mat, col, rough, turn=None, cuts=0, **kw):
        """subdivides, roughens with 3D noise (shared edges stay shut), turns and moves"""
        if cuts:
            bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=cuts, use_grid_fill=True)
        for v in bm.verts:
            if turn:
                v.co = turn @ v.co
            v.co += Vector(c)
            if rough:
                v.co += noise.noise_vector(v.co * 7.0) * rough
        self.add(bm, mat, col, **kw)

    def poly(self, pts, z0, z1, mat, col, bevel=0.02, rough=0.0, cuts=0, **kw):
        """a slab: outline in x, y, thickness from z0 to z1"""
        bm = bmesh.new()
        face = bm.faces.new([bm.verts.new((x, y, z0)) for x, y in pts])
        ext = bmesh.ops.extrude_face_region(bm, geom=[face])
        bmesh.ops.translate(bm, vec=(0, 0, z1 - z0), verts=[v for v in ext["geom"] if isinstance(v, bmesh.types.BMVert)])
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        if bevel:
            bmesh.ops.bevel(bm, geom=bm.edges[:], offset=bevel, segments=1, affect="EDGES", profile=0.5)
        self.finish(bm, (0, 0, 0), mat, col, rough, None, cuts, **kw)

    def ball(self, c, radii, mat, col, sub=2, rough=0.0, shape=None, **kw):
        bm = bmesh.new()
        bmesh.ops.create_icosphere(bm, subdivisions=sub, radius=1)
        for v in bm.verts:
            if shape:
                shape(v.co)
            v.co = V(v.co.x * radii[0], v.co.y * radii[1], v.co.z * radii[2])
        self.finish(bm, c, mat, col, rough, **kw)

    def tube(self, pts, radii, sides, mat, col, rough=0.0, caps=(True, True), **kw):
        """one skin through the points; rough: bark ridges; cols: one colour, or one per point"""
        pts = [Vector(p) for p in pts]
        bm, rings, u = bmesh.new(), [], None
        for i, p in enumerate(pts):
            d = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized()
            u = (u if u is not None else d.cross(UP if abs(d.y) < 0.9 else V(1, 0, 0))).copy()
            u = (u - d * u.dot(d)).normalized()
            w = d.cross(u)
            ring = []
            for k in range(sides):
                a = k * math.tau / sides
                q = p + (u * math.cos(a) + w * math.sin(a)) * radii[i]
                if rough:
                    q += (u * math.cos(a) + w * math.sin(a)) * radii[i] * rough * noise.noise(V(k * 1.9, i * 0.7, radii[0] * 9))
                ring.append(bm.verts.new(q))
            rings.append(ring)
        for a, b in zip(rings, rings[1:]):
            for k in range(sides):
                bm.faces.new((a[k], a[(k + 1) % sides], b[(k + 1) % sides], b[k]))
        for end, ring in zip(caps, (rings[0], rings[-1])):
            if end:
                bm.faces.new(ring)
        self.add(bm, mat, col, **kw)

    def rings(self, c, axis, r, n=14, bands=5, wood=(0.34, 0.25, 0.16), bumps=0.0):
        """the cut face of a trunk: growth rings, each with its own vertices so they stay sharp"""
        axis = Vector(axis).normalized()
        u = axis.cross(UP if abs(axis.y) < 0.9 else V(1, 0, 0)).normalized()
        w = axis.cross(u)

        def at(i, k):
            a, f = k * math.tau / n, i / bands
            wob = 1 + 0.07 * noise.noise(V(k * 1.3, i, 3)) * (i < bands)
            return Vector(c) + (u * math.cos(a) + w * math.sin(a)) * r * f * wob + axis * bumps * noise.noise(V(k, i, 5)) * (i < bands)

        for i in range(bands):
            col = tuple(x * (0.62 if i % 2 else 1.0) * (1 - 0.25 * (i == bands - 1)) for x in wood)
            bm = bmesh.new()
            for k in range(n):
                q = [at(i, k), at(i + 1, k), at(i + 1, k + 1), at(i, k + 1)]
                bm.faces.new([bm.verts.new(p) for p in (q if i else q[:3])])
            bm.normal_update()
            if sum((f.normal for f in bm.faces), Vector()).dot(axis) < 0:
                bmesh.ops.reverse_faces(bm, faces=bm.faces)
            base = len(self.v)
            bm.verts.index_update()
            for v in bm.verts:
                self.v.append(v.co.copy())
                self.col.append(col)
            for f in bm.faces:
                self.f.append([base + v.index for v in f.verts])
                self.uv.append([(0, 0)] * len(f.verts))
                self.mat.append("plain")
            bm.free()


# ---- tombstones -----------------------------------------------------------

STONE, CUT = (0.66, 0.66, 0.63), (0.20, 0.20, 0.19)


def grave0():
    """rounded stele: raised rim, carved cross and lines of an epitaph, a chipped shoulder"""
    p = Prop(10)
    top = [(math.cos(a) * 0.36, 0.80 + math.sin(a) * 0.32) for a in (k * math.pi / 10 for k in range(11))]
    top[2], top[3] = (0.25, 0.94), (0.21, 1.01)                 # the chip
    p.poly([(-0.36, -0.3), (0.36, -0.3)] + top, -0.09, 0.09, "stone", STONE, 0.025, 0.008, 0, moss=0.55, dirt=0.35)
    for f in (-1, 1):
        arc = [V(math.cos(a) * 0.29, 0.80 + math.sin(a) * 0.25, f * 0.094) for a in (k * math.pi / 8 for k in range(9))]
        p.tube([V(0.29, 0.12, f * 0.094)] + arc + [V(-0.29, 0.12, f * 0.094)], [0.018] * 11, 4, "stone", STONE, moss=0.2)
    p.box((0, 0.82, 0.095), (0.022, 0.13, 0.008), "plain", CUT, 0)
    p.box((0, 0.86, 0.096), (0.085, 0.022, 0.008), "plain", CUT, 0)
    for i, w in enumerate((0.19, 0.14, 0.17)):
        p.box((0, 0.56 - i * 0.09, 0.093), (w, 0.011, 0.006), "plain", CUT, 0)
    p.box((0, -0.11, 0), (0.45, 0.17, 0.17), "stone", STONE, 0.04, 0.012, cuts=0, moss=0.8, dirt=0.4)
    return p


def grave1():
    """celtic cross on a stepped plinth"""
    p = Prop(11)
    kw = dict(moss=0.5, dirt=0.35)
    p.box((0, -0.14, 0), (0.34, 0.17, 0.23), "stone", STONE, 0.035, 0.01, cuts=0, **kw)
    p.box((0, 0.09, 0), (0.24, 0.08, 0.17), "stone", STONE, 0.028, 0.008, cuts=0, **kw)
    a, h = 0.075, 1.45                                          # half width of the arms, top
    cross = [(-a, 0.14), (a, 0.14), (a * 0.85, 0.98), (0.34, 0.97), (0.34, 1.13), (a * 0.85, 1.12),
             (a, h), (-a, h), (-a * 0.85, 1.12), (-0.34, 1.13), (-0.34, 0.97), (-a * 0.85, 0.98)]
    p.poly(cross, -0.065, 0.065, "stone", STONE, 0.018, 0.006, 1, **kw)
    ring = [V(math.cos(t) * 0.21, 1.05 + math.sin(t) * 0.21, 0) for t in (k * math.tau / 16 for k in range(17))]
    p.tube(ring, [0.038] * 17, 5, "stone", STONE, caps=(False, False), **kw)
    for f in (-1, 1):
        p.ball((0, 1.05, f * 0.072), (0.06, 0.06, 0.035), "stone", STONE, 1, **kw)
        for y in (0.34, 0.50, 0.66):
            p.box((0, y, f * 0.07), (0.035, 0.035, 0.006), "plain", CUT, 0, turn=Matrix.Rotation(math.pi / 4, 3, "Z"))
    return p


def grave2():
    """obelisk: two steps, moulding, tapered shaft, point"""
    p = Prop(12)
    kw = dict(moss=0.45, dirt=0.35)
    p.box((0, -0.12, 0), (0.31, 0.18, 0.31), "stone", STONE, 0.035, 0.01, cuts=0, **kw)
    p.box((0, 0.12, 0), (0.25, 0.07, 0.25), "stone", STONE, 0.025, 0.006, cuts=0, **kw)
    p.tube([V(0, 0.17, 0), V(0, 0.45, 0)], [0.27, 0.255], 4, "stone", STONE, **kw)
    p.box((0, 0.47, 0), (0.21, 0.035, 0.21), "stone", STONE, 0.015, **kw)
    bm = bmesh.new()                                            # square shaft and pyramid
    levels = [(0.50, 0.165), (0.80, 0.152), (1.15, 0.136), (1.46, 0.12)]
    loops = [[bm.verts.new((x * s, y, z * s)) for x, z in ((-1, -1), (1, -1), (1, 1), (-1, 1))] for y, s in levels]
    for a, b in zip(loops, loops[1:]):
        for k in range(4):
            bm.faces.new((a[k], a[(k + 1) % 4], b[(k + 1) % 4], b[k]))
    tip = bm.verts.new((0, 1.75, 0))
    for k in range(4):
        bm.faces.new((loops[-1][k], loops[-1][(k + 1) % 4], tip))
    bm.faces.new(loops[0])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.bevel(bm, geom=bm.edges[:], offset=0.012, segments=1, affect="EDGES", profile=0.5)
    p.add(bm, "stone", STONE, **kw)
    p.box((0, 1.45, 0), (0.138, 0.018, 0.138), "stone", STONE, 0.008, **kw)
    for i, w in enumerate((0.085, 0.06, 0.08, 0.05)):
        p.box((0, 1.12 - i * 0.09, 0.148 - (1.12 - i * 0.09 - 0.8) * 0.047), (w, 0.012, 0.007), "plain", CUT, 0)
    return p


# ---- stones and earth -----------------------------------------------------

ROCK = (0.64, 0.66, 0.64)


def boulder(p, c, r, sq, col=ROCK, sub=3, moss=0.75):
    """a sphere cut by random planes: flat facets and sharp ridges, then weathered"""
    planes = []
    for _ in range(11):
        n = V(p.rnd.uniform(-1, 1), p.rnd.uniform(-0.5, 1), p.rnd.uniform(-1, 1)).normalized()
        planes.append((n, p.rnd.uniform(0.52, 0.85)))
    planes.append((UP, p.rnd.uniform(0.80, 0.92)))

    def shape(co):
        for n, d in planes:
            over = co.dot(n) - d
            if over > 0:
                co -= n * over
        co *= 1.1 + 0.20 * noise.noise(co * 1.9 + V(r * 5, sq, 0))

    p.ball(c, (r, r * sq, r), "rock", col, sub, r * 0.025, shape, moss=moss, dirt=0.3)


def rock(v):
    p = Prop(20 + v)
    boulder(p, (0, -0.22, 0), 1.02, (0.62, 0.66, 0.60)[v])
    for k in range(3):
        a = k * 2.2 + v + p.rnd.random()
        boulder(p, (math.cos(a) * 0.92, -0.05, math.sin(a) * 0.92), p.rnd.uniform(0.13, 0.24), 0.75, sub=2)
    return p


def pebble():
    """the small stones strewn about: few triangles, there are hundreds"""
    p = Prop(29)
    boulder(p, (0, -0.2, 0), 1.0, 0.7, sub=1, moss=0.5)
    return p


def menhir():
    """standing stone, 2.4 m above ground: split faces, moss, a carved spiral"""
    p = Prop(30)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=2)
    bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=5, use_grid_fill=True)
    for v in bm.verts:
        h = (v.co.y + 1) / 2
        x, z = v.co.x, v.co.z
        round_ = 1 - 0.16 * abs(x * z)                          # soften the four corners
        y = -0.4 + 2.8 * h
        v.co = V(x * (0.36 - 0.17 * h) * round_, y - 0.13 * h ** 4 * (x + 1), z * (0.23 - 0.11 * h) * round_)
        v.co += noise.noise_vector(v.co * 2.6) * 0.055
    p.add(bm, "stone", (0.52, 0.54, 0.52), moss=0.6, dirt=0.3)
    for f in (-1, 1):
        pts = []
        for k in range(40):
            t, r = k * 0.42, 0.012 + k * 0.0027
            x, y = math.cos(t) * r, 1.45 + math.sin(t) * r
            h = (y + 0.4) / 2.8
            pts.append(V(x, y, f * (0.23 - 0.11 * h + 0.022)))
        p.tube(pts, [0.009] * len(pts), 4, "plain", (0.13, 0.15, 0.13))
        for i in range(4):
            y = 0.95 - i * 0.13
            z = f * (0.23 - 0.11 * (y + 0.4) / 2.8 + 0.022)
            p.box((0, y, z), (0.008, 0.045, 0.006), "plain", (0.13, 0.15, 0.13), 0.002)
            p.box((0.03, y + 0.01, z), (0.035, 0.007, 0.006), "plain", (0.13, 0.15, 0.13), 0.002,
                  turn=Matrix.Rotation(0.6 - i * 0.4, 3, "Z"))
    return p


def mound():
    """fresh earth heaved up: cracked dome, clods and a few stones"""
    p = Prop(31)
    bm = bmesh.new()
    n, rings = 24, 7
    grid = [[bm.verts.new((0, 0.30, 0))]]
    for i in range(1, rings + 1):
        f = i / rings
        row = []
        for k in range(n):
            a = k * math.tau / n
            r = (0.9 + 0.15 * math.sin(k * 1.35)) * f
            x, z = math.cos(a) * r, math.sin(a) * r * 1.4
            y = 0.30 * (1 - f * f) - 0.05 * f + (noise.noise(V(x * 5, 1, z * 5)) * 0.09 if i < rings else 0)
            row.append(bm.verts.new((x, y, z)))
        grid.append(row)
    for k in range(n):
        bm.faces.new((grid[0][0], grid[1][(k + 1) % n], grid[1][k]))
        for i in range(1, rings):
            bm.faces.new((grid[i][k], grid[i][(k + 1) % n], grid[i + 1][(k + 1) % n], grid[i + 1][k]))
    bm.normal_update()
    base = len(p.f)
    p.add(bm, "earth", (0.20, 0.16, 0.12))
    if sum((p.v[f[1]] - p.v[f[0]]).cross(p.v[f[2]] - p.v[f[0]]).y for f in p.f[base:]) < 0:     # open surface: face up
        for f, uv in zip(p.f[base:], p.uv[base:]):
            f.reverse()
            uv.reverse()
    for i in range(34):
        a, f = p.rnd.random() * math.tau, p.rnd.uniform(0.15, 1.0)
        x, z = math.cos(a) * 0.9 * f, math.sin(a) * 1.26 * f
        y = 0.30 * (1 - f * f) - 0.04 * f
        s = p.rnd.uniform(0.03, 0.085)
        stone = i % 6 == 0
        p.ball((x, y + s * 0.3, z), (s, s * 0.65, s), "earth", (0.26, 0.27, 0.26) if stone else (0.17, 0.13, 0.10), 1, s * 0.35)
    return p


# ---- wood -----------------------------------------------------------------

BARK = (0.56, 0.49, 0.42)


def stump():
    """sawn and rotten: ridged bark, flared roots, rings on the cut, a splintered side, shelf fungi"""
    p = Prop(40)
    p.tube([V(0, -0.3, 0), V(0, 0.02, 0), V(0, 0.18, 0), V(0, 0.38, 0), V(0, 0.55, 0)],
           [0.50, 0.47, 0.41, 0.375, 0.37], 12, "bark", BARK, 0.16, caps=(True, False), moss=0.6, dirt=0.3)
    p.rings((0, 0.55, 0), UP, 0.375, 12, 4, bumps=0.014)
    for k in range(6):                                          # splinters left standing on one side
        a = 1.9 + k * 0.22 + p.rnd.uniform(-0.05, 0.05)
        foot = V(math.cos(a) * 0.32, 0.50, math.sin(a) * 0.32)
        h = 0.08 + 0.17 * math.sin((k + 0.5) / 6 * math.pi) * p.rnd.uniform(0.7, 1.2)
        p.tube([foot, foot + V(math.cos(a) * 0.02, h, math.sin(a) * 0.02)], [0.065, 0.006], 4, "wood", (0.70, 0.55, 0.36))
    for k in range(5):
        a = k * math.tau / 5 + p.rnd.random() * 0.6
        out, side = V(math.cos(a), 0, math.sin(a)), V(-math.sin(a), 0, math.cos(a))
        path = [out * r + side * p.rnd.uniform(-0.07, 0.07) + UP * y
                for r, y in ((0.25, 0.26), (0.48, 0.07), (0.68, 0.0), (0.90, -0.15))]
        p.tube(path, [0.16, 0.12, 0.08, 0.025], 5, "bark", BARK, 0.2, moss=0.7, dirt=0.3)
    for y, a, s in ((0.30, 0.3, 0.10), (0.20, 0.55, 0.075), (0.40, 0.15, 0.06)):
        c = V(math.cos(a) * 0.40, y, math.sin(a) * 0.40)
        p.ball(c, (s, s * 0.28, s), "plain", lambda q, y=y: (0.40, 0.24, 0.12) if q.y > y else (0.46, 0.40, 0.30), 1)
    return p


def log():
    """fallen trunk along z: ridged bark, a ringed end and a splintered one, stubs, moss"""
    p = Prop(41)
    pts = [V(-0.1, 0.30, -1.7), V(-0.06, 0.29, -1.0), V(0.0, 0.31, -0.2), V(0.03, 0.29, 0.6), V(0.1, 0.28, 1.7)]
    radii = [0.38, 0.36, 0.345, 0.32, 0.30]
    p.tube(pts, radii, 11, "bark", BARK, 0.14, caps=(False, False), moss=0.8, dirt=0.25)
    p.rings(pts[0], pts[0] - pts[1], radii[0] * 1.02, 11, 4, bumps=0.02)
    end, axis = pts[-1], (pts[-1] - pts[-2]).normalized()
    p.rings(end - axis * 0.02, axis, radii[-1], 11, 3, (0.21, 0.15, 0.10), 0.05)
    for k in range(9):                                          # torn fibres
        a = k * math.tau / 9 + p.rnd.random() * 0.4
        foot = end + V(math.cos(a) * 0.22, math.sin(a) * 0.22, -0.04)
        p.tube([foot, foot + axis * p.rnd.uniform(0.05, 0.16)], [0.07, 0.006], 4, "wood", (0.66, 0.51, 0.33))
    for base, tip, r in ((V(0, 0.4, 0.5), V(0.7, 0.9, 0.8), 0.10), (V(0, 0.4, -0.7), V(-0.45, 0.72, -0.95), 0.085),
                         (V(0, 0.45, 1.2), V(0.1, 0.78, 1.28), 0.075)):
        mid = base.lerp(tip, 0.55) + V(0, 0.05, 0.04)
        p.tube([base, mid, tip], [r, r * 0.65, r * 0.25], 5, "bark", BARK, 0.2, moss=0.3)
    for i in range(9):                                         # moss cushions
        z = p.rnd.uniform(-1.5, 1.4)
        a = p.rnd.uniform(-0.6, 0.6)
        s = p.rnd.uniform(0.06, 0.13)
        p.ball((math.sin(a) * 0.33, 0.30 + math.cos(a) * 0.32, z), (s, s * 0.35, s * 1.4), "plain",
               (0.11, 0.19, 0.06), 1, 0.025)
    return p


def lantern():
    """crooked old post on a footing of stones, iron bands, a braced cage and a tin roof"""
    p = Prop(42)
    wood, iron = (0.52, 0.42, 0.33), (0.30, 0.29, 0.29)
    p.tube([V(0, -0.3, 0), V(0.012, 0.5, 0.005), V(-0.014, 1.2, -0.006), V(0.006, 1.7, 0.004), V(0, 2.0, 0)],
           [0.105, 0.088, 0.078, 0.068, 0.064], 9, "wood", wood, 0.14, dirt=0.3)
    for y, r in ((0.32, 0.096), (1.55, 0.079), (1.92, 0.072)):
        p.tube([V(0, y - 0.03, 0), V(0, y + 0.03, 0)], [r, r], 10, "iron", iron)
    for k in range(6):
        a = k * math.tau / 6 + 0.4
        s = p.rnd.uniform(0.09, 0.14)
        boulder(p, (math.cos(a) * 0.16, 0.0, math.sin(a) * 0.16), s, 0.75, sub=1)
    for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):           # braces under the floor of the cage
        p.tube([V(dx * 0.05, 1.80, dz * 0.05), V(dx * 0.13, 1.90, dz * 0.13), V(dx * 0.17, 2.0, dz * 0.17)],
               [0.012, 0.011, 0.010], 5, "iron", iron)
    p.box((0, 2.025, 0), (0.18, 0.025, 0.18), "iron", iron, 0.008)
    for cx in (-0.14, 0.14):
        for cz in (-0.14, 0.14):
            p.tube([V(cx, 2.04, cz), V(cx, 2.45, cz)], [0.014, 0.014], 5, "iron", iron)
            p.ball((cx, 2.05, cz), (0.028, 0.028, 0.028), "iron", iron, 1)
    for y in (2.08, 2.42):
        for s in (-0.14, 0.14):
            p.box((0, y, s), (0.14, 0.008, 0.008), "iron", iron, 0)
            p.box((s, y, 0), (0.008, 0.008, 0.14), "iron", iron, 0)
    p.box((0, 2.455, 0), (0.19, 0.015, 0.19), "iron", iron, 0.006)
    p.tube([V(0, 2.46, 0), V(0, 2.54, 0), V(0, 2.66, 0)], [0.31, 0.19, 0.035], 4, "iron", (0.24, 0.20, 0.18))
    p.ball((0, 2.69, 0), (0.035, 0.035, 0.035), "iron", iron, 1)
    hoop = [V(math.cos(t) * 0.055, 2.77 + math.sin(t) * 0.055, 0) for t in (k * math.tau / 8 for k in range(9))]
    p.tube(hoop, [0.010] * 9, 4, "iron", iron, caps=(False, False))
    return p


def gate():
    """ruin gate: forged bars with spear points, three crossbars, scrolls and rivets"""
    p = Prop(43)
    iron = (0.34, 0.31, 0.29)
    for b in range(-4, 5):
        x = b * 0.45
        p.tube([V(x, 0.0, 0), V(x, 3.0, 0)], [0.032, 0.032], 6, "iron", iron)
        p.tube([V(x, 2.93, 0), V(x, 3.0, 0)], [0.05, 0.05], 6, "iron", iron)
        p.tube([V(x, 3.0, 0), V(x, 3.09, 0), V(x, 3.30, 0)], [0.026, 0.066, 0.002], 4, "iron", iron)
        p.tube([V(x, 0.0, 0), V(x, 0.14, 0)], [0.055, 0.04], 6, "iron", iron)
        for y in (0.4, 2.2, 2.6):
            for f in (-1, 1):
                p.ball((x, y, f * 0.052), (0.022, 0.022, 0.016), "iron", (0.52, 0.45, 0.38), 1)
    for y, h in ((0.4, 0.045), (2.2, 0.032), (2.6, 0.045)):
        p.box((0, y, 0), (2.0, h, 0.038), "iron", iron, 0.01)
    for b in range(-4, 4):
        cx = (b + 0.5) * 0.45
        for f in (-1, 1):                                       # two scrolls curling away from the middle
            pts = []
            for k in range(20):
                t = k / 19 * 3.4 * math.pi / 2
                r = 0.095 * (1 - 0.72 * k / 19)
                pts.append(V(cx + f * (0.10 - math.cos(t) * r), 2.40 + f * math.sin(t) * r * 1.3, 0))
            p.tube(pts, [0.011] * len(pts), 4, "iron", iron)
    return p


# ---- small things ---------------------------------------------------------

def mushrooms():
    """a clump of glowing toadstools: bent stems, domed caps, dark gills, pale specks"""
    p = Prop(50)
    spots = [(0, 0, 0.27), (0.14, 0.09, 0.19), (-0.13, 0.11, 0.15), (-0.22, -0.12, 0.21), (0.24, -0.17, 0.12),
             (0.05, -0.23, 0.09), (-0.05, 0.27, 0.08)]
    for x, z, h in spots:
        lean = V(p.rnd.uniform(-0.04, 0.04), 0, p.rnd.uniform(-0.04, 0.04))
        foot, top = V(x, -0.05, z), V(x, h, z) + lean
        mid = foot.lerp(top, 0.55) - lean * 0.45
        r = 0.028 + h * 0.22
        p.tube([foot, mid, top], [r * 0.34, r * 0.24, r * 0.22], 5, "plain", (0.72, 0.72, 0.62), dirt=0.35)
        n, profile = 6, [(1.0, -0.12), (0.90, 0.22), (0.55, 0.55), (0.0, 0.68)]

        def cap(mat, col, prof):
            pts = [[top + V(math.cos(k * math.tau / n) * r * a, r * b, math.sin(k * math.tau / n) * r * a) for k in range(n)]
                   for a, b in prof]
            bm = bmesh.new()
            vs = [[bm.verts.new(q) for q in row] if prof[i][0] else [bm.verts.new(top + V(0, r * prof[i][1], 0))]
                  for i, row in enumerate(pts)]
            for a, b in zip(vs, vs[1:]):
                for k in range(n):
                    if len(b) > 1:
                        bm.faces.new((a[k], a[(k + 1) % n], b[(k + 1) % n], b[k]))
                    else:
                        bm.faces.new((a[k], a[(k + 1) % n], b[0]))
            p.add(bm, mat, col)

        cap("glow", lambda q: (0.0, 0.0, 0.0), profile)
        cap("plain", lambda q, top=top, r=r: (0.04, 0.22, 0.17) if (q - top).xz.length > r * 0.5 else (0.14, 0.45, 0.36),
            [(1.0, -0.12), (0.55, -0.04), (0.0, 0.05)])
        if h > 0.13:
            for k in range(2):
                a, f = k * 2.4 + h * 9, 0.35 + 0.1 * (k % 3)
                c = top + V(math.cos(a) * r * f, r * (0.66 - 0.5 * f * f), math.sin(a) * r * f)
                p.ball(c, (r * 0.09, r * 0.045, r * 0.09), "plain", (0.80, 0.90, 0.80), 1)
    return p


BONE, BONE_DARK = (0.80, 0.76, 0.63), (0.07, 0.06, 0.05)


def bones():
    """what is left of someone: skull with sockets and teeth, ribs, spine, long bones"""
    p = Prop(51)
    turn = Matrix.Rotation(-0.25, 3, "Z") @ Matrix.Rotation(-0.12, 3, "X")
    at = V(0, 0.115, 0)

    def part(c, radii, col, sub=1, shape=None):
        p.ball(at + turn @ Vector(c), radii, "plain", col, sub, 0.0, shape)

    def cranium(co):
        if co.z > 0.1 and co.y < -0.35:                         # flat under the face
            co.y = -0.35 + (co.y + 0.35) * 0.4
        if co.z > 0.5 and abs(co.x) > 0.55:                     # temples
            co.x *= 0.85
        for s in (-0.36, 0.36):                                 # eye sockets pushed in
            d = math.hypot(co.x - s, co.y + 0.08)
            if co.z > 0.4 and d < 0.36:
                co.z -= (0.36 - d) * 1.3

    part((0, 0.01, -0.01), (0.105, 0.10, 0.125), BONE, 3, cranium)
    for s in (-1, 1):
        part((s * 0.040, -0.004, 0.072), (0.028, 0.026, 0.024), BONE_DARK)
        part((s * 0.072, -0.035, 0.068), (0.022, 0.016, 0.03), BONE)               # cheekbone
    part((0, -0.042, 0.108), (0.014, 0.022, 0.012), BONE_DARK, 1)                  # nose
    part((0, -0.072, 0.080), (0.052, 0.018, 0.032), BONE)                          # upper jaw
    for k in range(-3, 4):
        part((k * 0.0135, -0.092, 0.106 - 0.0022 * k * k), (0.0062, 0.012, 0.006), (0.70, 0.63, 0.45), 1)

    def long_bone(a, b, r):
        a, b = V(*a), V(*b)
        side = (b - a).cross(UP).normalized()
        mid = a.lerp(b, 0.5) + UP * r * 0.4
        p.tube([a, a.lerp(b, 0.12), mid, a.lerp(b, 0.88), b], [r * 1.3, r * 0.75, r * 0.65, r * 0.75, r * 1.3], 5, "plain",
               BONE, dirt=0.2)
        for end in (a, b):
            for f in (-1, 1):
                p.ball(end + side * f * r * 0.9, (r * 1.15,) * 3, "plain", BONE, 1, dirt=0.2)

    long_bone((0.20, 0.03, -0.10), (0.60, 0.03, 0.15), 0.026)
    long_bone((-0.25, 0.028, 0.20), (-0.50, 0.028, -0.20), 0.022)
    long_bone((0.12, 0.025, 0.24), (0.42, 0.025, 0.33), 0.016)
    for i in range(7):                                          # spine
        z = -0.17 - i * 0.052
        x = 0.02 + 0.02 * math.sin(i * 0.9)
        p.ball((x, 0.022, z), (0.024, 0.020, 0.020), "plain", BONE, 1, dirt=0.2)
        p.tube([V(x, 0.03, z), V(x, 0.065, z - 0.02)], [0.009, 0.003], 4, "plain", BONE)
    for i in range(4):                                          # ribs, some sprung loose
        z = -0.20 - i * 0.065
        for s in (-1, 1):
            if (i + s) % 3 == 0:
                continue
            h = 0.085 - i * 0.010
            pts = [V(0.02 + s * x, y, z - d) for x, y, d in
                   ((0.01, 0.03, 0), (0.07, 0.02 + h, 0.008), (0.14, 0.02 + h * 0.8, 0.022), (0.165, 0.012, 0.045))]
            p.tube(pts, [0.011, 0.010, 0.008, 0.004], 4, "plain", BONE, dirt=0.2)
    return p


# ---- church (src/church.c, maps with a roof) -------------------------------

PALE = (0.86, 0.84, 0.80)


def pillar():
    """round pier with four shafts; the capital is at 4.4 m, where the aisle arches start, two shafts go on to the nave vault"""
    p = Prop(60)
    p.tube([V(0, -0.2, 0), V(0, 0.22, 0)], [1.0, 1.0], 8, "stone", PALE, 0.05, dirt=0.4)
    p.tube([V(0, 0.22, 0), V(0, 0.34, 0), V(0, 0.46, 0), V(0, 0.55, 0)], [0.88, 0.92, 0.80, 0.68], 16, "stone", PALE, dirt=0.2)
    p.tube([V(0, 0.5 + k * 0.72, 0) for k in range(6)], [0.62] * 6, 16, "stone", PALE, 0.04, caps=(False, False))
    p.tube([V(0, 4.02, 0), V(0, 4.1, 0), V(0, 4.3, 0), V(0, 4.48, 0)], [0.66, 0.72, 0.80, 1.02], 16, "stone", PALE)
    p.box((0, 4.56, 0), (0.86, 0.10, 0.86), "stone", PALE, 0.03, 0.01, cuts=2)
    for k in range(4):
        a = k * math.pi / 2
        x, z, top = math.cos(a) * 0.62, math.sin(a) * 0.62, 8.35 if k % 2 == 0 else 4.1
        p.tube([V(x, 0.4, z), V(x, 2.2, z), V(x, 4.2, z), V(x, top, z)], [0.15, 0.14, 0.14, 0.14], 9, "stone", PALE, 0.03)
        if top > 5:
            p.tube([V(x, 8.2, z), V(x, 8.35, z), V(x, 8.6, z)], [0.16, 0.18, 0.34], 9, "stone", PALE)
        p.ball((math.cos(a + 0.785) * 0.82, 4.28, math.sin(a + 0.785) * 0.82), (0.13, 0.17, 0.13), "stone", PALE, 1, 0.02)     # leaves of the capital
    return p


OAK = (0.40, 0.29, 0.20)


def pew():
    """3.4 m long, faces +z: carved ends, seat, back, kneeler; one board of the back is gone"""
    p = Prop(61)
    for s in (-1, 1):
        p.box((s * 1.66, 0.46, 0.0), (0.045, 0.50, 0.24), "wood", OAK, 0.012, dirt=0.5)
        p.box((s * 1.66, 0.98, -0.17), (0.05, 0.10, 0.085), "wood", OAK, 0.03)
        p.ball((s * 1.66, 1.12, -0.17), (0.07, 0.09, 0.07), "wood", OAK, 2)
    p.box((0, 0.45, 0.02), (1.62, 0.022, 0.21), "wood", OAK, 0.006, 0.006, cuts=3)
    tilt = Matrix.Rotation(-0.13, 3, "X")
    p.box((0, 0.62, -0.18), (1.62, 0.075, 0.014), "wood", OAK, 0.005, 0.004, tilt, 2)
    p.box((-0.55, 0.78, -0.20), (1.05, 0.065, 0.014), "wood", (0.36, 0.26, 0.18), 0.005, 0.004, tilt @ Matrix.Rotation(0.03, 3, "Z"), 2)
    p.box((0, 0.94, -0.22), (1.62, 0.055, 0.025), "wood", OAK, 0.012, 0.004, tilt, 2)
    p.box((0, 0.13, 0.30), (1.55, 0.018, 0.07), "wood", OAK, 0.006, 0.005, cuts=2)
    p.box((0, 0.24, -0.02), (1.60, 0.05, 0.015), "wood", OAK, 0.004)
    return p


def altar():
    """block of stone with a torn cloth and dead candles, and behind it (+z) a tall wooden cross leaning over"""
    p = Prop(62)
    p.box((0, 0.06, 0), (1.75, 0.16, 0.85), "stone", PALE, 0.03, 0.012, cuts=3)
    p.box((0, 0.55, 0), (1.30, 0.38, 0.45), "stone", PALE, 0.03, 0.012, cuts=3)
    p.box((0, 1.0, 0), (1.52, 0.075, 0.60), "stone", PALE, 0.025, 0.008, cuts=3)
    for k in (-1, 0, 1):
        p.box((k * 0.82, 0.55, -0.46), (0.30, 0.27, 0.03), "stone", (0.66, 0.64, 0.62), 0.02)
    cloth = (0.17, 0.025, 0.03)
    p.box((0, 1.082, 0), (0.62, 0.008, 0.615), "plain", cloth, 0.004)
    p.poly([(-0.62, 1.09), (0.62, 1.09), (0.62, 0.62), (0.48, 0.50), (0.36, 0.66), (0.18, 0.42), (0.02, 0.58), (-0.20, 0.38), (-0.38, 0.60), (-0.62, 0.52)],
           -0.625, -0.612, "plain", cloth, 0)
    for x, h in ((-1.25, 0.24), (-1.08, 0.13), (1.12, 0.19), (1.30, 0.09)):
        p.tube([V(x, 1.07, 0.1), V(x, 1.07 + h, 0.1)], [0.045, 0.04], 8, "plain", (0.74, 0.69, 0.55))
        p.ball((x, 1.085, 0.1), (0.09, 0.015, 0.08), "plain", (0.70, 0.65, 0.52), 1)
    p.ball((0.02, 1.20, -0.05), (0.095, 0.11, 0.12), "plain", BONE, 3)
    for s in (-1, 1):
        p.ball((0.02 + s * 0.038, 1.20, -0.155), (0.026, 0.028, 0.02), "plain", BONE_DARK, 1)
    lean = Matrix.Rotation(0.09, 3, "Z")
    p.box((0.1, 2.75, 1.15), (0.14, 2.75, 0.10), "wood", OAK, 0.02, 0.012, lean, 4)
    p.box((-0.02, 4.15, 1.10), (1.15, 0.13, 0.09), "wood", OAK, 0.02, 0.012, lean, 3)
    return p


def candles():
    """iron candelabrum: five candles, their flames where drawFlames (src/world.c) puts them"""
    p = Prop(63)
    iron = (0.34, 0.31, 0.29)
    for k in range(3):
        a = k * math.tau / 3
        p.tube([V(0, 0.34, 0), V(math.cos(a) * 0.16, 0.20, math.sin(a) * 0.16), V(math.cos(a) * 0.30, 0.02, math.sin(a) * 0.30)],
               [0.022, 0.022, 0.03], 6, "iron", iron)
    p.tube([V(0, 0.28, 0), V(0, 1.0, 0), V(0, 1.95, 0)], [0.028, 0.024, 0.024], 8, "iron", iron)
    for y in (0.7, 1.25, 1.62):
        p.ball((0, y, 0), (0.05, 0.035, 0.05), "iron", iron, 2)
    spots = [(0, 0, 0.0)] + [(math.cos(k * math.pi / 2) * 0.32, math.sin(k * math.pi / 2) * 0.32, 1.0) for k in range(4)]
    for x, z, arm in spots:
        foot = 1.80 if arm else 1.94
        if arm:
            p.tube([V(0, 1.55, 0), V(x * 0.55, 1.50, z * 0.55), V(x * 0.95, 1.62, z * 0.95), V(x, foot, z)], [0.016] * 4, 6, "iron", iron)
        p.tube([V(x, foot - 0.01, z), V(x, foot + 0.02, z)], [0.045, 0.075], 10, "iron", iron)
        top = 2.02 if arm else 2.18
        p.tube([V(x, foot + 0.02, z), V(x, (foot + top) / 2, z), V(x, top, z)], [0.036, 0.030, 0.028], 8, "plain", (0.86, 0.80, 0.62))
        p.ball((x + 0.02, foot + 0.05, z + 0.012), (0.03, 0.05, 0.028), "plain", (0.84, 0.78, 0.60), 1)
    return p


def church_door():
    """the main door, barred from outside: two oak leaves in a pointed stone frame, iron straps; faces +z"""
    p = Prop(64)

    def arch(w, foot, tip, n=10):
        pts = []
        for k in range(n + 1):
            s = 1 - k / n
            pts.append((w * s, foot + (tip - foot) * math.sqrt(max(0, 4 - (1 + s) ** 2)) / math.sqrt(3)))
        return pts
    half = arch(1.25, 2.6, 4.3)
    for s in (-1, 1):
        for k in range(5):                                      # planks up to the arch
            x0, x1 = 0.01 + k * 0.248, 0.24 + k * 0.248
            y = [2.6 + 1.7 * math.sqrt(max(0, 4 - (1 + min(1, x / 1.25)) ** 2)) / math.sqrt(3) for x in (x0, x1)]
            pts = [(s * x0, 0), (s * x1, 0), (s * x1, y[1]), (s * x0, y[0])]
            p.poly(pts, 0.02, 0.10 + 0.012 * (k % 2), "wood", tuple(c * p.rnd.uniform(0.75, 1.1) for c in OAK), 0.008, dirt=0.5)
        for y in (0.55, 1.6, 2.65):
            p.box((s * 0.68, y, 0.13), (0.52, 0.045, 0.014), "iron", (0.34, 0.31, 0.29), 0.006)
            for k in range(4):
                p.ball((s * (0.26 + k * 0.28), y, 0.15), (0.022, 0.022, 0.018), "iron", (0.5, 0.44, 0.38), 1)
        ring = [V(s * 0.16 + math.cos(t) * 0.085, 1.22 + math.sin(t) * 0.085, 0.17) for t in (k * math.tau / 12 for k in range(13))]
        p.tube(ring, [0.012] * 13, 5, "iron", (0.4, 0.36, 0.32), caps=(False, False))
        outer = arch(1.62, 2.6, 4.85)
        for (a, b), (c, d) in zip(zip(half, half[1:]), zip(outer, outer[1:])):
            p.poly([(s * a[0], a[1]), (s * c[0], c[1]), (s * d[0], d[1]), (s * b[0], b[1])], 0.0, 0.26, "stone", PALE, 0.0)
        p.box((s * 1.435, 1.3, 0.13), (0.185, 1.32, 0.13), "stone", PALE, 0.02, 0.008, cuts=2, dirt=0.4)
    p.box((0, 1.62, 0.24), (1.42, 0.10, 0.06), "wood", OAK, 0.02, 0.008, Matrix.Rotation(0.05, 3, "Z"), 3)       # the bar
    return p


PROPS = {"grave0": grave0, "grave1": grave1, "grave2": grave2, "rock0": lambda: rock(0), "rock1": lambda: rock(1),
         "rock2": lambda: rock(2), "pebble": pebble, "lantern": lantern, "stump": stump, "log": log,
         "mushrooms": mushrooms, "bones": bones, "gate": gate, "menhir": menhir, "mound": mound,
         "pillar": pillar, "pew": pew, "altar": altar, "candles": candles, "church_door": church_door}
# heights the collisions in src/map.c are made for (within 0.15 m)
TOPS = {"grave0": 1.15, "grave1": 1.45, "grave2": 1.75, "rock0": 0.5, "rock1": 0.5, "rock2": 0.5, "log": 0.85, "menhir": 2.4}
SHARP = 38                                                      # degrees: flatter edges are shaded round


def to_object(p, name, i):
    me = bpy.data.meshes.new(name)
    me.from_pydata([(q.x, -q.z, q.y) for q in p.v], [], p.f)        # Blender is Z up
    mats = list(MATS)
    for m in mats:
        me.materials.append(bpy.data.materials.get(m) or bpy.data.materials.new(m))
    uv = me.uv_layers.new(name="UVMap")
    for poly, m, c in zip(me.polygons, p.mat, p.uv):
        poly.material_index = mats.index(m)
        poly.use_smooth = m not in ("rock", "earth")
        for li, co in zip(poly.loop_indices, c):
            uv.data[li].uv = co
    me.set_sharp_from_angle(angle=math.radians(SHARP))
    col = me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
    for d, c in zip(col.data, p.col):
        d.color = (*c, 1)
    ob = bpy.data.objects.new(name, me)
    ob.location.x, ob.location.y = (i % 5) * 5, (i // 5) * 5        # side by side in the file
    bpy.context.scene.collection.objects.link(ob)


def export(name):
    me = bpy.data.objects[name].data
    me.calc_loop_triangles()
    col, uv, normals = me.color_attributes["Col"].data, me.uv_layers[0].data, me.corner_normals
    out = [f"# {name} - exported by tools/gen_props.py from props.blend (game coordinates, per-vertex color)",
           "mtllib props.mtl", f"o {name}"]
    out += ["v %.5f %.5f %.5f %.4f %.4f %.4f" % (p.co.x, p.co.z, -p.co.y, *col[i].color[:3]) for i, p in enumerate(me.vertices)]
    n, faces, mats = 0, {}, [m.name for m in me.materials]
    for tri in me.loop_triangles:
        idx = []
        for li, vi in zip(tri.loops, tri.vertices):
            v = normals[li].vector
            out.append("vt %.5f %.5f" % tuple(uv[li].uv))
            out.append("vn %.4f %.4f %.4f" % (v.x, v.z, -v.y))
            n += 1
            idx.append(f"{vi + 1}/{n}/{n}")
        faces.setdefault(mats[tri.material_index], []).append("f " + " ".join(idx))
    for mat, fs in faces.items():
        out += [f"usemtl {mat}"] + fs
    top = max(p.co.z for p in me.vertices)
    assert abs(top - TOPS.get(name, top)) <= 0.15, f"{name}: {top:.2f} m tall, the game expects {TOPS[name]}"
    with open(os.path.join(DIR, name + ".obj"), "w") as f:
        f.write("\n".join(out) + "\n")
    print(f"{name}: {len(me.loop_triangles)} triangles")


if "--rebuild" in sys.argv or not os.path.exists(BLEND):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for i, (name, make) in enumerate(PROPS.items()):
        to_object(make(), name, i)
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)
else:
    bpy.ops.wm.open_mainfile(filepath=BLEND)
    missing = [n for n in PROPS if n not in bpy.data.objects]        # new props join the file, the rest stays as edited
    for name in missing:
        to_object(PROPS[name](), name, list(PROPS).index(name))
    if missing:
        bpy.ops.wm.save_as_mainfile(filepath=BLEND)
for name in PROPS:
    export(name)
with open(os.path.join(DIR, "props.mtl"), "w") as f:
    f.write("# prop materials (tools/gen_props.py): map_Kd = texture in assets/textures, Ke = emission\n")
    for m, (tex, ke, _) in MATS.items():
        f.write(f"newmtl {m}\nmap_Kd {tex}\n" + ("Ke %.4f %.4f %.4f\n" % ke if ke else ""))
