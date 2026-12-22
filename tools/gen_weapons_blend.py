"""The weapons as Blender objects: assets/models/weapons/weapons.blend and w_axe, w_pistol, w_shotgun,
w_defender (.obj + .mtl). One object per animated part: src/player.c moves them round fixed pivots, so keep the
names ("<weapon>.<part>") and origins, and the sizes the hands are posed on.

If weapons.blend exists it is only exported again, keeping what was edited by hand; --rebuild makes it
from scratch.

Usage:  blender -b --factory-startup -P tools/gen_weapons_blend.py [-- --rebuild [w_axe ...]]     (names: only those)

Written here in game coordinates: metres, +Y up, barrel and edge towards -Z.
"""
import math
import os
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from gen_hd_textures import AXE_EYE, AXE_TILT, axe_bottom, axe_edge, axe_top, handle_z  # noqa: E402

DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets", "models", "weapons")
BLEND = os.path.join(DIR, "weapons.blend")
MATS = {  # base colours; rust and grain come from the gun_rust and old_wood textures
    "csteel": (0.25, 0.25, 0.26), "cdark": (0.17, 0.17, 0.18), "cwood": (0.30, 0.20, 0.13),
    "cblue": (0.19, 0.19, 0.21), "edge": (0.50, 0.51, 0.53), "brass": (0.75, 0.60, 0.30),
    "lead": (0.42, 0.42, 0.44), "red": (0.55, 0.10, 0.08), "hole": (0.02, 0.02, 0.02), "blood": (0.20, 0.03, 0.03),
    "ccase": (0.27, 0.235, 0.21), "worn": (0.40, 0.40, 0.41), "wornwood": (0.42, 0.29, 0.18), "gilt": (0.62, 0.50, 0.30),
    # 0.5 = the colour of the texture as it is; the others are multiplied by twice the texture (gen_hd_textures.py)
    "asteel": (0.50, 0.50, 0.50), "awood": (0.30, 0.195, 0.125), "acut": (0.52, 0.37, 0.25), "aring": (0.07, 0.07, 0.08),
    "aend": (0.62, 0.46, 0.31), "gblue": (0.082, 0.086, 0.098), "gworn": (0.25, 0.25, 0.26), "gwood": (0.27, 0.145, 0.080), "gwoodworn": (0.42, 0.24, 0.135), "poly": (0.052, 0.053, 0.056),
}
WORN = {"csteel": "worn", "cblue": "worn", "cdark": "worn", "ccase": "worn", "cwood": "wornwood", "gblue": "gworn", "gwood": "gwoodworn"}   # rubbed bright
PARTS = {"w_pistol": ["frame", "grip", "cylinder", "hammer", "gate", "round", "trigger"],
         "w_shotgun": ["receiver", "triggerF", "triggerR", "stock", "barrels", "forend", "rimL", "rimR", "shell"],
         "w_axe": ["handle", "head"],
         "w_defender": ["receiver", "trigger", "stock", "barrel", "forend", "shell"]}


def V(x, y, z):
    return Vector((x, y, z))


def to_bl(p):                                  # Blender is Z up
    return (p[0], -p[2], p[1])


def material(name):
    m = bpy.data.materials.get(name)
    if not m:
        m = bpy.data.materials.new(name)
        m.diffuse_color = (*MATS[name], 1)
        m.use_nodes = True
        b = m.node_tree.nodes["Principled BSDF"]
        b.inputs["Base Color"].default_value = (*MATS[name], 1)
        wood = name in ("cwood", "wornwood", "leather", "red", "blood", "hole", "poly")
        b.inputs["Metallic"].default_value = 0.0 if wood else 0.85
        b.inputs["Roughness"].default_value = 0.6 if wood else 0.4
    return m


# ------------------------------------------------------------------ solids ----

def solid(faces, mats):
    """a mesh object from faces given as lists of game-space points; shared points are welded"""
    verts, index, polys, slots, mi = [], {}, [], [], []
    for pts, mat in zip(faces, mats):
        ids = []
        for p in pts:
            key = tuple(round(c, 6) for c in p)
            if key not in index:
                index[key] = len(verts)
                verts.append(to_bl(key))
            if index[key] not in ids:
                ids.append(index[key])
        if len(ids) > 2:
            if mat not in slots:
                slots.append(mat)
            polys.append(ids)
            mi.append(slots.index(mat))
    me = bpy.data.meshes.new("solid")
    me.from_pydata(verts, [], polys)
    for mat in slots:
        me.materials.append(material(mat))
    for p, k in zip(me.polygons, mi):
        p.material_index = k
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)          # every solid is closed: all point outwards
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new("solid", me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def rings(secs, mat, mats=None, caps=True):
    """skin through rings of equal length; mats(k, i) overrides the material of a quad"""
    faces, names = [], []
    for k, (a, b) in enumerate(zip(secs, secs[1:])):
        n = len(a)
        for i in range(n):
            faces.append([a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]])
            names.append(mats(k, i) if mats else mat)
    if caps:
        for ring in (secs[0], secs[-1]):
            faces.append(ring)
            names.append(mat)
    return solid(faces, names)


def lathe(mat, prof, n=32, at=(0, 0, 0)):
    """revolved round the Z axis: prof = [(z, r)] or [(z, r, mat of the band that ends there)]"""
    secs = [[V(at[0] + math.cos(k * math.tau / n) * p[1], at[1] + math.sin(k * math.tau / n) * p[1], at[2] + p[0])
             for k in range(n)] for p in prof]
    return rings(secs, mat, lambda k, i: prof[k + 1][2] if len(prof[k + 1]) > 2 else mat, caps=False)


def plate(mat, outline, half, x=0.0, mat_of=None):
    """a side silhouette [(z, y)] made thick: from x - half to x + half"""
    secs = [[V(x + s * half, y, z) for z, y in outline] for s in (-1, 1)]
    return rings(secs, mat, mat_of)


def box(mat, c, h):
    c = Vector(c)
    return plate(mat, [(c.z - h[2], c.y - h[1]), (c.z + h[2], c.y - h[1]), (c.z + h[2], c.y + h[1]),
                       (c.z - h[2], c.y + h[1])], h[0], c.x)


def loft(mat, pts, rads, n=24, ref=(1, 0, 0), mats=None):
    """superellipse sections along a line: rads[i] = (half along ref, half across, e); e < 1: flat sides"""
    pts = [Vector(p) for p in pts]
    secs = []
    for i, p in enumerate(pts):
        t = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized()
        u = Vector(ref)
        u = (u - t * u.dot(t)).normalized()
        w = t.cross(u)
        ru, rw, e = rads[i]
        secs.append([p + u * math.copysign(abs(math.cos(a)) ** e, math.cos(a)) * ru
                     + w * math.copysign(abs(math.sin(a)) ** e, math.sin(a)) * rw
                     for a in (k * math.tau / n for k in range(n))])
    return rings(secs, mat, mats)


def rod(mat, pts, r, n=10):
    return loft(mat, pts, [(r, r, 1.0)] * len(pts), n,
                (1, 0, 0) if abs((Vector(pts[-1]) - Vector(pts[0])).normalized().x) < 0.9 else (0, 1, 0))


def cut(ob, *cutters):
    """boolean difference; the cut faces take the cutter's material"""
    for c in cutters:
        m = ob.modifiers.new("cut", "BOOLEAN")
        m.operation, m.object, m.solver, m.material_mode = "DIFFERENCE", c, "EXACT", "TRANSFER"
        apply(ob)
        bpy.data.objects.remove(c)
    return ob


def apply(ob):
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(ob.evaluated_get(dg))
    old = ob.data
    ob.modifiers.clear()
    ob.data = me
    bpy.data.meshes.remove(old)


def bevel(ob, width, segments=2):
    """rounded edges catch the light, and years of use have rubbed them paler than the faces"""
    base = ob.data.materials[0].name
    if base in WORN and width < 0.0025:
        ob.data.materials.append(material(WORN[base]))
    m = ob.modifiers.new("bevel", "BEVEL")
    if base in WORN and width < 0.0025:
        m.material = len(ob.data.materials) - 1
    m.width, m.segments, m.limit_method, m.angle_limit = width, segments, "ANGLE", math.radians(34)
    m.use_clamp_overlap = True
    apply(ob)
    return ob


def part(weapon, name, pieces):
    """joins the pieces into the object of one animated part"""
    bm, slots = bmesh.new(), []
    for ob in pieces:
        me = ob.data
        remap = []
        for m in me.materials:
            if m not in slots:
                slots.append(m)
            remap.append(slots.index(m))
        first = len(bm.faces)
        bm.from_mesh(me)
        bm.faces.ensure_lookup_table()
        for f in bm.faces[first:]:
            f.material_index = remap[f.material_index]
        bpy.data.objects.remove(ob)
    out = bpy.data.meshes.new(f"{weapon}.{name}")
    bm.to_mesh(out)
    bm.free()
    for m in slots:
        out.materials.append(m)
    for p in out.polygons:
        p.use_smooth = True
    out.set_sharp_from_angle(angle=math.radians(38))
    ob = bpy.data.objects.new(f"{weapon}.{name}", out)
    ob.location.x = list(PARTS).index(weapon) * 0.4           # side by side in the file
    bpy.context.scene.collection.objects.link(ob)
    return ob


def screw(y, z, x, r=0.0026):
    """slotted screw head standing on a face at x (either side)"""
    s = math.copysign(1, x)
    head = loft("cdark", [(x - s * 0.001, y, z), (x + s * 0.0006, y, z), (x + s * 0.0011, y, z)],
                [(r, r, 1), (r, r, 1), (r * 0.6, r * 0.6, 1)], 16, (0, 1, 0))
    return cut(head, box("hole", (x + s * 0.0011, y, z), (0.0007, r * 0.16, r * 1.3)))


def chequer(faces_of, rows, cols, size=0.0017, rise=0.0005, mat="gwood"):
    """hand-cut diamonds: little pyramids on a surface given as faces_of(u, v) -> point, u, v in 0..1"""
    faces = []
    for j in range(rows):
        for i in range(cols):
            u, v = (i + 0.5 * (j % 2)) / cols, (j + 0.5) / rows
            p = faces_of(u, v)
            du = (faces_of(u + 0.02, v) - faces_of(u - 0.02, v)).normalized() * size
            dv = (faces_of(u, v + 0.02) - faces_of(u, v - 0.02)).normalized() * size
            n = du.cross(dv).normalized()
            if n.x * p.x < 0:
                n = -n
            corners = [p - du, p - dv, p + du, p + dv]
            tip, under = p + n * rise, p - n * 0.0004
            for k in range(4):
                faces.append([corners[k], corners[(k + 1) % 4], tip])
                faces.append([corners[(k + 1) % 4], corners[k], under])
    return solid(faces, [mat] * len(faces))


def scroll(centre, x, radius, turn, start, mat="gilt"):
    """an engraved volute on a side face at x: a fine raised line winding inwards, with two leaves"""
    pts = []
    for k in range(40):
        t = k / 39
        a, r = start + turn * t * 3.4 * math.pi, radius * (1 - 0.8 * t)
        pts.append((x, centre[0] + r * math.sin(a), centre[1] + r * math.cos(a)))
    out = [loft(mat, pts, [(0.00028, 0.00028, 1)] * 40, 5, (1, 0, 0))]
    for k in (6, 14):
        p, q = Vector(pts[k]), Vector(pts[k - 3])
        d = (p - q).normalized()
        side = Vector((1, 0, 0)).cross(d) * turn
        tip = p + (d * 0.4 - side).normalized() * radius * 0.55
        out.append(loft(mat, [p, p.lerp(tip, 0.5) + d * radius * 0.08, tip],
                        [(0.0002, 0.0002, 1), (0.0002, radius * 0.09, 1), (0.0001, 0.0001, 1)], 6, (1, 0, 0)))
    return out


def ring_(mat, c, r, thick, n=20):
    """a closed wire ring in the y-z plane"""
    pts = [(c[0], c[1] + r * math.sin(a), c[2] + r * math.cos(a)) for a in (k * math.tau / n for k in range(n + 1))]
    return loft(mat, pts, [(thick, thick, 1)] * len(pts), 8, (1, 0, 0))


# ------------------------------------------------------------------ pistol ----

def pistol():
    """single-action revolver after the 1873 Colt, 7.5" barrel. Barrel axis y = 0.078, cylinder centred
    at (0, 0.064, -0.0335)"""
    yb, yc = 0.078, 0.064
    # frame: the side silhouette, then the window of the cylinder and the sight notch cut out
    frame = plate("ccase", [(-0.0650, 0.034), (-0.058, 0.030), (-0.020, 0.030), (0.004, 0.033), (0.019, 0.037),
                             (0.025, 0.047), (0.0235, 0.059), (0.015, 0.066), (0.008, 0.074), (0.001, 0.0855),
                             (-0.008, 0.0915), (-0.016, 0.0932), (-0.058, 0.0932), (-0.065, 0.0880)], 0.0108)
    cut(frame, box("ccase", (0, yc - 0.0002, -0.0336), (0.03, 0.0214, 0.0211)),
        box("cdark", (0, 0.0936, -0.004), (0.0016, 0.0022, 0.016)))
    f = [bevel(frame, 0.0018, 3)]
    f.append(bevel(lathe("ccase", [(0.001, 0.0), (0.001, 0.0185), (-0.002, 0.0222), (-0.0105, 0.0222), (-0.0124, 0.0205),
                                    (-0.0124, 0.0)], 48, (0, yc, 0)), 0.0006))                    # recoil shield
    f.append(bevel(lathe("csteel", [(-0.054, 0.0), (-0.054, 0.0110), (-0.0655, 0.0112), (-0.0655, 0.0)], 32,
                         (0, yb, 0)), 0.0006))                                                     # barrel boss
    # barrel with a real bore and a crowned muzzle
    f.append(lathe("csteel", [(-0.064, 0.0), (-0.064, 0.0091), (-0.090, 0.0089), (-0.250, 0.0085), (-0.2552, 0.0084),
                              (-0.2566, 0.0070), (-0.2566, 0.0058), (-0.2550, 0.0050, "cdark"),
                              (-0.215, 0.0048, "hole"), (-0.215, 0.0, "hole")], 36, (0, yb, 0)))
    f.append(bevel(plate("csteel", [(-0.2545, yb + 0.006), (-0.2485, yb + 0.0140), (-0.2445, yb + 0.0140),
                                    (-0.2370, yb + 0.006)], 0.0012), 0.0004))                      # front sight
    # ejector housing along the right of the barrel, rod and its half-moon head; cylinder pin
    ex = (0.0072, yc + 0.0014, 0)
    f.append(lathe("csteel", [(-0.064, 0.0), (-0.064, 0.0052), (-0.146, 0.0052), (-0.150, 0.0047), (-0.156, 0.0040),
                              (-0.156, 0.0)], 20, ex))
    f.append(box("csteel", (0.0050, yc + 0.0070, -0.108), (0.0022, 0.0040, 0.036)))               # its foot
    f.append(rod("cdark", [(ex[0], ex[1], -0.150), (ex[0], ex[1], -0.165)], 0.0022))
    head = lathe("cdark", [(-0.163, 0.0), (-0.163, 0.0048), (-0.165, 0.0055), (-0.167, 0.0052), (-0.1685, 0.0035),
                           (-0.1685, 0.0)], 20, ex)
    f.append(cut(head, *[box("cdark", (ex[0], ex[1] + 0.0058 * math.sin(a), -0.1675), (0.006, 0.0006, 0.0012))
                         for a in (-0.7, 0.7)]))
    f.append(lathe("cdark", [(-0.0655, 0.0), (-0.0655, 0.0042), (-0.0715, 0.0042), (-0.0730, 0.0030),
                             (-0.0730, 0.0)], 18, (0, yc, 0)))
    for y, z, x in ((0.050, -0.0595, 0.0108), (0.040, 0.004, 0.0108), (0.055, 0.015, 0.0108), (0.0365, -0.016, 0.0108)):
        f += [screw(y, z, -x), screw(y, z, x)]
    # trigger guard: a flat strap
    gz, gy, gr = -0.026, 0.0210, 0.0185
    ring = [(0, gy - gr * math.cos(math.radians(a)), gz - gr * math.sin(math.radians(a))) for a in range(-90, 91, 12)]
    ring = [(0, 0.031, gz + 0.022)] + [(0, y if y < 0.031 else 0.031, z) for _, y, z in ring] + [(0, 0.031, gz - 0.021)]
    f.append(loft("csteel", ring, [(0.0055, 0.0017, 0.6)] * len(ring), 12))
    for s in (-1, 1):                                            # frame flutes and a fine engraved line
        f += scroll((0.047, 0.010), s * 0.0110, 0.0075, s, 0.6, "worn")
        f.append(rod("worn", [(s * 0.0109, 0.089, -0.058), (s * 0.0109, 0.089, -0.016)], 0.00025, 5))
    for k in range(3):                                           # stamped lines along the top of the barrel
        f.append(box("cdark", (0, yb + 0.00875, -0.10 - k * 0.022), (0.0006, 0.0001, 0.008)))
    part("w_pistol", "frame", f)

    # trigger: a curved blade, pivot at the origin (the game puts it at y 0.0315, z -0.0225)
    part("w_pistol", "trigger", [bevel(plate("cdark", [(-0.0030, 0.0000), (0.0030, 0.0000), (0.0037, -0.0095), (0.0020, -0.0175), (-0.0017, -0.0235), (-0.0055, -0.0250), (-0.0027, -0.0195), (-0.0013, -0.0125), (-0.0017, -0.0055)], 0.0022), 0.0009)])

    # plow-handle grip: superellipse sections down a curved spine, walnut on the sides, steel straps
    turn = Matrix.Rotation(math.radians(-12), 3, "X")

    def place(p):
        return turn @ Vector(p) + V(0, 0.02, 0)

    n, secs = 32, []
    for k in range(25):
        v = k / 24
        y = 0.016 - v * 0.112
        z = 0.008 + 0.010 * v * v + 0.005 * max(0.0, v - 0.86) / 0.14
        hw, hd = 0.0148 + 0.0022 * v, 0.0225 + 0.0032 * v * v
        secs.append([place((math.copysign(abs(math.cos(a)) ** 0.7, math.cos(a)) * hw, y,
                            z + math.copysign(abs(math.sin(a)) ** 0.7, math.sin(a)) * hd))
                     for a in (i * math.tau / n for i in range(n))])
    side = lambda i: abs(math.cos((i + 0.5) * math.tau / n)) > 0.55
    g = [bevel(rings(secs, "csteel", lambda k, i: "cwood" if side(i) and k < 23 else "csteel"), 0.0008)]
    for x in (-0.0162, 0.0162):                                  # the screw that holds the walnut
        c = place((x, -0.040, 0.0095))
        s = math.copysign(1, x)                                  # brass medallion round the screw
        g.append(lathe("gilt", [(0.0, 0.0), (0.0, 0.0058), (0.0006, 0.0050), (0.0006, 0.0)], 24))
        g[-1].data.transform(Matrix.Translation(to_bl((c.x - s * 0.0002, c.y, c.z))) @ Matrix.Rotation(s * math.pi / 2, 4, "Z")
                             @ Matrix.Rotation(0, 4, "X"))
        g.append(screw(c.y, c.z, c.x + s * 0.0005, 0.0030))
    part("w_pistol", "grip", g)

    # cylinder, centred on its axis (turns round Z): flutes, open chambers, case heads, stop notches
    cyl = lathe("csteel", [(0.0205, 0.0), (0.0205, 0.0196), (0.0192, 0.0211), (-0.0182, 0.0211), (-0.0206, 0.0188),
                           (-0.0206, 0.0)], 48)
    cutters = []
    for k in range(6):
        a = math.radians(30 + k * 60)
        cx, cy = math.cos(a) * 0.0128, math.sin(a) * 0.0128
        cutters.append(lathe("hole", [(-0.030, 0.0), (-0.030, 0.0049), (-0.008, 0.0049), (-0.008, 0.0)], 20, (cx, cy, 0)))
        b = math.radians(k * 60)
        fx, fy = math.cos(b) * 0.0265, math.sin(b) * 0.0265
        cutters.append(lathe("cdark", [(-0.0215, 0.0), (-0.019, 0.0078), (0.001, 0.0078), (0.0045, 0.0)], 20, (fx, fy, 0)))
    cut(cyl, *cutters)
    cy_parts = [bevel(cyl, 0.0005, 1)]
    for k in range(6):
        a = math.radians(30 + k * 60)
        cx, cy = math.cos(a) * 0.0128, math.sin(a) * 0.0128
        cy_parts.append(lathe("brass", [(0.0202, 0.0), (0.0202, 0.0060), (0.0212, 0.0060), (0.0216, 0.0050),
                                        (0.0216, 0.0)], 18, (cx, cy, 0)))
        cy_parts.append(lathe("cdark", [(0.0214, 0.0), (0.0214, 0.0017), (0.0219, 0.0013), (0.0219, 0.0)], 10, (cx, cy, 0)))
        b = math.radians(k * 60 + 30)
        cy_parts.append(box("hole", (math.cos(b) * 0.0209, math.sin(b) * 0.0209, 0.008), (0.0009, 0.0009, 0.0028)))
    part("w_pistol", "cylinder", cy_parts)

    # hammer, pivot at the origin, cocked
    h = [bevel(plate("csteel", [(-0.0025, -0.004), (0.0095, -0.004), (0.0120, 0.009), (0.0130, 0.019), (0.0180, 0.0262),
                                (0.0245, 0.0290), (0.0312, 0.0298), (0.0318, 0.0342), (0.0240, 0.0358),
                                (0.0130, 0.0325), (0.0050, 0.0285), (0.0000, 0.0215), (-0.0040, 0.0170),
                                (-0.0008, 0.0135), (-0.0025, 0.006)], 0.0045), 0.0012)]
    h.append(rod("cdark", [(0, 0.0195, -0.001), (0, 0.0188, -0.0065)], 0.0014))                    # firing pin
    for k in range(6):                                                                            # knurled spur
        h.append(box("cdark", (0, 0.0356 - k * 0.00025, 0.0190 + k * 0.0022), (0.0043, 0.0006, 0.0006)))
    h.append(screw(0.0015, 0.0042, -0.0045, 0.0022))
    part("w_pistol", "hammer", h)

    gate = plate("csteel", [(-0.0052, 0.009), (-0.0042, 0.0018), (0.000, -0.0002), (0.0042, 0.0018), (0.0052, 0.009),
                            (0.0052, 0.018), (-0.0052, 0.018)], 0.0018)                            # hinged at its foot
    cut(gate, box("cdark", (0.0018, 0.003, 0), (0.0008, 0.0009, 0.004)))                         # thumb groove
    part("w_pistol", "gate", [bevel(gate, 0.0008)])

    part("w_pistol", "round", [                                  # .45 cartridge, centred, points to -Z
        lathe("brass", [(0.019, 0.0), (0.019, 0.0066), (0.0168, 0.0066), (0.0168, 0.0054), (0.0155, 0.0054),
                        (0.0148, 0.0058), (-0.012, 0.0057), (-0.012, 0.0)], 24),
        lathe("lead", [(-0.012, 0.0), (-0.012, 0.0055), (-0.0165, 0.0053), (-0.0200, 0.0042), (-0.0222, 0.0024),
                       (-0.0228, 0.0)], 24),
        lathe("cdark", [(0.0188, 0.0), (0.0188, 0.0022), (0.0193, 0.0018), (0.0193, 0.0)], 12)])


# ----------------------------------------------------------------- shotgun ----

def shotgun():
    """Remington side by side, 12 gauge: hammerless box lock, two triggers, blued steel and walnut. Break action hinged
    at y = 0.05, z = -0.075; barrel axes x = ±0.019, y = 0.07"""
    r = [bevel(loft("gblue", [(0, y, z) for z, y in ((-0.0750, 0.0560), (-0.072, 0.056), (-0.03, 0.056), (0.015, 0.0565), (0.045, 0.0575), (0.066, 0.0575))],
                    [(0.0295, 0.0340, 0.36), (0.0300, 0.0345, 0.36), (0.0300, 0.0345, 0.36), (0.0295, 0.0335, 0.40),
                     (0.0275, 0.0315, 0.48), (0.0262, 0.0310, 0.52)], 40), 0.0012)]
    for s in (-1, 1):
        r.append(lathe("gblue", [(-0.078, 0.0), (-0.078, 0.0205), (-0.0755, 0.0218), (-0.070, 0.0222), (-0.060, 0.0195),
                                 (-0.050, 0.012), (-0.046, 0.0)], 32, (s * 0.019, 0.07, 0)))       # the round fences
        r.append(bevel(plate("gblue", [(-0.066, 0.036), (0.020, 0.036), (0.046, 0.046), (0.052, 0.058), (0.040, 0.068),
                                       (0.012, 0.074), (-0.034, 0.074), (-0.046, 0.066), (-0.066, 0.062)], 0.0012, s * 0.0298), 0.0009))
        r += [screw(0.049, -0.058, s * 0.0311, 0.0048), screw(0.044, -0.012, s * 0.0311, 0.0022), screw(0.047, 0.020, s * 0.0311, 0.0022),
              screw(0.060, 0.030, s * 0.0311, 0.0028)]                       # hinge pin, sear and lock pins
        x = s * 0.0311
        line = [(x, y, z) for z, y in ((-0.063, 0.0385), (0.019, 0.0385), (0.0435, 0.048), (0.0485, 0.058), (0.0385, 0.0660),
                                       (0.0115, 0.0715), (-0.033, 0.0715), (-0.0445, 0.0640), (-0.063, 0.0598), (-0.063, 0.0385))]
        r.append(loft("gworn", line, [(0.00025, 0.00025, 1)] * len(line), 6, (1, 0, 0)))            # border engraving
        r += (scroll((0.0555, -0.032), x, 0.0095, s, 0.3, "gworn") + scroll((0.0590, -0.006), x, 0.0080, -s, 2.6, "gworn")
              + scroll((0.0560, 0.012), x, 0.0055, s, 4.0, "gworn"))
    r.append(bevel(loft("gblue", [(0, 0.0905, -0.030), (0, 0.0915, 0.010), (0, 0.0885, 0.058), (0, 0.0792, 0.077), (0, 0.0706, 0.100)],
                        [(0.0085, 0.0022, 0.6), (0.0082, 0.0022, 0.6), (0.0080, 0.0022, 0.6), (0.0065, 0.0020, 0.6), (0.0045, 0.0018, 0.7)], 16), 0.0008))  # top tang
    r.append(lathe("gblue", [(0.0, 0.0), (0.0, 0.0078), (0.0028, 0.0070), (0.0034, 0.0)], 24))        # pivot of the lever
    r[-1].data.transform(Matrix.Translation(to_bl((0, 0.0925, 0.014))) @ Matrix.Rotation(math.pi / 2, 4, "X"))
    r.append(bevel(loft("gblue", [(0.0, 0.0945, 0.014), (0.0015, 0.0948, 0.030), (0.006, 0.0945, 0.044), (0.0125, 0.0935, 0.052)],
                        [(0.0052, 0.0018, 0.6), (0.0040, 0.0018, 0.6), (0.0050, 0.0020, 0.7), (0.0052, 0.0022, 0.8)], 14, (0, 0, 1)), 0.0007))
    r.append(bevel(box("gworn", (0, 0.0868, 0.0665), (0.0034, 0.0018, 0.0050)), 0.001))              # sliding safety
    guard = [(0, 0.024, -0.022), (0, 0.008, -0.024), (0, -0.003, -0.010), (0, -0.006, 0.028), (0, -0.002, 0.046),
             (0, 0.010, 0.057), (0, 0.0235, 0.064), (0, 0.0255, 0.080), (0, 0.0262, 0.100), (0, 0.0205, 0.125)]      # the tang let into the wood
    r.append(loft("gblue", guard, [(0.0058, 0.0018, 0.6)] * len(guard), 12))                       # flat guard and tang
    part("w_shotgun", "receiver", r)
    for n in "FR":                       # front and rear trigger: curved blades, pivot at the origin (the game puts them at y 0.025, z -0.002 and 0.030: a gloved finger fits between)
        part("w_shotgun", "trigger" + n, [blade(0.0022)])

    secs = [(0.062, 0.056, 0.026, 0.032, 0.5), (0.075, 0.053, 0.020, 0.027, 0.7), (0.10, 0.049, 0.0165, 0.0225, 0.85),
            (0.13, 0.045, 0.0175, 0.026, 0.8), (0.18, 0.036, 0.020, 0.036, 0.75), (0.26, 0.024, 0.0215, 0.046, 0.7),
            (0.33, 0.014, 0.022, 0.053, 0.65), (0.352, 0.012, 0.0215, 0.053, 0.6)]      # 33 cm from the rear trigger to the butt
    st = [loft("gwood", [(0, cy, z) for z, cy, _, _, _ in secs], [(hw, hh, e) for _, _, hw, hh, e in secs], 40)]
    st.append(bevel(loft("cdark", [(0, 0.012, 0.352), (0, 0.0115, 0.3615)], [(0.0218, 0.0535, 0.6)] * 2, 40), 0.0012))
    for y in (0.045, -0.022):
        st.append(lathe("csteel", [(0.361, 0.0), (0.361, 0.0035), (0.3625, 0.0026), (0.3625, 0.0)], 12, (0, y, 0)))

    def wrist(u, v, s):
        """a point on the side s of the stock between stations 1 and 4, u along, v across"""
        a = 1 + u * 3
        i = min(int(a), 3)
        z, cy, hw, hh, e = [secs[i][k] + (secs[i + 1][k] - secs[i][k]) * (a - i) for k in range(5)]
        ang = (v - 0.5) * 1.9
        return V(s * abs(math.cos(ang)) ** e * hw, cy - math.copysign(abs(math.sin(ang)) ** e, ang) * hh, z)

    for s in (-1, 1):
        st.append(chequer(lambda u, v: wrist(u, v, s), 13, 16))
    part("w_shotgun", "stock", st)

    b = []
    for s in (-1, 1):
        x = s * 0.019
        b.append(lathe("gblue", [(-0.0752, 0.0, "hole"), (-0.0752, 0.0106, "hole"), (-0.0752, 0.0205),
                                 (-0.135, 0.0205), (-0.152, 0.0190), (-0.40, 0.0178), (-0.712, 0.0168),
                                 (-0.7192, 0.0170), (-0.7205, 0.0158), (-0.7205, 0.0100), (-0.680, 0.0096, "hole"),
                                 (-0.680, 0.0, "hole")], 36, (x, 0.07, 0)))                        # open muzzles
    zz = [-0.078, -0.40, -0.715]
    b.append(loft("gblue", [(0, 0.0872, z) for z in zz],
                  [(0.0055, 0.0032, 0.3), (0.0048, 0.0030, 0.3), (0.0040, 0.0028, 0.3)], 12))        # rib
    b.append(loft("gblue", [(0, 0.0545, z) for z in (-0.17, -0.715)], [(0.006, 0.004, 0.4)] * 2, 12))
    b.append(bevel(box("gblue", (0, 0.045, -0.105), (0.008, 0.009, 0.026)), 0.003))                   # lumps
    b.append(lathe("brass", [(-0.0035, 0.0), (-0.0035, 0.0012), (-0.0015, 0.0021), (0.0015, 0.0021), (0.0035, 0.0012),
                             (0.0035, 0.0)], 14, (0, 0.0925, -0.705)))                                # bead
    part("w_shotgun", "barrels", b)

    fz = [-0.425, -0.418, -0.40, -0.33, -0.26, -0.20, -0.14, -0.104]
    fr = [(0.010, 0.006, 0.7), (0.018, 0.012, 0.7), (0.026, 0.016, 0.75), (0.028, 0.017, 0.75), (0.027, 0.017, 0.75),
          (0.0265, 0.0175, 0.72), (0.0275, 0.0185, 0.65), (0.0285, 0.0190, 0.60)]

    def fy(z):
        return 0.044 + 0.002 * (z + 0.33) / 0.1

    fo = [loft("gwood", [(0, fy(z), z) for z in fz], fr, 36)]
    fo.append(bevel(loft("gblue", [(0, fy(z), z) for z in (-0.106, -0.090, -0.0765)], [(0.0288, 0.0192, 0.58), (0.0290, 0.0195, 0.52), (0.0288, 0.0190, 0.45)], 32), 0.001))
    for s in (-1, 1):
        def grip(u, v, s=s):
            a = 0.35 - v * 1.25                                                                   # lower flank
            return V(s * abs(math.cos(a)) ** 0.75 * 0.0275, fy(-0.39 + u * 0.12)
                     + math.copysign(abs(math.sin(a)) ** 0.75, a) * 0.017, -0.39 + u * 0.12)
        fo.append(chequer(grip, 9, 26))
    part("w_shotgun", "forend", fo)

    for s, n in ((-1, "rimL"), (1, "rimR")):                     # case heads seen when broken open
        part("w_shotgun", n, [
            lathe("brass", [(-0.072, 0.0), (-0.072, 0.0122), (-0.0735, 0.0122), (-0.0735, 0.0108), (-0.078, 0.0108),
                            (-0.078, 0.0)], 24, (s * 0.019, 0.07, 0)),
            lathe("cdark", [(-0.0714, 0.0), (-0.0714, 0.0030), (-0.072, 0.0034), (-0.072, 0.0)], 14, (s * 0.019, 0.07, 0))])

    part("w_shotgun", "shell", shell12())


def blade(half):
    """a trigger, pivot at the origin: hollow to the front, the tip towards the muzzle"""
    pts = [(0.004, -0.0030, 0.0032), (-0.004, -0.0016, 0.0028), (-0.010, -0.0012, 0.0024), (-0.015, -0.0024, 0.0022), (-0.020, -0.0048, 0.0020), (-0.0235, -0.0080, 0.0015)]
    return loft("gworn", [(0, y, z) for y, z, _ in pts], [(half * (1 - 0.06 * k), t, 0.7) for k, (_, _, t) in enumerate(pts)], 12)


def shell12():
    """12 gauge: paper case, star crimp, brass head"""
    return ([
        lathe("red", [(0.0, 0.0), (0.0, 0.0105), (-0.057, 0.0105), (-0.060, 0.0092), (-0.0585, 0.0)], 28),
        bevel(lathe("brass", [(0.008, 0.0), (0.008, 0.0123), (0.0062, 0.0123), (0.0062, 0.0112), (-0.004, 0.0112),
                              (-0.004, 0.0)], 28), 0.0004, 1),
        lathe("cdark", [(0.0079, 0.0), (0.0079, 0.003), (0.0086, 0.0024), (0.0086, 0.0)], 14)]
        + [box("hole", (0.0046 * math.cos(a), 0.0046 * math.sin(a), -0.0592), (0.0006, 0.0006, 0.0005))
           for a in (k * math.tau / 6 for k in range(6))])


# ---------------------------------------------------------------- defender ----

def defender():
    """Winchester 1300 Defender, 12 gauge pump: 18" barrel, eight-round tube nearly to the muzzle, walnut stock and
    ribbed forend. Barrel axis y = 0.076, magazine y = 0.047. The wrist of the stock, the trigger and the butt are where the
    double's are, so the right hand holds both alike (HELD, gen_hero_grips.py); the forend has its thickness too"""
    yb, ym = 0.076, 0.047
    body = plate("gblue", [(-0.122, 0.0315), (-0.030, 0.0300), (0.040, 0.0300), (0.0640, 0.0330), (0.0690, 0.0600), (0.0650, 0.0770),
                           (0.0480, 0.0868), (0.0180, 0.0930), (-0.0050, 0.0945), (-0.116, 0.0945), (-0.122, 0.0900)], 0.0185)
    body = bevel(body, 0.0055, 4)
    cut(body, box("hole", (0.0165, yb + 0.001, -0.066), (0.0060, 0.0105, 0.0370)),              # ejection port, on the right
        box("hole", (0, 0.029, -0.066), (0.0125, 0.0100, 0.0400)))                               # loading port, underneath
    r = [body]
    r.append(box("gworn", (0, 0.0395, -0.066), (0.0120, 0.0012, 0.0390)))                        # shell lifter
    r.append(bevel(lathe("gworn", [(-0.100, 0.0), (-0.100, 0.0100), (-0.032, 0.0100), (-0.032, 0.0)], 28, (0.0045, yb, 0)), 0.0008))   # the bolt in its port
    r.append(box("cdark", (0.0140, yb + 0.0035, -0.088), (0.0010, 0.0026, 0.0105)))              # extractor
    r.append(lathe("gblue", [(-0.119, 0.0), (-0.119, 0.0150), (-0.1275, 0.0150), (-0.1290, 0.0138), (-0.1290, 0.0)], 32, (0, ym, 0)))
    for s in (-1, 1):
        for z, y in ((0.012, 0.0375), (0.044, 0.0375)):                                          # the pins of the trigger group
            r.append(lathe("gworn", [(0.0, 0.0), (0.0, 0.0024), (0.0005, 0.0020), (0.0005, 0.0)], 14))
            r[-1].data.transform(Matrix.Translation(to_bl((s * 0.0184, y, z))) @ Matrix.Rotation(-s * math.pi / 2, 4, "Z"))
        r.append(box("gworn", (s * 0.01855, 0.066, 0.020), (0.0001, 0.0007, 0.024)))             # roll-marked name and line
        r.append(box("gworn", (s * 0.01855, 0.0625, 0.020), (0.0001, 0.0003, 0.024)))
    guard = [(0, 0.027, -0.020), (0, 0.010, -0.019), (0, -0.002, -0.009), (0, -0.006, 0.012), (0, -0.006, 0.030), (0, -0.002, 0.046),
             (0, 0.010, 0.057), (0, 0.0235, 0.064), (0, 0.030, 0.070)]
    r.append(loft("poly", guard, [(0.0066, 0.0022, 0.6)] * len(guard), 14))
    r.append(bevel(box("poly", (0, 0.0285, 0.022), (0.0130, 0.0035, 0.044)), 0.0015))            # trigger housing
    r.append(rod("gworn", [(-0.0120, 0.0215, -0.0135), (0.0120, 0.0215, -0.0135)], 0.0034, 14))  # cross-bolt safety
    part("w_defender", "receiver", r)

    part("w_defender", "trigger", [blade(0.0030)])

    secs = [(0.045, 0.0560, 0.0165, 0.0225, 0.5), (0.0635, 0.0555, 0.0183, 0.0245, 0.5), (0.078, 0.053, 0.0185, 0.0250, 0.7), (0.10, 0.049, 0.0165, 0.0225, 0.85),
            (0.13, 0.045, 0.0175, 0.026, 0.8), (0.18, 0.036, 0.0195, 0.036, 0.75), (0.26, 0.024, 0.0205, 0.046, 0.7),
            (0.33, 0.014, 0.0210, 0.053, 0.65), (0.338, 0.013, 0.0210, 0.0535, 0.6)]
    st = [loft("gwood", [(0, cy, z) for z, cy, _, _, _ in secs], [(hw, hh, e) for _, _, hw, hh, e in secs], 40)]
    pad = [(0.322, 0.0190), (0.338, 0.0202), (0.341, 0.0202), (0.341, 0.0214), (0.346, 0.0214), (0.346, 0.0200), (0.3485, 0.0200), (0.3485, 0.0214),
           (0.3535, 0.0214), (0.3535, 0.0200), (0.356, 0.0200), (0.356, 0.0214), (0.3600, 0.0212), (0.3625, 0.0190)]       # ventilated rubber pad
    st.append(loft("cdark", [(0, 0.0120, z) for z, _ in pad], [(w, w + 0.0325, 0.6) for _, w in pad], 40))

    def side(u, v, s):
        """a point of the pistol grip's side: u along, v across"""
        i = min(int(2 + u * 2), 3)
        a = 2 + u * 2 - i
        z, cy, hw, hh, e = [secs[i][k] + (secs[i + 1][k] - secs[i][k]) * a for k in range(5)]
        ang = (v - 0.5) * 1.8
        return V(s * abs(math.cos(ang)) ** e * hw, cy - math.copysign(abs(math.sin(ang)) ** e, ang) * hh, z)
    for s in (-1, 1):
        st.append(chequer(lambda u, v: side(u, v, s), 12, 12))
    st.append(rod("cdark", [(0, -0.0235, 0.297), (0, -0.0330, 0.297)], 0.0035, 12))               # sling stud
    part("w_defender", "stock", st)

    b = [lathe("gblue", [(-0.115, 0.0), (-0.115, 0.0148), (-0.150, 0.0146), (-0.190, 0.0128), (-0.300, 0.0114), (-0.5870, 0.0108),
                         (-0.5890, 0.0106), (-0.5900, 0.0098), (-0.5900, 0.0093), (-0.550, 0.0092, "hole"), (-0.550, 0.0, "hole")], 40, (0, yb, 0)),
         lathe("gblue", [(-0.120, 0.0), (-0.120, 0.0132), (-0.546, 0.0132), (-0.546, 0.0146), (-0.566, 0.0146), (-0.570, 0.0136),
                         (-0.572, 0.0080), (-0.572, 0.0)], 36, (0, ym, 0))]                       # magazine tube and its cap
    for k in range(18):                                                                          # knurled cap
        a = k * math.tau / 18
        b.append(box("gblue", (math.cos(a) * 0.0146, ym + math.sin(a) * 0.0146, -0.556), (0.0008, 0.0008, 0.008)))
    b.append(bevel(plate("gblue", [(-0.541, ym + 0.010), (-0.529, ym + 0.010), (-0.529, yb - 0.004), (-0.541, yb - 0.004)], 0.0065), 0.0015))   # barrel ring
    b.append(lathe("gblue", [(-0.543, 0.0132), (-0.543, 0.0152), (-0.527, 0.0152), (-0.527, 0.0132)], 32, (0, ym, 0)))
    b.append(lathe("brass", [(-0.0035, 0.0), (-0.0035, 0.0012), (-0.0015, 0.0021), (0.0015, 0.0021), (0.0035, 0.0012),
                             (0.0035, 0.0)], 14, (0, yb + 0.0125, -0.578)))                       # bead
    part("w_defender", "barrel", b)

    # the forend at rest, forward; pumped it comes 7.5 cm back (gen_hero_actions.py)
    fz, fr = [-0.375, -0.371], [(0.0195, 0.0160, 0.75), (0.0230, 0.0190, 0.75)]
    for k in range(11):                                                                          # the ribs
        z = -0.366 + k * 0.0137
        fz += [z, z + 0.0085, z + 0.0095, z + 0.0120]
        fr += [(0.0252, 0.0205, 0.72)] * 2 + [(0.0234, 0.0189, 0.72)] * 2
    fz += [-0.214, -0.208, -0.205]
    fr += [(0.0252, 0.0205, 0.70), (0.0245, 0.0200, 0.70), (0.0215, 0.0170, 0.70)]
    fo = [loft("gwood", [(0, 0.0445, z) for z in fz], fr, 40)]
    for s in (-1, 1):                                                                            # action bars, into the receiver
        fo.append(box("gblue", (s * 0.0152, ym, -0.155), (0.0010, 0.0040, 0.060)))
    part("w_defender", "forend", fo)

    part("w_defender", "shell", shell12())


# --------------------------------------------------------------------- axe ----

def smooth01(a, b, x):
    t = max(0.0, min(1.0, (x - a) / (b - a)))
    return t * t * (3 - 2 * t)


def axe():
    """a hickory-handled axe, old and hacked about: curved handle with a slanted fawn's foot, black collar, the end of the wood
    in the eye with its two ring wedges; wide bearded head, bitten edge. The hand holds it at y = 0.02"""
    stations = [(-0.0890, 0.0135, 0.0205), (-0.0870, 0.0152, 0.0238), (-0.0800, 0.0158, 0.0250), (-0.0700, 0.0152, 0.0240), (-0.056, 0.0136, 0.0208),
                (-0.040, 0.0124, 0.0184), (-0.02, 0.0118, 0.0176), (0.0, 0.0117, 0.0175), (0.05, 0.0116, 0.0173), (0.09, 0.0116, 0.0178),
                (0.14, 0.0120, 0.0195), (0.19, 0.0122, 0.0205), (0.24, 0.0120, 0.0200), (0.29, 0.0118, 0.0200), (0.33, 0.0120, 0.0215), (0.366, 0.0122, 0.0225),
                (0.40, 0.0118, 0.0225), (0.4445, 0.0116, 0.0225), (0.4465, 0.0108, 0.0215)]
    path = [Vector((0, y, handle_z(min(y, AXE_EYE)) + 0.007 * smooth01(-0.045, -0.085, y))) for y, _, _ in stations]
    wood = loft("awood", path, [(a, b, 0.88) for _, a, b in stations], 40)
    slope = -math.tan(AXE_TILT)                                  # the end lies in the plane of the top of the head
    for v in wood.data.vertices:                                 # the foot is sawn off at a slant
        v.co.z += slope * (-v.co.y - handle_z(AXE_EYE)) * smooth01(0.42, 0.44, v.co.z)
        v.co.z += 0.45 * (-v.co.y - handle_z(v.co.z)) * smooth01(-0.062, -0.084, v.co.z)
    hacks = []
    for y, side, front, turn, deep in ((0.305, 1, -0.6, 0.5, 0.0036), (0.283, 1, -0.7, 0.35, 0.0028), (0.246, -1, -0.5, -0.4, 0.0034), (0.205, 1, 0.5, -0.5, 0.0026),
                                       (0.168, -1, 0.3, 0.6, 0.0030), (0.128, 1, -0.4, 0.3, 0.0022), (0.318, -1, 0.1, 0.4, 0.0030), (-0.058, 1, 0.4, 0.5, 0.0024)):
        a, b = np.interp(y, [q[0] for q in stations], [q[1] for q in stations]), np.interp(y, [q[0] for q in stations], [q[2] for q in stations])
        n = Vector((side * abs(math.cos(front)), 0, math.sin(front))).normalized()
        at = V(n.x * a, y, handle_z(y) + n.z * b)
        along = Vector((-n.z, 0, n.x)) * math.cos(turn) + Vector((0, 1, 0)) * math.sin(turn)
        up = n.cross(along)
        tri = [at - n * deep, at + n * 0.004 + up * 0.0045, at + n * 0.004 - up * 0.0016]            # struck from above
        hacks.append(rings([[p + along * q for p in tri] for q in (-0.03, 0.03)], "acut"))
    h = [cut(wood, *hacks)]
    h[0].data.materials.append(material("aend"))
    for p in h[0].data.polygons:                                 # pale end grain in the eye
        if p.center.z > 0.435 and p.normal.z > 0.8:
            p.material_index = len(h[0].data.materials) - 1
    collar = [(0.336, 0.0135, 0.0232), (0.338, 0.0146, 0.0243), (0.360, 0.0148, 0.0247), (0.364, 0.0146, 0.0245)]
    h.append(loft("awood", [(0, y, handle_z(y)) for y, _, _ in collar], [(a, b, 0.88) for _, a, b in collar], 40))
    for d in (-0.0100, 0.0105):                                  # ring wedges driven into the end grain
        ring = [(0.0066 * math.cos(a), 0.4468 + slope * (d + 0.0066 * math.sin(a)), handle_z(AXE_EYE) + d + 0.0066 * math.sin(a)) for a in (i * math.tau / 24 for i in range(25))]
        h.append(loft("aring", ring, [(0.0009, 0.0009, 0.7)] * 25, 8, (0, 1, 0)))
    part("w_axe", "handle", h)

    ez = handle_z(AXE_EYE)
    from mathutils import noise

    def at(d, h, x):
        return V(x, AXE_EYE + h * math.cos(AXE_TILT) + d * math.sin(AXE_TILT), ez - d * math.cos(AXE_TILT) + h * math.sin(AXE_TILT))

    def thick(d, left, v):
        """half thickness: the block round the eye, hollow cheeks, then the ground bevel"""
        t = float(np.interp(d, [-0.045, 0.026, 0.050, 0.080, 0.120, 0.170, 0.24], [0.0178, 0.0182, 0.0128, 0.0078, 0.0053, 0.0040, 0.0034]))
        t *= 1 - 0.30 * smooth01(0.020, 0.0, min(v, 1 - v))      # rounded rims
        return max(0.00025, min(t, 0.00025 + left * 0.27))
    us = [1 - (1 - k / 44) ** 1.35 for k in range(45)]
    vs = [0, 0.006, 0.02] + [0.02 + 0.96 * k / 110 for k in range(1, 110)] + [0.98, 0.994, 1]
    grid = []
    for v in vs:
        e = float(axe_edge(v))
        for u in us:
            d = -0.045 + (e + 0.045) * u
            lo, hi = float(axe_bottom(d)), float(axe_top(d))
            h, x = lo + (hi - lo) * v, thick(d, e - d, v)
            dent = 0.0007 * noise.noise(Vector((d * 45, h * 45, 3))) + 0.00035 * noise.noise(Vector((d * 160, h * 160, 9)))
            mush = 0.0016 * noise.noise(Vector((h * 120, 1, 1))) * smooth01(-0.030, -0.045, d)            # the poll has been a hammer
            x += (dent + mush) * smooth01(0.010, 0.022, e - d)
            grid.append((d + mush, h, x))
    n, faces = len(us), []
    for s in (1, -1):
        for j in range(len(vs) - 1):
            for i in range(n - 1):
                faces.append([at(grid[k][0], grid[k][1], s * grid[k][2]) for k in (j * n + i, j * n + i + 1, (j + 1) * n + i + 1, (j + 1) * n + i)])
    border = ([i for i in range(n)] + [j * n + n - 1 for j in range(1, len(vs))] + [(len(vs) - 1) * n + i for i in range(n - 2, -1, -1)]
              + [j * n for j in range(len(vs) - 2, 0, -1)])
    for p, q in zip(border, border[1:] + border[:1]):
        faces.append([at(*grid[p]), at(*grid[q]), at(grid[q][0], grid[q][1], -grid[q][2]), at(grid[p][0], grid[p][1], -grid[p][2])])
    part("w_axe", "head", [solid(faces, ["asteel"] * len(faces))])


# ------------------------------------------------------------------ export ----

def export(weapon):
    """one OBJ per weapon, an "o" per part; the game turns it half round Y, so (-x, y, -z) is written"""
    out = [f"# {weapon} - exported by tools/gen_weapons_blend.py from weapons.blend", f"mtllib {weapon}.mtl"]
    nv = nn = 0
    for name in PARTS[weapon]:
        me = bpy.data.objects[f"{weapon}.{name}"].data
        me.calc_loop_triangles()
        out.append(f"o {name}")
        out += ["v %.6f %.6f %.6f" % (-v.co.x, v.co.z, v.co.y) for v in me.vertices]
        seen, normals, faces, last = {}, me.corner_normals, [], None
        for tri in me.loop_triangles:
            mat = me.materials[tri.material_index].name
            if mat != last:
                faces.append(f"usemtl {mat}")
                last = mat
            idx = []
            for li, vi in zip(tri.loops, tri.vertices):
                n = normals[li].vector
                key = (round(-n.x, 3), round(n.z, 3), round(n.y, 3))
                if key not in seen:
                    seen[key] = nn + len(seen) + 1
                    out.append("vn %.3f %.3f %.3f" % key)
                idx.append(f"{nv + vi + 1}//{seen[key]}")
            faces.append("f " + " ".join(idx))
        out += faces
        nv, nn = nv + len(me.vertices), nn + len(seen)
        print(f"{weapon}.{name}: {len(me.loop_triangles)} triangles")
    with open(os.path.join(DIR, weapon + ".obj"), "w") as f:
        f.write("\n".join(out) + "\n")
    with open(os.path.join(DIR, weapon + ".mtl"), "w") as f:
        f.write("".join("newmtl %s\nKd %.3f %.3f %.3f\n\n" % (m, *c) for m, c in MATS.items()))


MAKE = {"w_pistol": pistol, "w_shotgun": shotgun, "w_axe": axe, "w_defender": defender}
only = sys.argv[sys.argv.index("--rebuild") + 1:] if "--rebuild" in sys.argv else []
if os.path.exists(BLEND) and ("--rebuild" not in sys.argv or only):
    bpy.ops.wm.open_mainfile(filepath=BLEND)
    for ob in [o for o in bpy.data.objects if o.name.split(".")[0] in only]:
        bpy.data.meshes.remove(ob.data)                          # the object goes with it
else:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    only = list(MAKE)
for weapon in only:
    MAKE[weapon]()
if only:
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)
for weapon in PARTS:
    export(weapon)
