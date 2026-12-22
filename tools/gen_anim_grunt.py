"""Rigs the ghoul in Blender and exports assets/models/monsters/grunt.iqm.

Usage (from the project folder):
  /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/gen_anim_grunt.py

If grunt.blend exists it is only exported, so hand edits are kept: open it,
retouch the actions (idle, walk, attack, pain, death; 30 fps), save, run the
command above. Add "-- --rebuild" to recreate it from grunt.obj (overwrites it).
Rebuilding also makes the skull, the bones and the rags (see dress) again and writes it into
grunt.obj, so the fallback without grunt.iqm wears it too.

The game takes the leg bones (thigh, shin, foot) from its own gait, which
follows the terrain: the leg keys are only a preview. The arms of a corpse come
from the physics. Bone rotations and locations are exported, bone scale is not.
"""
import math
import os
import random
import struct
import sys

import bpy
from mathutils import Matrix, Quaternion, Vector

DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "models", "monsters")
NAME, SKIP = "grunt", ("g_armL", "g_armR")    # gen_anim_knight.py reuses all this
CLIPS = ("idle", "walk", "attack", "pain", "death")
FPS = 30
REWRITE = True                                # gen_anim_flyers.py keeps its .obj as they are

# name, parent, head, tail: Blender space (front +Y, up +Z); ".L" is the game's left (x < 0 here)
BONES = [("pelvis", None, (0, 0, 1.0), (0, 0, 1.25)),
         ("spine", "pelvis", (0, 0, 1.25), (0, 0, 1.55)),
         ("chest", "spine", (0, 0, 1.55), (0, 0, 1.9)),
         ("head", "chest", (0, 0, 1.95), (0, 0, 2.45)),
         ("jaw", "head", (0, 0.05, 2.1), (0, 0.22, 2.0))]
for side, s in (("L", -1), ("R", 1)):
    BONES += [("upperarm." + side, "chest", (0.27 * s, 0, 1.85), (0.27 * s, 0, 1.42)),
              ("forearm." + side, "upperarm." + side, (0.27 * s, 0, 1.42), (0.25 * s, 0, 1.09)),
              ("thigh." + side, "pelvis", (0.12 * s, 0, 1.0), (0.12 * s, 0, 0.56)),
              ("shin." + side, "thigh." + side, (0.12 * s, 0, 0.56), (0.12 * s, 0, 0.14)),
              ("foot." + side, "shin." + side, (0.12 * s, 0, 0.14), (0.12 * s, 0.2, 0.05)),
              ("hand." + side, "forearm." + side, (0.25 * s, 0, 1.09), (0.25 * s, 0, 0.99)),
              ("fingers." + side, "hand." + side, (0.25 * s, 0, 0.99), (0.25 * s, 0, 0.91)),
              ("tips." + side, "fingers." + side, (0.25 * s, 0, 0.91), (0.25 * s, 0, 0.845)),
              ("thumb." + side, "hand." + side, (0.22 * s, 0, 1.06), (0.18 * s, -0.005, 0.99))]


def ramp(z, mid, half, low, high):
    """weights of the two bones that meet at height mid"""
    k = min(1.0, max(0.0, (z - (mid - half)) / (2 * half)))
    return [(low, 1 - k), (high, k)]


def weights(part, v):
    side, z = part[-1], v.z
    if part.startswith(("g_leg", "g_foot", "g_strip", "g_talon")):
        if z < 0.35:
            return ramp(z, 0.15, 0.04, "foot." + side, "shin." + side)
        return ramp(z, 0.56, 0.05, "shin." + side, "thigh." + side)
    if part.startswith(("g_arm", "g_humerus", "g_ulna", "g_sinew")):
        return ramp(z, 1.425, 0.02, "forearm." + side, "upperarm." + side)
    for prefix, bone in (("g_hand", "hand."), ("g_digit", "fingers."), ("g_tip", "tips."), ("g_claw", "tips."),
                         ("g_thumb", "thumb.")):
        if part.startswith(prefix):
            return [(bone + side, 1.0)]
    if part in ("g_spine", "g_ribs", "g_rags") or part == "g_flesh" and z < 1.95:
        if z < 1.4:
            return ramp(z, 1.27, 0.13, "pelvis", "spine")
        return ramp(z, 1.55, 0.15, "spine", "chest")
    if part == "g_neck":
        return ramp(z, 2.05, 0.1, "chest", "head")
    if part == "g_spikes":
        return ramp(z, 1.55, 0.15, "spine", "chest")
    if part == "g_clavicle":
        return [("chest", 1.0)]
    if part in ("g_jaw", "g_jawteeth"):
        return [("jaw", 1.0)]
    if part in ("g_skull", "g_socket", "g_teeth", "g_eyeL", "g_eyeR", "g_flesh"):
        return [("head", 1.0)]
    return [("pelvis", 1.0)]


# --------------------------------------------------------------- skeleton ----

SEG = 20                                    # sides of a tube; angle 0 is +x, 90 degrees the front
SHOULDER, HIP = 0.27, 0.12                  # half distance between the joints
WRIST = 0.25
SLIM = 0.75                                 # width of the trunk against the old mesh's
# parts of the old mesh that are made again (ribs, spine, arms and hands stay; gen_grasp_hand.py uses the arms)
BARE = ("g_leg", "g_boot", "g_pauldron", "g_head", "g_jaw", "g_teeth", "g_eye", "g_torso", "g_belt")
BONY = ("g_skull", "g_socket", "g_neck", "g_clavicle", "g_humerus", "g_ulna", "g_pelvis", "g_foot",
        "g_flesh", "g_strip", "g_sinew", "g_rags",
        "g_claw", "g_talon", "g_spikes", "g_horns", "g_hand", "g_digit", "g_tip", "g_thumb")


def add(name, verts, faces, smooth=True):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(v) for v in verts], [], faces)
    me.update()
    for p in me.polygons:
        p.use_smooth = smooth
    if smooth:
        me.set_sharp_from_angle(angle=math.radians(32))
    bpy.context.scene.collection.objects.link(bpy.data.objects.new(name, me))


class Shape:
    """vertices and faces of one part, built from several pieces"""

    def __init__(self):
        self.verts, self.faces = [], []

    def add(self, verts, faces):
        n = len(self.verts)
        self.verts += [tuple(v) for v in verts]
        self.faces += [tuple(n + i for i in f) for f in faces]
        return self

    def loft(self, rings, skip=lambda r, i: False, seg=SEG):
        """rings of (cx, cy, z, rx, ry), bottom to top"""
        verts = [(cx + rx * math.cos(a), cy + ry * math.sin(a), z)
                 for cx, cy, z, rx, ry in rings for a in (i * 2 * math.pi / seg for i in range(seg))]
        faces = [(r * seg + i, r * seg + (i + 1) % seg, (r + 1) * seg + (i + 1) % seg, (r + 1) * seg + i)
                 for r in range(len(rings) - 1) for i in range(seg) if not skip(r, i)]
        return self.add(verts, faces)

    def rod(self, a, b, r0, r1=None, seg=6):
        a, b = Vector(a), Vector(b)
        u = (b - a).orthogonal().normalized()
        v = (b - a).normalized().cross(u)
        verts = [c + (u * math.cos(t) + v * math.sin(t)) * r
                 for c, r in ((a, r0), (b, r0 if r1 is None else r1)) for t in (i * 2 * math.pi / seg for i in range(seg))]
        return self.add(verts, [(i, (i + 1) % seg, seg + (i + 1) % seg, seg + i) for i in range(seg)])

    def path(self, points, radii):
        for (a, b), (r0, r1) in zip(zip(points, points[1:]), zip(radii, radii[1:])):
            self.rod(a, b, r0, r1)
        return self

    def ball(self, c, r, sz=1.0):
        return self.loft([(c[0], c[1], c[2] + r * sz * math.sin(a), r * math.cos(a), r * math.cos(a))
                          for a in (math.radians(d) for d in (-88, -45, 0, 45, 88))], seg=8)

    def bone(self, a, b, shaft, knob):
        """long bone: thin shaft, swollen ends"""
        a, b = Vector(a), Vector(b)
        d = b - a
        self.path([a, a + d * .12, a + d * .5, a + d * .88, b], [knob * .8, shaft, shaft * .9, shaft, knob * .8])
        return self.ball(a, knob).ball(b, knob)

    def ribbon(self, top, length, width, rnd, out=(0, 0, 0)):
        """a torn strip hanging from top, narrowing to its end"""
        x, y, z = top
        verts = []
        for i in range(4):
            k = i / 3
            w = width * (1 - .75 * k) * rnd.uniform(.7, 1.2)
            sx = x + out[0] * k + rnd.uniform(-.012, .012)
            sy = y + out[1] * k + rnd.uniform(-.012, .012)
            verts += [(sx - w, sy, z - length * k), (sx + w, sy, z - length * k + rnd.uniform(-.03, .03))]
        return self.add(verts, [(2 * i, 2 * i + 1, 2 * i + 3, 2 * i + 2) for i in range(3)])

    def make(self, name, smooth=True):
        add(name, self.verts, self.faces, smooth)


def center(name, z, x, y):
    """middle of a part around height z (x, y if it has nothing there)"""
    obj = bpy.data.objects.get(name)
    near = [v.co for v in obj.data.vertices if abs(v.co.z - z) < 0.06] if obj else []
    if not near:
        return x, y
    return (min(v.x for v in near) + max(v.x for v in near)) / 2, (min(v.y for v in near) + max(v.y for v in near)) / 2


def on_skull(a, z):
    """point of the cranium at angle a (90 degrees: the face) and height z, a hair outside it"""
    k = max(0.0, 1 - ((z - 2.37) / .19) ** 2) ** .5
    return (.196 * k * math.cos(a), -.008 + .212 * k * math.sin(a), z)


def eye_ring(side, a, grow=1.0):
    """outline of the slanted eye socket: the inner corner hangs low"""
    return side * (.077 + .060 * grow * math.cos(a)), 2.298 + (.036 * math.sin(a) + .026 * math.cos(a)) * grow


def skull():
    s = Shape().loft([(0, y, z, rx, ry) for z, rx, ry, y in
                      ((2.19, .095, .11, .01), (2.24, .148, .17, 0), (2.32, .180, .198, -.005),
                       (2.42, .178, .195, -.012), (2.50, .13, .145, -.012), (2.55, .005, .005, -.012))])
    s.loft([(0, .11, 2.135, .078, .072), (0, .115, 2.19, .086, .078), (0, .09, 2.25, .12, .09)], seg=10)  # upper jaw
    for x in (-1, 1):
        ring = [eye_ring(x, i * 2 * math.pi / 10) for i in range(11)]
        s.path([(px, .19, pz) for px, pz in ring], [.014] * 11)
        s.path([(x * .165, .13, 2.385), (x * .085, .212, 2.352), (x * .012, .215, 2.292)], [.014, .033, .022])  # scowl
        s.path([(x * .12, .16, 2.265), (x * .178, .09, 2.215), (x * .165, .0, 2.24)], [.02, .034, .016])  # cheekbone
    s.make("g_skull")

    k = Shape()                             # dark hollows and cracks
    for x in (-1, 1):
        ring = [eye_ring(x, i * 2 * math.pi / 10) for i in range(10)]
        k.add([(px, .188, pz) for px, pz in ring], [tuple(range(10))])
    k.add([(0, .216, 2.258), (-.03, .202, 2.188), (0, .2, 2.208), (.03, .202, 2.188)], [(0, 1, 2), (0, 2, 3)])
    k.add([(-.07, .10, 2.02), (.07, .10, 2.02), (.07, .10, 2.14), (-.07, .10, 2.14)], [(0, 1, 2, 3)])
    for crack in (((86, 2.53), (80, 2.48), (88, 2.45), (78, 2.41), (82, 2.385)), ((88, 2.45), (100, 2.43), (104, 2.40)),
                  ((40, 2.47), (30, 2.42), (38, 2.38), (24, 2.33))):
        k.path([on_skull(math.radians(a), z) for a, z in crack], [.006] * len(crack))
    k.make("g_socket", smooth=False)

    for side, x in (("L", -1), ("R", 1)):   # slit embers under the brow
        e = Shape().ball((x * .068, .197, 2.29), .024, .7)
        e.make("g_eye" + side)

    j = Shape()
    j.path([(-.14, .0, 2.21), (-.125, .03, 2.07), (-.078, .125, 2.018), (0, .18, 2.0),
            (.078, .125, 2.018), (.125, .03, 2.07), (.14, .0, 2.21)], [.022, .032, .026, .033, .026, .032, .022])
    for x in (-1, 1):
        j.rod((x * .12, .04, 2.065), (x * .185, .02, 2.01), .024, .002)     # jaw angle spurs
    j.rod((0, .175, 2.0), (0, .22, 1.945), .024, .002)                      # pointed chin
    j.make("g_jaw")

    up, low = Shape(), Shape()
    for i in range(10):
        a = math.radians(35 + 110 * i / 9)
        x, y = .084 * math.cos(a), .108 + .082 * math.sin(a)
        fang = i in (2, 7)
        ln = .095 if fang else .034 + .012 * (i % 2)
        up.rod((x, y, 2.148), (x, y + (.014 if fang else .003), 2.148 - ln), .015 if fang else .009, .001, seg=4)
        tusk = i in (3, 6)
        ln = .065 if tusk else .03 + .01 * ((i + 1) % 2)
        low.rod((x * .93, y - .006, 2.025), (x * .93, y + (.01 if tusk else 0), 2.025 + ln),
                .012 if tusk else .008, .001, seg=4)
    up.make("g_teeth", smooth=False)
    low.make("g_jawteeth", smooth=False)


def gaunt():
    """the head to a man's size, long and hollow, the jaw hanging open"""
    for o in bpy.data.objects:
        if o.name in ("g_skull", "g_socket", "g_eyeL", "g_eyeR", "g_jaw", "g_teeth", "g_jawteeth", "g_flesh"):
            for v in o.data.vertices:
                if v.co.z > 1.93:
                    v.co = (v.co.x * .70, v.co.y * .84, 2.13 + (v.co.z - 2.13) * .88)
                    if o.name in ("g_jaw", "g_jawteeth"):
                        v.co.z -= .055 * min(1, max(0, (v.co.y + .02) / .12))


def weapons():
    """claws, talons and bone spurs"""
    sp = Shape()
    for x in (-1, 1):
        sx = x * SHOULDER
        for base, tip, r in (((sx, 0, 1.87), (sx + x * .16, -.02, 2.03), .036),
                             ((sx - x * .07, -.01, 1.88), (sx - x * .03, -.06, 2.02), .026),
                             ((sx, -.03, 1.85), (sx + x * .13, -.14, 1.90), .027)):
            sp.rod(base, tip, r, .001)
    for i in range(6):                      # the spine breaks out of the back
        z = 1.34 + .11 * i
        sp.path([(0, -.06, z), (0, -.17, z + .035), (0, -.21 - .006 * i, z + .10)], [.026, .014, .001])
    sp.make("g_spikes", smooth=False)

    for side, x in (("L", -1), ("R", 1)):
        sx, hx = x * SHOULDER, x * HIP
        e = Shape().rod((sx, -.05, 1.43), (sx + x * .03, -.23, 1.50), .03, .001)        # elbow
        e.make("g_sinew_spur" + side, smooth=False)
        Shape().rod((hx, .07, .565), (hx + x * .02, .20, .62), .03, .001).make("g_strip_spur" + side, smooth=False)

        f = Shape()
        for i in range(5):
            tx = hx + (i - 2) * .034
            f.path([(tx, .205, .016), (tx, .26, .035), (tx, .30, .004)], [.012, .007, .001])
        f.make("g_talon" + side, smooth=False)


def bones():
    n = Shape()
    for i in range(6):
        z = 1.90 + .058 * i
        n.loft([(0, -.03, z, .042, .042), (0, -.03, z + .035, .038, .038)], seg=8)
        n.rod((0, -.03, z + .018), (0, -.11, z), .018, .004)
    n.make("g_neck")
    c = Shape()
    for x in (-1, 1):
        c.path([(0, .09, 1.82), (x * .11, .09, 1.86), (x * .21, .03, 1.87), (x * SHOULDER, 0, 1.85)],
               [.017, .013, .015, .021])
    c.make("g_clavicle")
    p = Shape().loft([(0, -.01, .97, .085, .06), (0, -.01, 1.02, .13, .08), (0, -.02, 1.12, .215, .12),
                      (0, -.02, 1.17, .20, .11)], lambda r, i: 3 <= i <= 6, seg=20)
    p.path([(0, -.08, 1.20), (0, -.10, 1.02)], [.05, .025])
    for x in (-1, 1):
        p.ball((x * HIP, 0, 1.01), .05)
    p.make("g_pelvis")

    for side, x in (("L", -1), ("R", 1)):
        me = bpy.data.objects["g_arm" + side].data          # narrower shoulders than the old mesh's
        shift = SHOULDER * x - (min(v.co.x for v in me.vertices) + max(v.co.x for v in me.vertices)) / 2
        me.transform(Matrix.Translation((shift, 0, 0)))
        sx = SHOULDER * x
        Shape().bone((sx, 0, 1.84), (sx, -.02, 1.45), .018, .034).make("g_humerus" + side)
        wx, wy = WRIST * x, 0
        u = Shape()
        for d in (-.022, .022):
            u.bone((sx + d, -.02, 1.40), (wx + d, wy, 1.09), .010, .019)
        u.make("g_ulna" + side)

        hx = HIP * x
        g = Shape().bone((hx + x * .025, 0, 1.0), (hx, .0, .58), .022, .042)     # thigh bone
        g.ball((hx, .045, .565), .024)                                            # knee cap
        g.bone((hx, 0, .54), (hx, 0, .15), .017, .033)
        g.rod((hx + x * .04, -.015, .53), (hx + x * .028, -.01, .15), .008)
        g.make("g_leg" + side)
        f = Shape().ball((hx, 0, .11), .035).ball((hx, -.05, .045), .032)
        for i in range(5):
            tx = hx + (i - 2) * .028
            f.path([(hx + (i - 2) * .01, .01, .09), (tx, .11, .03), (tx + (i - 2) * .006, .215, .014)],
                   [.013, .009, .005])
        f.make("g_foot" + side)


def rot(rnd):
    """what is left of the flesh and of the clothes"""
    m = Shape()                             # skin still stuck to one side of the skull
    patch = [(math.radians(a), z) for a, z in ((100, 2.50), (135, 2.53), (185, 2.47), (215, 2.36), (190, 2.27),
                                               (165, 2.34), (140, 2.31), (125, 2.42))]

    m.add([on_skull(a, z) for a, z in patch] + [on_skull(math.radians(158), 2.42)],
          [(i, (i + 1) % len(patch), len(patch)) for i in range(len(patch))])
    for x, y, z, ln in ((-.19, -.03, 2.33, .16), (.06, .13, 1.52, .3), (-.14, .14, 1.62, .2), (-.02, .10, 1.36, .24)):
        m.ribbon((x, y, z), ln, .028, rnd)
    m.make("g_flesh", smooth=False)
    for side, x in (("L", -1), ("R", 1)):
        t = Shape()
        for z in (.88, .72):
            t.ribbon((x * HIP + x * .01, .05, z + (.05 if x > 0 else 0)), .17, .032, rnd)
        t.make("g_strip" + side, smooth=False)
        Shape().ribbon((x * SHOULDER, .03, 1.34), .2, .022, rnd) \
            .ribbon((x * SHOULDER, -.04, 1.72), .15, .03, rnd).make("g_sinew" + side, smooth=False)

    r = Shape()
    for i in range(16):                     # tatters round the hips
        a = 2 * math.pi * i / 16
        r.ribbon((.215 * math.cos(a), -.02 + .14 * math.sin(a), 1.16), rnd.uniform(.18, .5), .045, rnd,
                 (.06 * math.cos(a), .05 * math.sin(a), 0))
    r.loft([(0, -.02, 1.08, .222, .142), (0, -.02, 1.19, .21, .128)])       # rotten belt
    for i in range(9):                      # what remains of a cloak, on the back
        x = -.28 + .07 * i
        r.ribbon((x, -.21, 1.86 - .03 * abs(i - 4)), rnd.uniform(.35, .85), .046, rnd, (x * .25, -.08, 0))
    r.make("g_rags", smooth=False)


def slim():
    """narrows the trunk and shrinks the skull; safe to run again on its own output"""
    ribs = bpy.data.objects["g_ribs"].data
    k = 0.28 * SLIM / max(abs(v.co.x) for v in ribs.vertices)
    for name in ("g_ribs", "g_spine"):
        bpy.data.objects[name].data.transform(Matrix.Diagonal((k, k, 1, 1)))
    for name in ("g_pelvis", "g_rags", "g_flesh", "g_spikes"):     # made anew at every rebuild
        me = bpy.data.objects[name].data
        for v in me.vertices:
            if v.co.z < 1.95:
                v.co.x *= SLIM
                v.co.y *= SLIM
    neck = Matrix.Translation((0, 0, 2.05))
    for name in ("g_skull", "g_socket", "g_eyeL", "g_eyeR", "g_jaw", "g_teeth", "g_jawteeth"):
        bpy.data.objects[name].data.transform(neck @ Matrix.Diagonal((.88, .9, .94, 1)) @ neck.inverted())
    for v in bpy.data.objects["g_flesh"].data.vertices:           # the skin on the skull shrinks with it
        if v.co.z >= 1.95:
            v.co = neck @ Matrix.Diagonal((.88, .9, .94, 1)) @ neck.inverted() @ v.co


def hands():
    """jointed hands: palm, two phalanges per finger and a thumb, each on its own bone"""
    for side, x in (("L", -1), ("R", 1)):
        wx = WRIST * x
        palm, low, tip, claw, thumb = Shape(), Shape(), Shape(), Shape(), Shape()
        palm.ball((wx, 0, 1.085), .024)
        for i in range(4):
            fx = wx + (i - 1.5) * .021
            palm.rod((wx + (i - 1.5) * .009, 0, 1.085), (fx, 0, .99), .0075, .008)
            low.ball((fx, 0, .99), .0105).rod((fx, 0, .99), (fx + (i - 1.5) * .003, 0, .91), .0075, .0065)
            fx += (i - 1.5) * .003
            tip.ball((fx, 0, .91), .009).rod((fx, 0, .91), (fx + (i - 1.5) * .002, 0, .852), .0065, .005)
            claw.path([(fx, 0, .862), (fx, -.008, .825), (fx, -.035, .795)], [.008, .005, .001])
        thumb.ball((wx - x * .03, 0, 1.06), .012) \
            .path([(wx - x * .03, 0, 1.06), (wx - x * .068, -.005, .995), (wx - x * .078, -.012, .94)],
                  [.0095, .0085, .006]) \
            .path([(wx - x * .078, -.012, .945), (wx - x * .08, -.025, .91), (wx - x * .078, -.045, .895)],
                  [.007, .0045, .001])
        for name, shape in (("g_hand", palm), ("g_digit", low), ("g_tip", tip), ("g_claw", claw), ("g_thumb", thumb)):
            old = bpy.data.objects.get(name + side)
            if old:
                bpy.data.objects.remove(old)
            shape.make(name + side, smooth=name != "g_claw")


def dress():
    """a rotting skeleton: skull, bare bones, shreds of flesh and rags"""
    rnd = random.Random(7)                  # same tears at every rebuild
    for o in list(bpy.context.scene.objects):
        if o.name.startswith(BONY + BARE):
            bpy.data.objects.remove(o)
    skull()
    bones()
    hands()
    weapons()
    rot(rnd)
    slim()
    gaunt()


# ------------------------------------------------------------- animations ----
# A pose is {bone: (pitch, yaw, roll)} in radians around the armature axes.
# pitch > 0 swings a hanging limb forward; < 0 bows the head and the back.

def arms(l, r, el=0.15, er=0.15, rl=0.0, rr=0.0):
    return {"upperarm.L": (l, 0, rl), "upperarm.R": (r, 0, rr),
            "forearm.L": (el, 0, 0), "forearm.R": (er, 0, 0)}


def idle_pose(t):                                   # t: 0..1, loops
    a, b = math.sin(t * 2 * math.pi), math.sin(t * 4 * math.pi)
    p = arms(1.15 + 0.07 * a, 1.0 + 0.07 * b, 0.2, 0.3, -0.06 * a, 0.05 * b)
    p.update({"spine": (-0.06 - 0.02 * a, 0, 0), "chest": (-0.08 - 0.03 * a, 0.04 * a, 0),
              "head": (-0.08 + 0.05 * b, 0.12 * a, 0.12 + 0.05 * a), "jaw": (-0.12 - 0.08 * a, 0, 0)})
    return p


def walk_pose(t):
    c, s = math.cos(t * 2 * math.pi), math.sin(t * 2 * math.pi)
    p = arms(1.2 - 0.22 * c, 1.0 + 0.22 * c, 0.25 + 0.15 * s, 0.35 - 0.15 * s, -0.08 * s, -0.08 * s)
    p.update({"spine": (-0.14, 0.09 * c, 0.05 * s), "chest": (-0.12 - 0.05 * math.cos(t * 4 * math.pi), 0.14 * c, 0.06 * s),
              "head": (0.05, -0.18 * c, 0.14 - 0.08 * s), "jaw": (-0.15 - 0.12 * abs(s), 0, 0)})
    for side, sw in (("L", c), ("R", -c)):          # preview only, see the top
        p["thigh." + side] = (0.5 * sw, 0, 0)
        p["shin." + side] = (-0.45 * max(0.0, -sw) - 0.1, 0, 0)
    return p


def keyed(table, frames):
    for f, pose in table:
        frames[f] = pose


def attack_keys():                                  # 0..18 wind-up, 18..22 throw, then recover
    k = {0: idle_pose(0)}
    up = arms(1.3, 2.7, 0.3, 1.2, 0.0, -0.25)
    up.update({"spine": (0.08, -0.2, 0), "chest": (0.12, -0.45, 0), "head": (0.05, 0.3, 0.1), "jaw": (-0.45, 0, 0)})
    top = dict(up, **{"upperarm.R": (3.0, 0, -0.3), "forearm.R": (1.4, 0, 0), "chest": (0.18, -0.55, 0)})
    throw = arms(0.6, 0.9, 0.3, 0.05, 0.2, 0.0)
    throw.update({"spine": (-0.22, 0.15, 0), "chest": (-0.3, 0.4, 0), "head": (0.1, -0.2, 0), "jaw": (-0.55, 0, 0)})
    keyed([(10, up), (18, top), (22, throw), (30, idle_pose(0))], k)
    return k


def pain_keys():                                    # frame 0 is the recoil peak
    hit = arms(0.55, 0.45, 0.7, 0.8, -0.35, 0.35)
    hit.update({"spine": (0.18, 0.1, 0), "chest": (0.25, 0.2, -0.1), "head": (0.45, -0.25, -0.2), "jaw": (-0.5, 0, 0)})
    half = arms(0.9, 0.75, 0.45, 0.5, -0.18, 0.18)
    half.update({"spine": (0.04, 0.05, 0), "chest": (0.06, 0.1, -0.05), "head": (0.15, -0.1, -0.05), "jaw": (-0.3, 0, 0)})
    return {0: hit, 5: half, 11: idle_pose(0)}


def death_keys():
    give = arms(0.7, 0.5, 0.5, 0.6, -0.2, 0.2)
    give.update({"spine": (-0.25, 0, 0), "chest": (-0.3, 0.15, 0.1), "head": (-0.45, 0.2, 0.3), "jaw": (-0.5, 0, 0),
                 "thigh.L": (1.0, 0, 0), "thigh.R": (0.9, 0, 0), "shin.L": (-2.0, 0, 0), "shin.R": (-1.8, 0, 0)})
    flat = arms(0.25, 0.2, 0.2, 0.25, -0.25, 0.25)
    flat.update({"spine": (0.02, 0, 0), "chest": (0.05, 0.1, 0.08), "head": (0.2, 0.3, 0.55), "jaw": (-0.6, 0, 0)})
    return {0: idle_pose(0), 11: give, 36: flat}


def menace(pose, k=1.0):
    bend = {"spine": (-0.14, 0, 0), "chest": (-0.12, 0, 0), "head": (0.24, 0, 0), "jaw": (-0.18, 0, 0),
            "upperarm.L": (0.1, 0.34, 0), "upperarm.R": (0.1, -0.34, 0),
            "forearm.L": (0.25, -0.2, 0), "forearm.R": (0.25, 0.2, 0)}
    out = dict(pose)
    for bone, extra in bend.items():
        out[bone] = tuple(v + k * e for v, e in zip(pose.get(bone, (0, 0, 0)), extra))
    return out


def articulate(name, t, pose):
    """pelvis, wrists, fingers and thumbs of the pose at t (0..1 of the clip); a negative pitch closes"""
    a, b = math.sin(t * 2 * math.pi), math.cos(t * 2 * math.pi)

    def key(times, values):                 # piecewise linear
        for (t0, v0), (t1, v1) in zip(zip(times, values), zip(times[1:], values[1:])):
            if t0 <= t <= t1:
                return v0 + (v1 - v0) * (t - t0) / (t1 - t0)
        return values[-1]

    pelvis, wrist, curl, tip = (0, 0, 0), {"L": (0, 0, 0), "R": (0, 0, 0)}, {}, {}
    for side, s in (("L", 1), ("R", -1)):
        if name == "idle":
            c = -0.35 + 0.35 * math.sin(t * 4 * math.pi + s)
            curl[side], tip[side] = c, c - 0.25
            wrist[side] = (0.15 * a * s, 0.2 * math.sin(t * 4 * math.pi), 0)
        elif name == "walk":
            c = -0.5 - 0.35 * math.sin(t * 2 * math.pi + s * 1.6)
            curl[side], tip[side] = c, c - 0.2
            wrist[side] = (-0.2 * b * s, 0.25 * a, 0)
        elif name == "attack":
            open_close = key((0, .3, .6, .73, 1), (-0.4, -1.25, -1.25, 0.2, -0.4))
            throwing = side == "R"
            curl[side] = open_close if throwing else key((0, .6, 1), (-0.4, -0.9, -0.4))
            tip[side] = curl[side] - 0.1
            wrist[side] = (key((0, .6, .73, 1), (0, 0.7, -0.6, 0)), 0, 0) if throwing else (0, 0, 0)
        elif name == "pain":
            curl[side] = tip[side] = key((0, .5, 1), (-1.2, -0.8, -0.4))
            wrist[side] = (key((0, 1), (-0.5, 0)), 0, 0)
        else:
            curl[side] = key((0, .3, 1), (-0.4, -1.0, -0.6))
            tip[side] = curl[side] - 0.2
            wrist[side] = (key((0, 1), (0, -0.4)), 0, 0)
    if name == "idle":
        pelvis = (0, 0.07 * a, 0.035 * b)
    elif name == "walk":
        pelvis = (0, -0.16 * b, -0.08 * a)
    elif name == "attack":
        pelvis = (0, key((0, .33, .6, .73, 1), (0, -0.18, -0.25, 0.2, 0)), 0)
    elif name == "pain":
        pelvis = (0, key((0, 1), (0.15, 0)), key((0, 1), (-0.1, 0)))
    out = dict(pose)
    out["pelvis"] = pelvis
    if "spine" in out:                      # the chest stays towards the target while the hips turn
        p, y, r = out["spine"]
        out["spine"] = (p, y - pelvis[1] * 0.6, r - pelvis[2] * 0.6)
    for side, s in (("L", 1), ("R", -1)):
        out["hand." + side] = wrist[side]
        out["fingers." + side] = (curl[side], 0, 0)
        out["tips." + side] = (tip[side], 0, 0)
        out["thumb." + side] = (curl[side] * 0.6, 0, curl[side] * 0.35 * s)
    return out


def clips():
    idle = {f: idle_pose(f / 90) for f in range(0, 91, 9)}
    walk = {f: walk_pose(f / 48) for f in range(0, 49, 4)}
    out = {"idle": idle, "walk": walk, "attack": attack_keys(), "pain": pain_keys(), "death": death_keys()}
    for name, frames in out.items():
        last = max(frames)
        out[name] = {f: articulate(name, f / last, p) for f, p in frames.items()}
    for name, k in (("idle", 1.0), ("walk", 1.0), ("attack", 0.6), ("pain", 0.4)):
        out[name] = {f: menace(p, k) for f, p in out[name].items()}
    return out


# ------------------------------------------------------------------ build ----

def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = FPS
    obj = os.path.normpath(os.path.join(DIR, NAME + ".obj"))
    bpy.ops.wm.obj_import(filepath=obj, use_split_groups=True)
    for o in [o for o in bpy.context.scene.objects if '.' in o.name]:      # a group named twice is one mesh
        bpy.ops.object.select_all(action='DESELECT')
        bpy.context.view_layer.objects.active = bpy.data.objects[o.name.split('.')[0]]
        bpy.context.view_layer.objects.active.select_set(True)
        o.select_set(True)
        bpy.ops.object.join()
    for o in bpy.context.scene.objects:     # world coordinates, to fit the gear on them
        o.data.transform(o.matrix_world)
        o.matrix_world = Matrix()
    dress()
    if REWRITE:
        bpy.ops.wm.obj_export(filepath=obj, export_materials=False, export_triangulated_mesh=True)
    parts = [o for o in bpy.context.scene.objects if o.type == 'MESH']

    arm = bpy.data.objects.new(NAME, bpy.data.armatures.new(NAME))
    bpy.context.scene.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    for name, parent, head, tail in BONES:
        b = arm.data.edit_bones.new(name)
        b.head, b.tail = head, tail
        if parent:
            b.parent = arm.data.edit_bones[parent]
    bpy.ops.object.mode_set(mode='OBJECT')

    for o in parts:
        groups = {}
        for v in o.data.vertices:
            for bone, w in weights(o.name, v.co):
                if w > 0:
                    if bone not in groups:
                        groups[bone] = o.vertex_groups.new(name=bone)
                    groups[bone].add([v.index], w, 'REPLACE')
        o.parent = arm
        o.modifiers.new("rig", 'ARMATURE').object = arm

    arm.animation_data_create()
    for name, keys in clips().items():
        act = bpy.data.actions.new(name)
        act.use_fake_user = True
        arm.animation_data.action = act
        for f, pose in sorted(keys.items()):
            for pb in arm.pose.bones:
                pitch, yaw, roll, *move = pose.get(pb.name, (0, 0, 0))     # move: offset on the armature axes
                rest = pb.bone.matrix_local.to_quaternion()
                world = (Quaternion((0, 0, 1), yaw) @ Quaternion((0, 1, 0), roll) @ Quaternion((1, 0, 0), pitch))
                pb.rotation_mode = 'QUATERNION'
                pb.rotation_quaternion = rest.inverted() @ world @ rest
                pb.keyframe_insert('rotation_quaternion', frame=f)
                if move:
                    pb.location = rest.inverted() @ Vector(move)
                    pb.keyframe_insert('location', frame=f)
    arm.animation_data.action = bpy.data.actions.get("walk") or bpy.data.actions[CLIPS[0]]
    bpy.context.scene.frame_start = 0
    bpy.context.scene.frame_end = int(arm.animation_data.action.frame_range[1])     # play loops one cycle
    bpy.ops.wm.save_as_mainfile(filepath=blend())
    print("  wrote", blend())


# ----------------------------------------------------------------- export ----

def game(v):
    """Blender (front +Y, up +Z) to game (front +Z, up +Y)"""
    return (-v[0], v[2], v[1])


def export(path):
    arm = next(o for o in bpy.context.scene.objects if o.type == 'ARMATURE')
    parts = sorted((o for o in bpy.context.scene.objects           # the bare arm bones stay inside the flesh
                    if o.type == 'MESH' and o.name not in SKIP), key=lambda o: o.name)
    order = []                                      # parents before children
    todo = list(arm.data.bones)
    while todo:
        b = todo.pop(0)
        if b.parent and b.parent.name not in order:
            todo.append(b)
        else:
            order.append(b.name)
    index = {n: i for i, n in enumerate(order)}
    parent = [index[arm.data.bones[n].parent.name] if arm.data.bones[n].parent else -1 for n in order]
    head = [arm.data.bones[n].head_local.copy() for n in order]

    text = bytearray(b"\0")

    def name(s):
        at = len(text)
        text.extend(s.encode() + b"\0")
        return at

    # mesh, in the rest pose
    pos, nrm, uv, bi, bw, tris, meshes = [], [], [], [], [], [], []
    textured = any(o.data.uv_layers for o in parts)            # the hero only
    for o in parts:
        me = o.data
        me.calc_loop_triangles()
        normals = me.corner_normals
        layer = me.uv_layers.active.data if me.uv_layers else None
        first_v, first_t, seen = len(pos), len(tris), {}
        vw = []
        for v in me.vertices:
            w = sorted(((g.weight, index[o.vertex_groups[g.group].name]) for g in v.groups
                        if o.vertex_groups[g.group].name in index and g.weight > 0), reverse=True)[:4]
            total = sum(x for x, _ in w)
            if total <= 0:
                sys.exit("%s: vertex %d has no bone weight" % (o.name, v.index))
            q = [int(round(x / total * 255)) for x, _ in w]
            q[0] += 255 - sum(q)
            vw.append(([j for _, j in w] + [0] * (4 - len(w)), q + [0] * (4 - len(w))))
        for t in me.loop_triangles:
            tri = []
            for vi, li in zip(t.vertices, t.loops):
                n = normals[li].vector
                st = tuple(layer[li].uv) if layer else (0.0, 0.0)
                key = (vi, round(n.x, 3), round(n.y, 3), round(n.z, 3), round(st[0], 5), round(st[1], 5))
                if key not in seen:
                    seen[key] = len(pos)
                    pos.append(game(me.vertices[vi].co))
                    nrm.append(game(n))
                    uv.append((st[0], 1 - st[1]))           # the first row of the image is the top
                    bi.append(vw[vi][0])
                    bw.append(vw[vi][1])
                tri.append(seen[key])
            tris.append(tri)
        meshes.append((name(o.name), name("flesh"), first_v, len(pos) - first_v, first_t, len(tris) - first_t))

    # joints: bind pose with no rotation, so every rotation is around the model axes
    joints = []
    for i, n in enumerate(order):
        h = game(head[i])
        p = game(head[parent[i]]) if parent[i] >= 0 else (0, 0, 0)
        joints.append(struct.pack("<Ii10f", name(n), parent[i], *[a - b for a, b in zip(h, p)], 0, 0, 0, 1, 1, 1, 1))

    frames, anims = [], []
    for clip in CLIPS:
        if clip not in bpy.data.actions:
            print("  no action", clip)
            continue
        act = bpy.data.actions[clip]
        arm.animation_data.action = act
        first = len(frames)
        a, b = (int(round(x)) for x in act.frame_range)
        for f in range(a, b + 1):
            bpy.context.scene.frame_set(f)
            delta = [arm.pose.bones[n].matrix @ arm.data.bones[n].matrix_local.inverted() for n in order]
            frame = []
            for i in range(len(order)):
                p = parent[i]
                at = delta[i] @ head[i]
                q = delta[i].to_quaternion()
                if p >= 0:
                    at = delta[p].inverted() @ at - head[p]
                    q = delta[p].to_quaternion().inverted() @ q
                v = Vector((q.x, q.y, q.z))
                frame.append([*game(at), *game(v), q.w, 1, 1, 1])
            frames.append(frame)
        anims.append(struct.pack("<IIIfI", name(clip), first, len(frames) - first, FPS, 0))

    # poses: each channel is quantized to 16 bits over its range
    poses, used = [], []
    for i in range(len(order)):
        lo = [min(f[i][c] for f in frames) for c in range(10)]
        hi = [max(f[i][c] for f in frames) for c in range(10)]
        mask, scale = 0, [0.0] * 10
        for c in range(10):
            if hi[c] - lo[c] > 1e-6:
                mask |= 1 << c
                scale[c] = (hi[c] - lo[c]) / 65535
                used.append((i, c, lo[c], scale[c]))
        poses.append(struct.pack("<iI20f", parent[i], mask, *lo, *scale))
    channels = b"".join(struct.pack("<H", min(65535, max(0, int(round((f[i][c] - lo) / s)))))
                        for f in frames for i, c, lo, s in used)

    while len(text) % 4:
        text.append(0)
    nv = len(pos)
    arrays = [(0, 7, 3, b"".join(struct.pack("<3f", *v) for v in pos)),
              (2, 7, 3, b"".join(struct.pack("<3f", *v) for v in nrm)),
              (4, 1, 4, b"".join(struct.pack("<4B", *v) for v in bi)),
              (5, 1, 4, b"".join(struct.pack("<4B", *v) for v in bw))]
    if textured:
        arrays.append((1, 7, 2, b"".join(struct.pack("<2f", *v) for v in uv)))
    at = 16 + 27 * 4
    body = bytearray()

    def put(blob):
        where = at + len(body)
        body.extend(blob)
        while len(body) % 4:
            body.append(0)
        return where

    o_text = put(text)
    o_mesh = put(b"".join(struct.pack("<6I", *m) for m in meshes))
    where = [put(a[3]) for a in arrays]
    o_va = put(b"".join(struct.pack("<5I", t, 0, f, s, w) for (t, f, s, _), w in zip(arrays, where)))
    o_tri = put(b"".join(struct.pack("<3I", *t) for t in tris))
    o_joint = put(b"".join(joints))
    o_pose = put(b"".join(poses))
    o_anim = put(b"".join(anims))
    o_frame = put(channels)
    header = struct.pack("<27I", 2, at + len(body), 0, len(text), o_text, len(meshes), o_mesh,
                         len(arrays), nv, o_va, len(tris), o_tri, 0, len(joints), o_joint,
                         len(poses), o_pose, len(anims), o_anim, len(frames), len(used), o_frame,
                         0, 0, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"INTERQUAKEMODEL\0" + header + body)
    print("  wrote %s: %d vertices, %d triangles, %d joints, %d frames" %
          (os.path.normpath(path), nv, len(tris), len(joints), len(frames)))


def blend():
    return os.path.normpath(os.path.join(DIR, NAME + ".blend"))


def run():
    if "--rebuild" in sys.argv or not os.path.exists(blend()):
        build()
    else:
        bpy.ops.wm.open_mainfile(filepath=blend())
    export(os.path.join(DIR, NAME + ".iqm"))


if __name__ == "__main__":
    run()
