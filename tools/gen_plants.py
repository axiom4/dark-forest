"""Grass tufts and bushes, as Blender objects: assets/models/props/plants.blend and
grass0-2.obj, bush0-4.obj (+ plants.mtl). Real geometry coloured per vertex, base at y = 0: the game
tints them per level, bends them in the wind and under feet (src/world.c).

If plants.blend exists it is only exported again, keeping what was edited by hand; --rebuild makes it
from scratch.

Usage:  blender -b --factory-startup -P tools/gen_plants.py [-- --rebuild]
"""
import math
import os
import random
import sys

import bpy
from mathutils import Vector

DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets", "models", "props")
BLEND = os.path.join(DIR, "plants.blend")
NAMES = ["grass0", "grass1", "grass2", "bush0", "bush1", "bush2", "bush3", "bush4"]
UP = Vector((0, 1, 0))                      # game coordinates, +Y up, everywhere but in the Blender mesh
WOOD = (0.24, 0.17, 0.11)
WHITE = (0.875, 0.5)                        # corner of textures/leaf.png for what has no leaf or blade


def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def mul(c, k):
    return tuple(min(1.0, x * k) for x in c)


def around(a, r=1.0, y=0.0):
    return Vector((math.cos(a) * r, y, math.sin(a) * r))


class Plant:
    def __init__(self, seed):
        self.v, self.col, self.f, self.uv = [], [], [], []
        self.rnd = random.Random(seed)

    def face(self, pts, cols, uv=None):
        n = len(self.v)
        self.v += [Vector(p) for p in pts]
        self.col += cols
        self.uv.append(uv or [WHITE] * len(pts))
        self.f.append(list(range(n, len(self.v))))

    def blade(self, pts, width, base, tip, side=None):
        """a tapering ribbon through the points, ending in a point"""
        side = side or (pts[-1] - pts[0]).cross(UP).normalized()
        n = len(pts) - 1
        cols = [mix(base, tip, (i / n) ** 1.3) for i in range(n + 1)]
        for i in range(n):
            a, b = side * width * (1 - i / n * 0.6), side * width * (1 - (i + 1) / n * 0.6)
            lo, hi = i / n, (i + 1) / n
            if i == n - 1:
                self.face([pts[i] - a, pts[i] + a, pts[i + 1]], [cols[i], cols[i], cols[n]],
                          [(0.02, lo), (0.23, lo), (0.125, hi)])
            else:
                self.face([pts[i] - a, pts[i] + a, pts[i + 1] + b, pts[i + 1] - b],
                          [cols[i], cols[i], cols[i + 1], cols[i + 1]], [(0.02, lo), (0.23, lo), (0.23, hi), (0.02, hi)])

    def leaf(self, at, d, length, width, col, lift=0.25):
        """leaf folded on its midrib, one half lit, one in shade; the outline is cut by the texture"""
        d = d.normalized()
        s = d.cross(UP if abs(d.y) < 0.9 else Vector((1, 0, 0))).normalized()
        n = s.cross(d).normalized()
        end, low = at + d * length, n * (width * lift * 2)
        for side, u, k in ((-1, 0.25, 1.12), (1, 0.75, 0.85)):
            edge = s * (side * width) - low
            self.face([at, end, end + edge, at + edge], [mul(col, k)] * 4, [(0.5, 0), (0.5, 1), (u, 1), (u, 0)])

    def stick(self, a, b, r0, r1, col=WOOD):
        d = (b - a).normalized()
        u = d.cross(UP if abs(d.y) < 0.9 else Vector((1, 0, 0))).normalized()
        w = d.cross(u)
        lo = [a + (u * math.cos(k * 2.094) + w * math.sin(k * 2.094)) * r0 for k in range(3)]
        hi = [b + (u * math.cos(k * 2.094) + w * math.sin(k * 2.094)) * r1 for k in range(3)]
        for k in range(3):
            self.face([lo[k], lo[(k + 1) % 3], hi[(k + 1) % 3], hi[k]], [col] * 4)

    def berry(self, c, r, col):
        ax = [Vector((r, 0, 0)), Vector((0, r, 0)), Vector((0, 0, r))]
        for sx in (-1, 1):
            for sy in (-1, 1):
                for sz in (-1, 1):
                    pts = [c + ax[0] * sx, c + ax[1] * sy, c + ax[2] * sz]
                    if sx * sy * sz < 0:
                        pts.reverse()
                    self.face(pts, [mul(col, 1.0 + 0.3 * sy)] * 3)

    def rand(self, a, b):
        return self.rnd.uniform(a, b)


# ------------------------------------------------------------------ grass ----

def grass(v):
    """0: short thick tuft, 1: tall with seed heads, 2: broad bent blades"""
    p = Plant(800 + v)
    count, lo, hi, width, bend, spread = [(18, 0.22, 0.50, 0.026, 0.55, 0.20),
                                          (12, 0.40, 0.85, 0.022, 0.45, 0.16),
                                          (12, 0.30, 0.62, 0.044, 0.90, 0.18)][v]
    for _ in range(count):
        a, h = p.rand(0, math.tau), p.rand(lo, hi)
        foot = around(p.rand(0, math.tau), spread * math.sqrt(p.rnd.random()))
        out, lean = around(a), h * bend * p.rand(0.3, 1.0)
        pts = [foot + out * (lean * t * t) + UP * (h * (t - 0.22 * bend * t ** 3)) - UP * 0.03
               for t in (0, 0.4, 0.75, 1.0)]
        dry = p.rnd.random() < 0.14
        base = (0.19, 0.20, 0.09) if dry else (0.13, p.rand(0.22, 0.30), 0.11)
        tip = (0.66, 0.56, 0.34) if dry else (p.rand(0.40, 0.56), p.rand(0.54, 0.62), 0.24)
        p.blade(pts, width * p.rand(0.7, 1.2), base, tip, around(a + math.pi / 2 + p.rand(-0.5, 0.5)))
    if v == 1:
        for _ in range(3):
            foot, h = around(p.rand(0, math.tau), p.rand(0, 0.12)), p.rand(0.72, 0.98)
            top = foot + around(p.rand(0, math.tau), 0.12) + UP * h
            p.stick(foot, top, 0.006, 0.004, (0.42, 0.38, 0.20))
            for j in range(6):
                at = top - (top - foot).normalized() * (j * 0.022)
                p.leaf(at, around(j * 2.4, 0.6, 1.0), 0.05, 0.012, (0.58, 0.46, 0.26))
    return p


# ----------------------------------------------------------------- bushes ----

def twigs(p, n, reach, height, r, col=WOOD):
    """stems out of one foot; returns each as (from, to)"""
    out = []
    for k in range(n):
        a = k * math.tau / n + p.rand(-0.4, 0.4)
        mid = around(a, reach * 0.35, height * p.rand(0.35, 0.6))
        end = around(a + p.rand(-0.3, 0.3), reach * p.rand(0.6, 1.0), height * p.rand(0.6, 1.0))
        p.stick(-UP * 0.05, mid, r, r * 0.7, col)
        p.stick(mid, end, r * 0.7, r * 0.25, col)
        out += [(Vector((0, 0, 0)), mid), (mid, end)]
    return out


def foliage(p, stems, n, length, width, cols):
    for i in range(n):
        a, b = stems[i % len(stems)]
        at = a.lerp(b, p.rand(0.45, 1.05)) + Vector((p.rand(-0.09, 0.09), p.rand(-0.06, 0.09), p.rand(-0.09, 0.09)))
        d = around(p.rand(0, math.tau), 1.0, p.rand(-0.3, 0.9)) + (b - a).normalized() * 0.5
        light = 0.65 + 0.55 * min(1.0, max(0.0, at.y / 0.8))      # dark inside and below
        p.leaf(at, d, length * p.rand(0.75, 1.2), width * p.rand(0.8, 1.2), mul(p.rnd.choice(cols), light))


def leafy():
    p = Plant(810)
    foliage(p, twigs(p, 9, 0.55, 0.85, 0.022), 140, 0.17, 0.064,
            [(0.24, 0.42, 0.17), (0.32, 0.50, 0.20), (0.20, 0.36, 0.18), (0.42, 0.52, 0.20)])
    return p


def fern():
    p = Plant(820)
    for k in range(8):
        a = k * math.tau / 8 + p.rand(-0.25, 0.25)
        reach, h = p.rand(0.55, 0.85), p.rand(0.45, 0.8)
        out, side = around(a), around(a + math.pi / 2)

        def spine(t):
            return out * (reach * t) + UP * (h * (2.2 * t - 1.6 * t * t))

        col = p.rnd.choice([(0.22, 0.46, 0.20), (0.30, 0.52, 0.19), (0.44, 0.46, 0.18)])
        for i in range(7):
            t = i / 7
            p.stick(spine(t), spine(t + 1 / 7), 0.009 * (1 - t * 0.7), 0.009 * (0.9 - t * 0.7), mul(col, 0.6))
            if i:
                for s in (-1, 1):
                    p.leaf(spine(t), side * s + out * 0.55 - UP * 0.15, 0.17 * (1 - 0.75 * t), 0.045 * (1 - 0.5 * t),
                           mul(col, 0.7 + 0.5 * t))
        p.leaf(spine(1.0), spine(1.0) - spine(0.9), 0.08, 0.018, mul(col, 1.2))
    return p


def bramble():
    p = Plant(830)
    stems = []
    for k in range(8):                                          # arching canes
        a = k * math.tau / 8 + p.rand(-0.4, 0.4)
        reach, h = p.rand(0.5, 0.85), p.rand(0.45, 0.75)
        pts = [around(a + 0.5 * t, reach * t, h * math.sin(t * 2.5)) for t in (0, 0.25, 0.5, 0.75, 1.0)]
        for i in range(4):
            p.stick(pts[i], pts[i + 1], 0.016 - i * 0.003, 0.013 - i * 0.003, (0.26, 0.13, 0.12))
            stems.append((pts[i], pts[i + 1]))
    foliage(p, stems, 100, 0.13, 0.060, [(0.18, 0.34, 0.16), (0.26, 0.40, 0.17), (0.40, 0.26, 0.15)])
    for i in range(16):
        a, b = stems[(i * 7 + 3) % len(stems)]
        c = a.lerp(b, p.rand(0.3, 1.0)) + Vector((p.rand(-0.05, 0.05), p.rand(0.0, 0.07), p.rand(-0.05, 0.05)))
        p.berry(c, p.rand(0.028, 0.038), (0.62, 0.05, 0.09))
    return p


def dry():
    """bare grey-brown twigs with a few last leaves"""
    p = Plant(840)
    stems = twigs(p, 8, 0.6, 0.95, 0.020, (0.34, 0.27, 0.20))
    for a, b in list(stems):
        for _ in range(4):
            at = a.lerp(b, p.rand(0.35, 1.0))
            end = at + around(p.rand(0, math.tau), p.rand(0.08, 0.24), p.rand(0.02, 0.24))
            p.stick(at, end, 0.008, 0.002, (0.38, 0.31, 0.23))
            if p.rnd.random() < 0.3:
                p.leaf(end, around(p.rand(0, math.tau), 1, -0.5), 0.07, 0.024, (0.55, 0.33, 0.12))
    return p


def flowering():
    """low dense mound with small pale flowers, the only light thing on the forest floor"""
    p = Plant(850)
    stems = twigs(p, 10, 0.5, 0.55, 0.014)
    foliage(p, stems, 100, 0.12, 0.045, [(0.24, 0.40, 0.24), (0.30, 0.46, 0.28), (0.20, 0.34, 0.20)])
    for i in range(12):
        a, b = stems[(i * 3 + 1) % len(stems)]
        c = a.lerp(b, p.rand(0.6, 1.05)) + Vector((p.rand(-0.08, 0.08), p.rand(0.03, 0.12), p.rand(-0.08, 0.08)))
        col = p.rnd.choice([(0.72, 0.72, 0.92), (0.86, 0.84, 0.95), (0.60, 0.52, 0.86)])
        for k in range(5):
            p.leaf(c, around(k * math.tau / 5 + i, 1, 0.35), 0.038, 0.016, col, 0.1)
        p.berry(c + UP * 0.008, 0.009, (0.90, 0.70, 0.20))
    return p


# ----------------------------------------------------------------- blender ----

def to_object(p, name):
    me = bpy.data.meshes.new(name)
    me.from_pydata([(q.x, -q.z, q.y) for q in p.v], [], p.f)        # Blender is Z up
    me.materials.append(bpy.data.materials.get("plant") or bpy.data.materials.new("plant"))
    uv = me.uv_layers.new(name="UVMap")
    for poly, c in zip(me.polygons, p.uv):
        for li, co in zip(poly.loop_indices, c):
            uv.data[li].uv = co
    col = me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
    for d, c in zip(col.data, p.col):
        d.color = (*c, 1)
    ob = bpy.data.objects.new(name, me)
    ob.location.x = NAMES.index(name) * 2                            # side by side in the file
    bpy.context.scene.collection.objects.link(ob)


def export(name):
    me = bpy.data.objects[name].data
    me.calc_loop_triangles()
    col, uv = me.color_attributes["Col"].data, me.uv_layers[0].data
    pos = [(p.co.x, p.co.z, -p.co.y) for p in me.vertices]
    out = [f"# {name} - exported by tools/gen_plants.py from plants.blend (game coordinates, per-vertex color)",
           "mtllib plants.mtl", f"o {name}", "usemtl plant"]
    out += ["v %.4f %.4f %.4f %.3f %.3f %.3f" % (*p, *col[i].color[:3]) for i, p in enumerate(pos)]
    faces, nn = [], 0
    for tri in me.loop_triangles:
        for li, vi in zip(tri.loops, tri.vertices):         # nearly up: the shader never flips these, no black sides
            x, _, z = pos[vi]
            n = Vector((x, 0, z)).normalized() * 0.15 + UP
            out.append("vn %.3f %.3f %.3f" % tuple(n.normalized()))
            out.append("vt %.4f %.4f" % tuple(uv[li].uv))
        faces.append("f " + " ".join(f"{vi + 1}/{nn + k + 1}/{nn + k + 1}" for k, vi in enumerate(tri.vertices)))
        nn += 3
    top = max(p[1] for p in pos)
    assert 0.2 < top < 1.25, f"{name}: {top:.2f} m tall, would hide a monster or vanish"
    with open(os.path.join(DIR, name + ".obj"), "w") as f:
        f.write("\n".join(out + faces) + "\n")
    print(f"{name}: {len(me.loop_triangles)} triangles, {top:.2f} m")


if "--rebuild" in sys.argv or not os.path.exists(BLEND):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for name, plant in zip(NAMES, [grass(0), grass(1), grass(2), leafy(), fern(), bramble(), dry(), flowering()]):
        to_object(plant, name)
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)
else:
    bpy.ops.wm.open_mainfile(filepath=BLEND)
for name in NAMES:
    export(name)
with open(os.path.join(DIR, "plants.mtl"), "w") as f:
    f.write("# plant material (tools/gen_plants.py): colour from the vertices\nnewmtl plant\nmap_Kd leaf\n")
