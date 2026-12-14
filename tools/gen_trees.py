"""The trees, as Blender objects: assets/models/props/trees.blend and pine0-5.obj, dead0-5.obj (+ trees.mtl).

Trunks and branches are single tubes sharing their rings, so they cannot come apart, and the trunk
goes well below the ground (the game also stands each tree on the lowest ground under it). If trees.blend exists it is only exported
again, keeping what was edited by hand; --rebuild makes it from scratch.

Usage:  blender -b --factory-startup -P tools/gen_trees.py [-- --rebuild]
"""
import math
import os
import random
import sys

import bpy
from mathutils import Vector

DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets", "models", "props")
BLEND = os.path.join(DIR, "trees.blend")
NAMES = [f"{k}{v}" for k in ("pine", "dead") for v in range(6)]       # 6 = TREEVARS in forest.h
UP = Vector((0, 1, 0))                      # game coordinates, +Y up, everywhere but in the Blender mesh
DEEP = -1.8
LEAVES = {"needles": "fir", "tuft": "pine", "strands": "willow"}    # material: cut-out texture
MATS = ["bark", *LEAVES, "birch"]


class Tree:
    def __init__(self):
        self.v, self.col, self.f, self.uv, self.mat = [], [], [], [], []

    def vert(self, p, col):
        self.v.append(Vector(p))
        self.col.append(col)
        return len(self.v) - 1

    def face(self, idx, mat, uv=None):
        self.f.append(list(idx))
        self.mat.append(mat)
        self.uv.append(uv or [(0, 0)] * len(idx))

    def tube(self, pts, radii, sides, col, mat="bark"):
        """one skin through all the points: consecutive segments share a ring; col: one, or one per point"""
        cols = col if isinstance(col, list) else [col] * len(pts)
        rings, along, u = [], [0.0], None
        for i, p in enumerate(pts):
            d = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized()
            if u is None:
                u = d.cross(UP if abs(d.y) < 0.9 else Vector((1, 0, 0)))
            u = (u - d * u.dot(d)).normalized()                     # carried along, so it does not twist
            w = d.cross(u)
            rings.append([self.vert(p + (u * math.cos(a) + w * math.sin(a)) * radii[i], cols[i])
                          for a in (k * math.tau / sides for k in range(sides))])
            if i:
                along.append(along[-1] + (p - pts[i - 1]).length * 0.5)
        for i in range(len(pts) - 1):
            for k in range(sides):
                n = (k + 1) % sides
                self.face([rings[i][k], rings[i][n], rings[i + 1][n], rings[i + 1][k]], mat,
                          [(k / sides, along[i]), ((k + 1) / sides, along[i]),
                           ((k + 1) / sides, along[i + 1]), (k / sides, along[i + 1])])
        tip = self.vert(pts[-1] + (pts[-1] - pts[-2]).normalized() * radii[-1], cols[-1])     # no open end
        for k in range(sides):
            self.face([rings[-1][k], rings[-1][(k + 1) % sides], tip], mat)

    def cone(self, pts, col):
        """a triangle of fir sprig from the apex down, round the trunk"""
        self.face([self.vert(p, col) for p in pts], "needles", [(0.5, 0.97), (0.06, 0.12), (0.94, 0.12)])

    def card(self, rows, vs, cols, mat):
        """a strip of cut-out foliage: rows of points across it, v runs along the sprig from 0 to 1"""
        ids = [[self.vert(p, c) for p in row] for row, c in zip(rows, cols)]
        n = len(rows[0]) - 1
        for i in range(len(rows) - 1):
            for k in range(n):
                self.face([ids[i][k], ids[i][k + 1], ids[i + 1][k + 1], ids[i + 1][k]], mat,
                          [(k / n, vs[i]), ((k + 1) / n, vs[i]), ((k + 1) / n, vs[i + 1]), (k / n, vs[i + 1])])

    def roots(self, rnd, n, r, reach, col):
        for k in range(n):
            a = k * math.tau / n + rnd.random() * 0.8
            out = Vector((math.cos(a), 0, math.sin(a)))
            path = [(0, 0.45), (reach * 0.5, 0.02), (reach * 0.8, -0.45), (reach, -1.2)]
            self.tube([out * x + UP * y for x, y in path], [r, r * 0.8, r * 0.5, r * 0.15], 5, col)


def ring(a, r, y):
    return Vector((math.cos(a) * r, y, math.sin(a) * r))


def tint(v):
    """the sprig textures carry the colour: the vertex colour only brightens or darkens them"""
    return (min(v, 1.0) * 0.94, min(v, 1.0), min(v, 1.0) * 0.98)


def pine(v, base=1.5, span=6.8, radius=2.7, layers=0):
    """black fir: trunk + whorls of drooping boughs with upturned tips"""
    t, rnd = Tree(), random.Random(100 + v * 7)
    bark = (0.50, 0.46, 0.42)
    top = base + span
    heights = [DEEP, -0.2, 0.35, 1.1, top * 0.42, top * 0.72, top + 0.3]
    t.tube([UP * y for y in heights], [0.44, 0.44, 0.34, 0.31, 0.22, 0.14, 0.05], 8, bark)
    t.roots(rnd, 5, 0.17, 0.75, bark)

    layers = layers or 11 + v
    for k in range(layers):
        f = k / layers
        y, R = base + k * (span / layers), radius * (1 - 0.92 * f) + 0.2
        heart = (0.22, 0.24, 0.26)                      # dark heart: the trunk does not show through
        for q in range(7):
            t.cone([Vector((0, y + 1.0, 0)), ring(q * math.tau / 7 + k, R * 0.42, y - 0.05),
                    ring((q + 1) * math.tau / 7 + k, R * 0.42, y - 0.05)], heart)
        nb, a0 = 9 - int(f * 4), rnd.random() * math.tau
        for b in range(nb):
            an = a0 + b * math.tau / nb + (rnd.random() - 0.5) * 0.45
            out, side_v = Vector((math.cos(an), 0, math.sin(an))), Vector((-math.sin(an), 0, math.cos(an)))
            ln = R * (0.75 + 0.45 * rnd.random())
            droop, g = ln * (0.22 + 0.22 * rnd.random()), 0.75 + 0.5 * rnd.random()
            y0 = y + 0.30 + (rnd.random() - 0.5) * 0.25

            def spine(s, side=0.0, dy=0.0):             # out along the bough, down, up again at the tip
                return out * (ln * s) + side_v * side + UP * (y0 - droop * (2.0 * s - 1.25 * s * s) + dy)

            hw, along = ln * 0.36, (0.0, 0.4, 0.78, 1.14)        # half width, stations out along the bough
            t.card([[spine(x, -hw, -hw * 0.35), spine(x), spine(x, hw, -hw * 0.35)] for x in along],
                   [x / along[-1] for x in along],
                   [tint(g * f) for f in (0.45, 0.62, 0.80, 0.95)], "needles")
    for q in range(6):
        w = min(0.34, radius * 0.126)
        t.cone([Vector((0, top + 1.0, 0)), ring(q * math.tau / 6, w * 1.6, top - 0.4),
                ring((q + 1) * math.tau / 6, w * 1.6, top - 0.4)], tint(0.6))
    return t


def scots():
    """old pine: long bare reddish trunk, flat clumps of needles high up"""
    t, rnd = Tree(), random.Random(131)
    bark = (0.62, 0.40, 0.30)
    trunk = [Vector((x, y, 0)) for x, y in ((0, DEEP), (0, -0.2), (0.05, 1.5), (-0.12, 3.5), (0.1, 5.5), (0, 7.6))]
    t.tube(trunk, [0.46, 0.42, 0.28, 0.23, 0.17, 0.08], 8, bark)
    t.roots(rnd, 5, 0.17, 0.75, bark)

    def clump(c, r):
        for i in range(20):                             # shoots out all round, tilted every way
            a = rnd.random() * math.tau
            d, side = ring(a, r * (0.8 + 0.45 * rnd.random()), 0), ring(a + math.pi / 2, r * 0.36, 0)
            side.y = (rnd.random() - 0.5) * r * 0.5
            o = c + Vector((0, (rnd.random() - 0.5) * r * 0.6, 0))
            tip = o + d + Vector((0, (rnd.random() - 0.35) * r * 0.55, 0))
            g = 0.7 + 0.6 * rnd.random()
            t.card([[o - side, o + side], [tip - side, tip + side]], (0, 1), [tint(g * 0.5), tint(g * 0.85)], "tuft")

    for k in range(6):
        a, y = k * 2.4 + rnd.random(), 4.4 + k * 0.5
        start = Vector((0, y, 0))
        end = start + ring(a, 1.9 - k * 0.17, 0.8)
        t.tube([start, start.lerp(end, 0.5) + Vector((0, -0.15, 0)), end], [0.11, 0.08, 0.04], 5, bark)
        clump(end, 1.15 - k * 0.07)
    clump(Vector((0, 7.8, 0)), 1.0)
    return t


def birch():
    """two pale slender stems, dark at the foot, thin upright twigs"""
    t, rnd = Tree(), random.Random(207)
    pale, dark = (0.66, 0.65, 0.62), (0.16, 0.14, 0.12)      # over textures/birch.png
    for lean, h, r in ((-0.55, 7.2, 0.21), (0.75, 5.6, 0.16)):
        pts, radii, cols = [Vector((0, DEEP, 0))], [r * 1.5], [pale]
        for i in range(17):
            f = i / 16
            y = -0.2 + h * f
            pts.append(Vector((lean * f ** 1.5 + (rnd.random() - 0.5) * 0.06, y, lean * 0.3 * f)))
            radii.append(r * (1.25 if i < 2 else 1 - 0.7 * f))
            cols.append(dark if i < 1 else pale)
        t.tube(pts, radii, 9, cols, "birch")
        for k in range(5, 17, 2):
            a = k * 2.3 + rnd.random()
            branch(t, rnd, [pts[k]], [radii[k] * 0.55], (ring(a, 0.7, 0.75)).normalized(), h * 0.17, radii[k] * 0.55, 1,
                   (0.45, 0.38, 0.34))
    t.roots(rnd, 4, 0.13, 0.6, dark)
    return t


def snag():
    """a thick trunk snapped off: splinters at the top, two stumps of boughs"""
    t, rnd = Tree(), random.Random(411)
    bark, wood = (0.40, 0.36, 0.33), (0.85, 0.62, 0.40)
    top = Vector((0.18, 3.6, 0))
    t.tube([Vector((0, DEEP, 0)), Vector((0, -0.2, 0)), Vector((0, 0.5, 0)), Vector((0.1, 2.0, 0.05)), top],
           [0.78, 0.72, 0.52, 0.46, 0.40], 10, bark)
    for k in range(9):                                      # splinters round the break
        a = k * math.tau / 9
        foot = top + ring(a, 0.30, -0.15)
        h = 0.35 + rnd.random() * (1.3 if k < 3 else 0.5)
        t.tube([foot, foot + ring(a, 0.04, h)], [0.15, 0.015], 4, [bark, wood])
    for y, a, ln in ((1.9, 0.6, 1.5), (2.8, 3.7, 1.0)):
        s = Vector((0.08, y, 0))
        t.tube([s, s + ring(a, ln * 0.6, 0.25), s + ring(a, ln, 0.15)], [0.22, 0.14, 0.09], 6, [bark, bark, wood])
    t.roots(rnd, 6, 0.28, 1.15, bark)
    return t


def willow():
    """short gnarled trunk, arching boughs, curtains of withered strands"""
    t, rnd = Tree(), random.Random(523)
    bark = (0.40, 0.37, 0.30)
    fork = Vector((0.1, 2.4, 0))
    t.tube([Vector((0, DEEP, 0)), Vector((0, -0.2, 0)), Vector((-0.12, 0.8, 0.05)), Vector((0.12, 1.6, -0.05)), fork],
           [0.66, 0.62, 0.40, 0.34, 0.30], 9, bark)
    t.roots(rnd, 6, 0.24, 1.0, bark)
    for k in range(7):
        a = k * math.tau / 7 + rnd.random() * 0.5
        reach, high = 1.8 + rnd.random() * 0.9, 1.5 + rnd.random() * 1.4
        arc = [fork + ring(a, reach * s, high * math.sin(s * 2.2)) for s in (0, 0.25, 0.5, 0.75, 1.0)]
        t.tube(arc, [0.20, 0.15, 0.10, 0.07, 0.035], 5, bark)
        for i in range(22):
            s = 1 + rnd.random() * 2.999
            p = arc[int(s)].lerp(arc[int(s) + 1], s % 1) + ring(rnd.random() * math.tau, rnd.random() * 0.35, 0)
            drop = min(p.y - 1.7, 1.0 + rnd.random() * 2.0)
            side, g = ring(rnd.random() * math.tau, 0.24, 0), 0.7 + 0.6 * rnd.random()
            end = p + Vector((0, -drop, 0))
            t.card([[p - side, p + side], [end - side, end + side]], (0, 1), [tint(g * 0.55), tint(g * 0.8)], "strands")
    return t


def branch(t, rnd, pts, radii, d, length, r, depth, col=(0.42, 0.40, 0.38)):
    """a limb from pts[-1] on, then its children, which start inside its end"""
    segs = 3 if depth >= 2 else 2
    p = pts[-1]
    for s in range(segs):
        d = (d + Vector(((rnd.random() - 0.5) * 0.55, (rnd.random() - 0.5) * 0.2 - (0.1 if depth < 2 else 0),
                         (rnd.random() - 0.5) * 0.55))).normalized()
        p = p + d * (length / segs)
        pts.append(p)
        radii.append(r * (1 - 0.3 * (s + 1) / segs))
    t.tube(pts, radii, 7 if depth >= 3 else 5 if depth == 2 else 4, col)
    if depth == 0:
        return
    nc = 2 + (rnd.random() < 0.45)
    u = d.cross(UP if abs(d.y) < 0.9 else Vector((1, 0, 0))).normalized()
    w = d.cross(u)
    for c in range(nc):
        tilt, phi = 0.45 + rnd.random() * 0.5, c * math.tau / nc + rnd.random()
        nd = (d * math.cos(tilt) + (u * math.cos(phi) + w * math.sin(phi)) * math.sin(tilt)).normalized()
        nd.y += 0.12
        branch(t, rnd, [p], [r * 0.6], nd.normalized(), length * (0.62 + rnd.random() * 0.15), r * 0.6, depth - 1, col)


def dead(v):
    """dead tree: one trunk flaring into roots, recursive twisted branches"""
    t, rnd = Tree(), random.Random(300 + v * 13)
    branch(t, rnd, [UP * DEEP, UP * -0.3, UP * 0.4], [0.56, 0.52, 0.40], UP, 3.0, 0.38, 4)
    t.roots(rnd, 5, 0.22, 0.9, (0.42, 0.40, 0.38))
    return t


def to_object(t, name):
    me = bpy.data.meshes.new(name)
    me.from_pydata([(p.x, -p.z, p.y) for p in t.v], [], t.f)        # Blender is Z up
    mats = MATS
    for m in mats:
        me.materials.append(bpy.data.materials.get(m) or bpy.data.materials.new(m))
    uv = me.uv_layers.new(name="UVMap")
    for poly, m, c in zip(me.polygons, t.mat, t.uv):
        poly.material_index = mats.index(m)
        poly.use_smooth = m not in LEAVES
        for li, co in zip(poly.loop_indices, c):
            uv.data[li].uv = co
    col = me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
    for d, c in zip(col.data, t.col):
        d.color = (*c, 1)
    ob = bpy.data.objects.new(name, me)
    ob.location.x = NAMES.index(name) * 7                            # side by side in the file
    bpy.context.scene.collection.objects.link(ob)


def export(name):
    ob = bpy.data.objects[name]
    me = ob.data
    me.calc_loop_triangles()
    col, uv = me.color_attributes["Col"].data, me.uv_layers[0].data
    pos = [(p.co.x, p.co.z, -p.co.y) for p in me.vertices]
    out = [f"# {name} - exported by tools/gen_trees.py from trees.blend (game coordinates, per-vertex color)",
           "mtllib trees.mtl", f"o {name}"]
    out += ["v %.5f %.5f %.5f %.4f %.4f %.4f" % (*p, *col[i].color[:3]) for i, p in enumerate(pos)]
    nt, nn, faces, mats = 0, 0, {}, [m.name for m in me.materials]
    for tri in me.loop_triangles:
        mat, idx = mats[tri.material_index], []
        for li, vi in zip(tri.loops, tri.vertices):
            if mat in LEAVES:                    # lit from above and outside; not too much above, or snow paints them white
                x, z = (sum(pos[i][k] for i in tri.vertices) for k in (0, 2))  # of the face: an apex on the axis has none
                n = Vector((x, 0, z)).normalized() * 0.77 + UP * 0.64
                n.normalize()
            else:
                b = me.vertices[vi].normal
                n = Vector((b.x, b.z, -b.y))
            out.append("vt %.5f %.5f" % tuple(uv[li].uv))
            out.append("vn %.5f %.5f %.5f" % tuple(n))
            nt, nn = nt + 1, nn + 1
            idx.append(f"{vi + 1}/{nt}/{nn}")
        faces.setdefault(mat, []).append("f " + " ".join(idx))
    for mat, fs in faces.items():
        out += [f"usemtl {mat}"] + fs
    assert min(p[1] for p in pos) < -1.5, name + ": the trunk would hang in the air on a slope"
    with open(os.path.join(DIR, name + ".obj"), "w") as f:
        f.write("\n".join(out) + "\n")
    print(f"{name}: {len(me.loop_triangles)} triangles")


if "--rebuild" in sys.argv or not os.path.exists(BLEND):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    pines = [pine(0), pine(1), pine(2), pine(3, 1.2, 8.6, 1.5, 17), scots(), pine(5, 1.6, 3.6, 2.4, 8)]
    deads = [dead(0), dead(1), dead(2), birch(), snag(), willow()]
    for k in range(6):
        to_object(pines[k], f"pine{k}")
        to_object(deads[k], f"dead{k}")
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)
else:
    bpy.ops.wm.open_mainfile(filepath=BLEND)
for name in NAMES:
    export(name)
with open(os.path.join(DIR, "trees.mtl"), "w") as f:
    f.write("# tree materials (tools/gen_trees.py): map_Kd = texture in assets/textures\n"
            + "".join(f"newmtl {m}\nmap_Kd {LEAVES.get(m, m)}\n" for m in MATS))
