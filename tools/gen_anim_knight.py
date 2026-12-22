"""Builds the brute (type "knight"), a rotting colossus, rigs it and exports
assets/models/monsters/knight.iqm.

Usage (from the project folder):
  /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/gen_anim_knight.py

Same skeleton, clips and exporter as the ghoul (gen_anim_grunt.py), on a bigger
body. If knight.blend exists it is only exported, so hand edits are kept; add
"-- --rebuild" to make mesh and blend again (also writes knight.obj, the
fallback drawn without knight.iqm).
"""
import math
import os
import random
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bmesh
import bpy
from mathutils import Matrix, Vector, noise

import gen_anim_grunt as base

SIDES = (("L", -1), ("R", 1))               # Blender x: the game's left is x < 0
SH, EL, WR = (0.64, 0, 2.15), (0.69, 0, 1.72), (0.70, 0.01, 1.22)
HIP = 0.28
HAND = (2.8, 3.1, 1.95)                     # the ghoul's hand, enlarged


def hand_point(x, p):
    """a point of the ghoul's hand (side x) carried onto this body"""
    g = (base.WRIST * x, 0, 1.09)
    k = (WR[0] * x, WR[1], WR[2])
    return tuple(k[i] + HAND[i] * (p[i] - g[i]) for i in range(3))


def bones():
    out = [("pelvis", None, (0, 0, 1.2), (0, 0, 1.45)),
           ("spine", "pelvis", (0, 0, 1.45), (0, 0, 1.75)),
           ("chest", "spine", (0, 0, 1.75), (0, 0, 2.15)),
           ("head", "chest", (0, 0, 2.25), (0, 0, 2.85)),
           ("jaw", "head", (0, 0.02, 2.45), (0, 0.24, 2.28))]
    ghoul = {b[0]: b for b in base.BONES}
    for side, x in SIDES:
        sh, el, wr = (SH[0] * x, *SH[1:]), (EL[0] * x, *EL[1:]), (WR[0] * x, *WR[1:])
        out += [("upperarm." + side, "chest", sh, el),
                ("forearm." + side, "upperarm." + side, el, wr),
                ("thigh." + side, "pelvis", (HIP * x, 0, 1.2), (HIP * x, 0, 0.70)),
                ("shin." + side, "thigh." + side, (HIP * x, 0, 0.70), (HIP * x, 0, 0.15)),
                ("foot." + side, "shin." + side, (HIP * x, 0, 0.15), (HIP * x, 0.25, 0.06))]
        for name in ("hand.", "fingers.", "tips.", "thumb."):
            _, parent, head, tail = ghoul[name + side]
            out.append((name + side, parent, hand_point(x, head), hand_point(x, tail)))
    return out


def weights(part, v):
    side, z = part[-1], v.z
    for prefix, bone in (("k_hand", "hand."), ("k_digit", "fingers."), ("k_tip", "tips."), ("k_claw", "tips."),
                         ("k_thumb", "thumb."), ("k_shackle", "forearm."), ("k_boot", "foot."), ("k_talon", "foot.")):
        if part.startswith(prefix):
            return [(bone + side, 1.0)]
    if part.startswith("k_leg"):
        if z < 0.3:
            return base.ramp(z, 0.16, 0.06, "foot." + side, "shin." + side)
        return base.ramp(z, 0.70, 0.08, "shin." + side, "thigh." + side)
    if part.startswith("k_arm"):
        return base.ramp(z, 1.72, 0.08, "forearm." + side, "upperarm." + side)
    if part in ("k_torso", "k_ribs", "k_chest", "k_spine"):
        if z > 2.2:
            return base.ramp(z, 2.28, 0.08, "chest", "head")
        if z < 1.6:
            return base.ramp(z, 1.45, 0.15, "pelvis", "spine")
        return base.ramp(z, 1.78, 0.18, "spine", "chest")
    if part in ("k_jaw", "k_jawteeth"):
        return [("jaw", 1.0)]
    if part in ("k_head", "k_socket", "k_teeth", "k_eyeL", "k_eyeR", "k_hornL", "k_hornR"):
        return [("head", 1.0)]
    return [("pelvis", 1.0)]


# ------------------------------------------------------------------- mesh ----

class Flesh:
    """closed blobs and capsules, melted into one skin by a voxel remesh"""

    def __init__(self):
        self.bm = bmesh.new()

    def ball(self, c, rx, ry=None, rz=None):
        ry, rz = ry or rx, rz or rx
        bmesh.ops.create_icosphere(self.bm, subdivisions=2, radius=1,
                                   matrix=Matrix.Translation(c) @ Matrix.Diagonal((rx, ry, rz, 1)))
        return self

    def limb(self, points, radii):
        for (a, b), (r0, r1) in zip(zip(points, points[1:]), zip(radii, radii[1:])):
            a, b = Vector(a), Vector(b)
            turn = Vector((0, 0, 1)).rotation_difference(b - a).to_matrix().to_4x4()
            bmesh.ops.create_cone(self.bm, cap_ends=True, segments=12, radius1=r0, radius2=r1,
                                  depth=(b - a).length, matrix=Matrix.Translation((a + b) / 2) @ turn)
        for p, r in zip(points, radii):
            self.ball(p, r)
        return self

    def make(self, name, keep=0.3, lumps=0.012, voxel=0.02):
        me = bpy.data.meshes.new(name)
        self.bm.to_mesh(me)
        self.bm.free()
        o = bpy.data.objects.new(name, me)
        bpy.context.scene.collection.objects.link(o)
        m = o.modifiers.new("remesh", 'REMESH')
        m.mode, m.voxel_size = 'VOXEL', voxel
        o.modifiers.new("decimate", 'DECIMATE').ratio = keep
        out = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        o.modifiers.clear()
        o.data = out
        out.name = name
        normals = [v.normal.copy() for v in out.vertices]
        for v, n in zip(out.vertices, normals):     # rotten, uneven skin
            v.co += n * lumps * noise.noise(v.co * 11)
        for p in out.polygons:
            p.use_smooth = True


def torso():
    t = Flesh().ball((0, 0, 1.25), .30, .21, .17).ball((0, .03, 1.48), .29, .24, .23).ball((0, -.01, 1.80), .38, .27, .29)
    t.ball((0, -.13, 2.05), .37, .22, .21)                             # hunch
    for x in (-1, 1):
        t.ball((x * .18, .15, 1.93), .21, .14, .14)                    # chest muscles
        t.ball((x * .25, -.07, 1.75), .18, .17, .29)
        t.ball((x * .45, -.02, 2.11), .19, .16, .14)
        t.limb([(x * .40, -.04, 2.14), (x * .08, -.03, 2.28)], [.09, .08])      # neck muscles
        for z in (1.40, 1.52, 1.64):
            t.ball((x * .085, .225, z), .085, .06, .058)
    t.limb([(0, -.04, 2.02), (0, .03, 2.36)], [.17, .13])
    t.make("k_torso", keep=0.22)

    w = Flesh().ball((-.19, .235, 1.63), .15, .075, .20).ball((-.27, .19, 1.55), .10, .08, .12)   # open wound
    w.make("k_chest", keep=0.35, lumps=0.022, voxel=0.014)
    r = base.Shape()
    for i, z in enumerate((1.52, 1.60, 1.68, 1.76)):
        r.path([(-.34, .17, z - .04), (-.24, .30, z - .01), (-.12, .315, z + .01), (-.04, .27, z)],
               [.022, .024, .02, .012])
    r.make("k_ribs")

    s = base.Shape()                                # bone breaking out of the back
    for i, z in enumerate((1.62, 1.78, 1.94, 2.08, 2.20)):
        y = -.24 - .02 * i + (.08 if i == 4 else 0)
        s.path([(0, y, z), (0, y - .15, z + .07), (0, y - .21, z + .20)], [.05, .028, .002])
    for x in (-1, 1):
        for a, b in (((x * .34, -.14, 2.18), (x * .47, -.30, 2.38)), ((x * .50, -.06, 2.22), (x * .68, -.14, 2.40))):
            s.rod(a, b, .045, .002)
    s.make("k_spine", smooth=False)


def clothes(rnd):
    b = base.Shape().loft([(0, .0, z, rx, ry) for z, rx, ry in ((1.19, .325, .235), (1.24, .34, .25), (1.31, .335, .25))])
    for i in range(12):                             # iron belt and its rivets
        a = 2 * math.pi * (i + .5) / 12
        b.ball((.345 * math.cos(a), .255 * math.sin(a), 1.25), .022)
    b.make("k_belt")
    r = base.Shape()
    for i in range(18):
        a = 2 * math.pi * i / 18
        long = .62 if abs(math.sin(a)) > .9 else .42
        r.ribbon((.33 * math.cos(a), .25 * math.sin(a), 1.22), rnd.uniform(long * .6, long), .065, rnd,
                 (.08 * math.cos(a), .07 * math.sin(a), 0))
    r.make("k_rags", smooth=False)


def head():
    h = Flesh().ball((0, -.01, 2.60), .21, .22, .19).ball((0, .13, 2.45), .10, .07, .09)
    h.limb([(-.17, .15, 2.61), (-.06, .215, 2.60), (0, .21, 2.575), (.06, .215, 2.60), (.17, .15, 2.61)],
           [.05, .055, .045, .055, .05])            # brow
    for x in (-1, 1):
        h.limb([(x * .10, .185, 2.50), (x * .17, .11, 2.485), (x * .19, .0, 2.50)], [.026, .042, .03])   # cheekbone, the cheek sunk under it
        h.limb([(x * .19, -.02, 2.55), (x * .29, -.07, 2.60), (x * .38, -.13, 2.70)], [.05, .032, .006])   # ears
    h.make("k_head", keep=0.3, lumps=0.008, voxel=0.015)

    k = base.Shape()
    for x in (-1, 1):
        k.ball((x * .085, .195, 2.535), .048, .8)
        k.path([(x * .006, .212, 2.51), (x * .020, .212, 2.475), (x * .026, .205, 2.445)], [.008, .017, .006])   # the nose rotted away
    k.make("k_socket")
    for side, x in SIDES:
        base.Shape().ball((x * .085, .238, 2.535), .019, .75).make("k_eye" + side)

    j = Flesh().limb([(-.17, .0, 2.46), (-.155, .11, 2.33), (-.08, .21, 2.29), (0, .235, 2.285), (.08, .21, 2.29),
                      (.155, .11, 2.33), (.17, .0, 2.46)], [.05, .065, .055, .065, .055, .065, .05])
    j.make("k_jaw", keep=0.3, lumps=0.006, voxel=0.015)

    up, low = base.Shape(), base.Shape()
    for i in range(8):
        a = math.radians(40 + 100 * i / 7)
        x, y = .115 * math.cos(a), .16 + .085 * math.sin(a)
        up.rod((x, y, 2.40), (x, y + .008, 2.33 - .012 * (i % 2)), .014, .001, seg=5)
        low.rod((x * .9, y, 2.33), (x * .9, y + .005, 2.375 + .012 * ((i + 1) % 2)), .012, .001, seg=5)
    for x in (-1, 1):                               # tusks
        low.path([(x * .12, .20, 2.33), (x * .14, .27, 2.40), (x * .125, .29, 2.49)], [.032, .022, .002])
    up.make("k_teeth", smooth=False)
    low.make("k_jawteeth", smooth=False)

    for side, x in SIDES:
        pts = [(x * .12, -.01, 2.73), (x * .29, -.03, 2.84), (x * .41, -.02, 3.00), (x * .42, .06, 3.15),
               (x * .34, .14, 3.26)]
        radii = [.085, .072, .054, .033, .002]
        c = base.Shape().path(pts, radii)
        for (a, b), (r0, r1) in zip(zip(pts, pts[1:]), zip(radii, radii[1:])):  # growth rings
            for f in (.25, .7):
                p, d = Vector(a).lerp(Vector(b), f), (Vector(b) - Vector(a)).normalized()
                r = r0 + (r1 - r0) * f
                c.rod(p - d * .018, p, r, r * 1.22, seg=8).rod(p, p + d * .018, r * 1.22, r, seg=8)
        c.make("k_horn" + side, smooth=False)


def limbs():
    for side, x in SIDES:
        sh, el, wr = Vector((SH[0] * x, *SH[1:])), Vector((EL[0] * x, *EL[1:])), Vector((WR[0] * x, *WR[1:]))
        a = Flesh().ball(sh + Vector((x * .01, 0, -.02)), .18, .18, .18).limb([sh, el, wr], [.135, .105, .085])
        a.ball(sh.lerp(el, .55) + Vector((0, .04, 0)), .14, .145, .19)
        a.ball(el.lerp(wr, .35) + Vector((x * .01, .01, 0)), .15, .145, .21)
        a.make("k_arm" + side, keep=0.2)

        s = base.Shape()                            # shackle with a broken chain
        c = el.lerp(wr, .84)
        s.rod(c + Vector((0, 0, .045)), c - Vector((0, 0, .045)), .118, .11, seg=14)
        for i in range(4):
            top = c + Vector((x * .115, 0, -.03 - .075 * i))
            u = Vector((.028, 0, 0)) if i % 2 == 0 else Vector((0, .028, 0))
            s.path([top, top + u + Vector((0, 0, -.045)), top + Vector((0, 0, -.09)),
                    top - u + Vector((0, 0, -.045)), top], [.009] * 5)
        s.make("k_shackle" + side)

        hx = HIP * x
        g = Flesh().limb([(hx, 0, 1.2), (hx, 0, .70), (hx, 0, .15)], [.165, .11, .085])
        g.ball((hx + x * .01, .01, .98), .175, .185, .24).ball((hx, .06, .70), .075)
        g.ball((hx, -.045, .50), .12, .13, .18)
        g.make("k_leg" + side, keep=0.2)

        f = Flesh().limb([(hx, -.04, .09), (hx, .16, .07)], [.10, .095]).ball((hx, 0, .14), .095)
        claws = base.Shape()
        for i in (-1, 0, 1):
            tx = hx + i * .065
            f.limb([(hx + i * .04, .14, .065), (tx + i * .015, .30, .045)], [.055, .04])
            claws.path([(tx + i * .015, .31, .06), (tx + i * .018, .37, .05), (tx + i * .02, .40, .005)], [.026, .015, .001])
        f.make("k_boot" + side, keep=0.3, lumps=0.006, voxel=0.015)
        claws.make("k_talon" + side, smooth=False)


def hands():
    base.hands()                                    # jointed bones of the ghoul's hand, enlarged and fleshed
    for side, x in SIDES:
        g = (base.WRIST * x, 0, 1.09)
        k = (WR[0] * x, WR[1], WR[2])
        carry = Matrix.Translation(k) @ Matrix.Diagonal((*HAND, 1)) @ Matrix.Translation(Vector(g) * -1)
        for name in ("hand", "digit", "tip", "claw", "thumb"):
            o = bpy.data.objects["g_%s%s" % (name, side)]
            o.data.transform(carry)
            o.name = o.data.name = "k_%s%s" % (name, side)
        palm = bpy.data.objects["k_hand" + side]
        palm.name = "palm_bones"
        f = Flesh().ball((k[0], k[1], k[2] - .07), .095, .055, .11)
        f.make("k_hand" + side, keep=0.3, lumps=0.006, voxel=0.012)
        bpy.data.objects.remove(palm)


def dress():
    rnd = random.Random(11)                         # same tears at every rebuild
    for o in list(bpy.context.scene.objects):
        bpy.data.objects.remove(o)
    torso()
    clothes(rnd)
    head()
    limbs()
    hands()


ghoul_clips = base.clips


def clips():
    out = ghoul_clips()
    for name in ("idle", "walk"):                   # heavy arms hang, instead of reaching out
        for pose in out[name].values():
            for bone in ("upperarm.L", "upperarm.R"):
                p, y, r = pose[bone]
                pose[bone] = (p - 0.8, y * 0.4, r)
    return out


if __name__ == "__main__":
    base.NAME, base.SKIP = "knight", ()
    base.BONES, base.weights, base.dress, base.clips = bones(), weights, dress, clips
    base.run()
