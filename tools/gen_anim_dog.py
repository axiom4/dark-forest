"""Builds the zombie dog, rigs it and exports assets/models/monsters/dog_zombie.iqm.

Usage (from the project folder):
  /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/gen_anim_dog.py

Exporter and helpers of gen_anim_grunt.py and gen_anim_knight.py. The game
plays the actions of the blend (idle, walk, attack, pain, crouch, leap; 30 fps;
maul and maulhit, on top of you, come from gen_dog_fight.py): edit them there. On top of them it only plants the paws on the terrain
(not in the leap and in the mauling), turns the head towards you and lets the
corpse fall by physics, so there is no death action. The bone "grip" is where
your arm is while the dog pins you.
If dog_zombie.blend exists it is only exported; add "-- --rebuild" to make mesh
and blend again, then run gen_dog_fight.py and this once more (also writes dog_zombie.obj, which the game still reads for the
legs and the head, and draws without dog_zombie.iqm).
"""
import math
import os
import random
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy
from mathutils import Vector, noise

import gen_anim_grunt as base
from gen_anim_grunt import FPS
from gen_anim_knight import Flesh

# joints of each leg: hip, knee (hock behind), ankle, toes. Blender space: front +Y, up +Z, the game's left x < 0
LEGS = {}
for _side, _x in (("L", -1), ("R", 1)):
    LEGS["F" + _side] = [(.18 * _x, .40, .80), (.18 * _x, .42, .46), (.18 * _x, .45, .07), (.18 * _x, .58, .03)]
    LEGS["B" + _side] = [(.21 * _x, -.45, .85), (.21 * _x, -.56, .46), (.21 * _x, -.48, .07), (.21 * _x, -.35, .03)]
TAIL = [(0, -.56, .82), (0, -.74, .76), (0, -.88, .62), (0, -.99, .30)]


def bones():
    out = [("body", None, (0, 0, .70), (0, 0, .95)),
           ("chest", "body", (0, .30, .85), (0, .50, .90)),
           ("pelvis", "body", (0, -.40, .85), (0, -.55, .85)),
           ("head", "chest", (0, .62, .95), (0, .90, .95)),
           ("grip", "chest", (0, .62, .95), (0, .62, 1.15)),
           ("jaw", "head", (0, .80, .86), (0, 1.10, .68)),
           ("tongue", "jaw", (0, .90, .76), (0, 1.14, .66)),
           ("tongue2", "tongue", (0, 1.14, .66), (.02, 1.22, .48))]
    for side, x in (("L", -1), ("R", 1)):
        out.append(("ear." + side, "head", (.07 * x, .68, 1.10), (.15 * x, .62, 1.28)))
    out += [("tail1", "pelvis", TAIL[0], TAIL[1]), ("tail2", "tail1", TAIL[1], TAIL[2]),
            ("tail3", "tail2", TAIL[2], TAIL[3])]
    for q, p in LEGS.items():
        out += [("thigh." + q, "pelvis" if q[0] == "B" else "chest", p[0], p[1]),
                ("shin." + q, "thigh." + q, p[1], p[2]),
                ("foot." + q, "shin." + q, p[2], p[3])]
    return out


def weights(part, v):
    y, z = v.y, v.z
    if part.startswith(("z_paws", "z_claws")):
        return [("foot." + part[-2:], 1.0)]
    if part.startswith("z_spine_"):
        return [("shin." + part[-2:], 1.0)]
    if part.startswith("z_leg"):
        q = part[-2:]
        if z < .20:
            return base.ramp(z, .09, .04, "foot." + q, "shin." + q)
        if z < .66:
            return base.ramp(z, .46, .06, "shin." + q, "thigh." + q)
        return base.ramp(z, .84, .10, "thigh." + q, "pelvis" if q[0] == "B" else "chest")
    if part in ("z_body", "z_ribs", "z_spine", "z_strips", "z_fur", "z_mange"):
        if y > .42:
            return base.ramp(y, .56, .14, "chest", "head")
        return base.ramp(y, -.05, .30, "pelvis", "chest")
    if part in ("z_tail", "z_tailbone", "z_tailfur"):
        if y > -.66:
            return base.ramp(-y, .58, .05, "pelvis", "tail1")
        if y > -.82:
            return base.ramp(-y, .74, .05, "tail1", "tail2")
        return base.ramp(-y, .88, .05, "tail2", "tail3")
    if part in ("z_jaw", "z_jawteeth", "z_jawgore", "z_jawgum"):
        return [("jaw", 1.0)]
    if part == "z_tongue":
        return base.ramp(y, 1.04, .05, "tongue", "tongue2")
    if part in ("z_earL", "z_earR"):
        return [("ear." + part[-1], 1.0)]
    return [("head", 1.0)]


# ------------------------------------------------------------------- mesh ----

def body(rnd):
    b = Flesh().ball((0, .28, .80), .23, .28, .26).ball((0, -.04, .81), .165, .32, .185).ball((0, -.42, .85), .195, .24, .20)
    b.ball((0, .26, .95), .14, .22, .13).ball((0, -.20, .92), .09, .26, .08)
    for x in (-1, 1):
        b.ball((x * .14, .38, .84), .12, .12, .18)                     # shoulders
        b.ball((x * .14, -.43, .80), .12, .17, .20)                    # haunches
    b.limb([(0, .38, .88), (0, .56, .96), (0, .72, .98)], [.17, .12, .10])
    b.make("z_body", keep=0.25, lumps=0.012, voxel=0.016)

    s = base.Shape()                                # red flesh and shreds under the open ribs
    r = base.Shape()
    for x in (-1, 1):
        w = Flesh().ball((x * .155, .10, .83), .045, .17, .16)
        for v in w.bm.verts:
            s.verts.append(tuple(v.co))
        n = len(s.verts) - len(w.bm.verts)
        s.faces += [tuple(n + v.index for v in f.verts) for f in w.bm.faces]
        w.bm.free()
        for i in range(4):
            s.ribbon((x * .17, .0 + .07 * i, .70), rnd.uniform(.08, .22), .014, rnd)
            y = -.01 + .075 * i                     # one rib
            r.path([(x * .12, y - .03, 1.02), (x * .215, y, .92), (x * .225, y + .02, .80), (x * .18, y + .035, .68),
                    (x * .10, y + .045, .64)], [.016, .02, .019, .014, .004])
    s.make("z_strips", smooth=False)
    r.make("z_ribs")

    sp = base.Shape()                               # crest of bone
    for i in range(17):
        y = .50 - .065 * i
        top = 1.09 if y > .10 else (1.00 if y > -.25 else 1.045)
        ln = (.13 if 3 <= i <= 6 else .085) * rnd.uniform(.8, 1.15)
        sp.rod((0, y, top - .05), (0, y - ln * .55, top + ln * .8), .024, .001, seg=5)
    for x in (-1, 1):
        sp.rod((x * .15, .42, .99), (x * .27, .34, 1.12), .032, .001)
        sp.rod((x * .13, -.48, .98), (x * .22, -.58, 1.07), .026, .001)
    sp.make("z_spine", smooth=False)


def sculpt(name, push):
    """moves each vertex of a part along its normal by push(co)"""
    me = bpy.data.objects[name].data
    normals = [v.normal.copy() for v in me.vertices]
    for v, n in zip(me.vertices, normals):
        v.co += n * push(v.co)


def arc(y0, y1, w0, w1, z0, z1, n):
    """n points along one side of a jaw, from the molars to the incisors: the row narrows, then closes round the front"""
    out = []
    for i in range(n):
        k = i / (n - 1)
        if k < .72:
            q = k / .72
            out.append((w0 + (w1 - w0) * q, y0 + (y1 - .030 - y0) * q, z0 + (z1 - z0) * q))
        else:
            a = (k - .72) / .28 * math.pi / 2 * .88
            out.append((w1 * math.cos(a), y1 - .030 + .030 * math.sin(a), z1))
    return out


def head():
    h = Flesh().ball((0, .755, .995), .108, .135, .108)
    h.limb([(0, .84, .975), (0, .93, .940), (0, 1.02, .918), (0, 1.075, .908)], [.090, .070, .056, .046])
    for x in (-1, 1):
        h.ball((x * .080, .775, .930), .060, .085, .070)               # jaw muscles
        h.limb([(x * .098, .800, 1.030), (x * .066, .872, 1.046), (x * .024, .915, 1.008)], [.022, .027, .016])      # brow, frowning
        h.limb([(x * .098, .850, .955), (x * .064, .925, .920)], [.026, .018])                # cheekbone
        h.limb([(x * .046, .930, .892), (x * .043, 1.010, .884), (x * .028, 1.080, .885)], [.024, .023, .018])   # upper lip, drawn back
    h.limb([(0, .70, 1.085), (0, .82, 1.082)], [.018, .010])                # the bony crest of the skull
    h.make("z_head", keep=0.75, lumps=0.004, voxel=0.0075)

    def snarl(p):
        side = abs(p.x)
        d = 0.0
        if p.y > .90 and p.z > .895:                                    # skin bunched up on the bridge of the nose, running down to the lips
            k = min(1.0, (p.y - .90) / .03) * min(1.0, max(0.0, (1.075 - p.y) / .03))
            d += .0045 * k * math.sin((p.y + side * .9) * 330)
        if .855 < p.y < .925 and .045 < side < .095 and .965 < p.z < 1.03:
            d -= .012 * (1 - abs(p.y - .89) / .035)                          # eye sockets
        if .84 < p.y < .93 and .90 < p.z < .955 and side > .05:
            d -= .007                                                       # hollow under the cheekbone
        return d + .003 * noise.noise(p * 45)
    sculpt("z_head", snarl)

    n = base.Shape().ball((0, 1.112, .922), .026, .82)
    for x in (-1, 1):
        n.ball((x * .017, 1.112, .914), .017, .8)
    n.make("z_nose")
    e, br, so = base.Shape(), base.Shape(), base.Shape()
    for x in (-1, 1):
        so.ball((x * .064, .880, .998), .029, .8)
        e.ball((x * .067, .898, .999), .0145, .75)
        br.path([(x * .112, .835, 1.052), (x * .078, .900, 1.030), (x * .030, .935, .996)], [.008, .016, .006])
    so.make("z_socket")
    e.make("z_eyes")
    br.make("z_brows")
    for side, x in (("L", -1), ("R", 1)):                                   # laid back, one torn
        ear = base.Shape().path([(x * .062, .715, 1.050), (x * .100, .650, 1.120), (x * .125, .570, 1.165)], [.042, .030, .002])
        if side == "L":
            ear.rod((x * .102, .645, 1.125), (x * .155, .625, 1.135), .013, .001)
        ear.make("z_ear" + side)

    up, gum = base.Shape(), base.Shape()
    for x in (-1, 1):
        row = arc(.905, 1.098, .058, .034, .885, .876, 11)
        for i, (w, y, z) in enumerate(row):
            ln, r = {8: (.062, .0105), 3: (.040, .013), 2: (.034, .012)}.get(i, (.020 + .004 * (i % 2), .0075))
            up.rod((x * w, y, z + .008), (x * w * (.96 if i == 8 else 1), y + (.004 if i < 8 else .010), z - ln), r, .0008, seg=6)
        gum.path([(x * w, y, z + .004) for w, y, z in row], [.0135] * 11)
    gum.ball((0, .96, .895), .030, .4)
    gum.make("z_gum")
    up.make("z_teeth", smooth=False)

    j = Flesh().limb([(0, .800, .850), (0, .900, .775), (0, .985, .730), (0, 1.050, .705)], [.062, .046, .036, .026])
    for x in (-1, 1):
        j.limb([(x * .075, .800, .880), (x * .052, .930, .775), (x * .026, 1.045, .712)], [.028, .019, .014])
    j.make("z_jaw", keep=0.6, lumps=0.004, voxel=0.0075)
    sculpt("z_jaw", lambda p: .003 * noise.noise(p * 45))
    low, lgum = base.Shape(), base.Shape()
    for x in (-1, 1):
        row = arc(.905, 1.066, .050, .026, .805, .728, 10)
        for i, (w, y, z) in enumerate(row):
            ln, r = {7: (.055, .0100), 2: (.032, .011)}.get(i, (.018 + .004 * (i % 2), .0070))
            low.rod((x * w, y, z - .008), (x * w, y + ln * .35, z + ln), r, .0008, seg=6)
        lgum.path([(x * w, y, z - .004) for w, y, z in row], [.012] * 10)
    low.make("z_jawteeth", smooth=False)
    lgum.make("z_jawgum")
    tongue()


def tongue():
    """flat and wet, grooved down the middle, thin at the edges: it hangs out of the side of the mouth"""
    P = [Vector(p) for p in ((0, .86, .815), (0, .95, .765), (0, 1.03, .738), (.012, 1.100, .690), (.018, 1.118, .630), (.018, 1.112, .600))]
    W = [.020, .028, .030, .029, .022, .010]                       # half width at each point
    n, seg = 36, 20
    s = base.Shape()
    rings = []
    for i in range(n + 1):
        u = i / n * (len(P) - 1)
        k = min(int(u), len(P) - 2)
        t = u - k
        a, b, c, d = P[max(k - 1, 0)], P[k], P[k + 1], P[min(k + 2, len(P) - 1)]      # Catmull-Rom
        at = lambda t: .5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t ** 3)
        w = (W[k] + (W[k + 1] - W[k]) * t) * min(1, (1.0001 - i / n) * 9) ** .5       # rounded tip
        side = Vector((1, 0, 0))
        up = side.cross(at(t + .01) - at(t - .01)).normalized()
        ring = []
        for j in range(seg):
            f = 2 * math.pi * j / seg
            x, z = math.cos(f), math.sin(f)
            h = .30 * z - (.16 * math.exp(-(x / .22) ** 2) if z > 0 else 0) + .12 * x * x       # groove, edges curled up
            ring.append(at(t) + side * w * x + up * (w * h + .0012 * noise.noise(at(t) * 60 + Vector((x, z, 0)))))
        rings += ring
    s.add(rings, [(r * seg + j, r * seg + (j + 1) % seg, (r + 1) * seg + (j + 1) % seg, (r + 1) * seg + j) for r in range(n) for j in range(seg)])
    s.make("z_tongue")


def legs():
    for q, (hip, knee, ankle, toe) in LEGS.items():
        hip, knee, ankle = Vector(hip), Vector(knee), Vector(ankle)
        x = hip.x
        out = 1 if x > 0 else -1
        f = Flesh()
        if q[0] == "F":
            f.limb([hip, hip.lerp(knee, .55), knee, ankle], [.105, .072, .062, .044])
            f.ball(hip.lerp(knee, .2), .095, .115, .17)
            f.ball(hip.lerp(knee, .62) + Vector((out * .012, -.030, 0)), .050, .058, .10)     # triceps down to the elbow
            f.limb([knee.lerp(ankle, .05) + Vector((out * .018, .030, 0)), knee.lerp(ankle, .55) + Vector((0, .022, 0))], [.036, .016])
        else:
            stifle = Vector((x, -.35, .64))
            f.limb([hip, stifle, knee, ankle], [.13, .09, .057, .042])
            f.ball(hip.lerp(stifle, .45), .10, .14, .17)
            f.limb([stifle + Vector((0, -.05, -.02)), knee.lerp(ankle, .1) + Vector((0, -.035, 0))], [.050, .014])   # calf and tendon
        f.make("z_leg" + q, keep=0.3, lumps=0.005, voxel=0.011)

        p = Flesh().ball((x, ankle.y + .025, .045), .060, .066, .044)
        claws = base.Shape()
        for i in (-1.5, -.5, .5, 1.5):
            tx = x + i * .028
            p.limb([(x + i * .018, ankle.y + .04, .040), (tx, ankle.y + .115, .027)], [.022, .019])
            claws.path([(tx, ankle.y + .12, .040), (tx, ankle.y + .165, .036), (tx, ankle.y + .185, .003)],
                       [.012, .007, .001])
        p.make("z_paws_" + q, keep=0.35, lumps=0.003, voxel=0.008)
        claws.make("z_claws_" + q, smooth=False)

        s = base.Shape()                            # bone showing through, at the hock or the elbow
        s.rod(knee + Vector((out * .02, -.01, 0)), knee + Vector((out * .05, -.09, .035)), .022, .001)
        s.rod(knee.lerp(ankle, .2) + Vector((out * .034, 0, 0)), knee.lerp(ankle, .75) + Vector((out * .027, 0, 0)), .012)
        s.make("z_spine_" + q, smooth=False)


def tail():
    t = Flesh().limb(TAIL[:3] + [(0, -.955, .47)], [.062, .046, .032, .020])
    t.make("z_tail", keep=0.35, lumps=0.006, voxel=0.01)
    b = base.Shape()
    a, c = Vector((0, -.955, .47)), Vector(TAIL[3])
    for i in range(5):
        p = a.lerp(c, i / 4.5)
        b.ball((p.x, p.y, p.z), .018 - .002 * i)
    b.path([a, c], [.008, .004])
    b.make("z_tailbone")


def tufts(src, name, n, where, length, rnd):
    """ragged hackles: spikes growing from src's skin, combed backwards"""
    s = base.Shape()
    spots = [v for v in bpy.data.objects[src].data.vertices if where(v.co, v.normal)]
    for v in rnd.sample(spots, min(n, len(spots))):
        d = (v.normal * .7 + Vector((0, -1, -.15))).normalized()
        s.rod(v.co - d * .012, v.co + d * length * rnd.uniform(.6, 1.4), .013, .001, seg=3)
    s.make(name, smooth=False)


def patches(src, name, spots):
    """bare or bloody skin: copies of src's faces around each (centre, radius), just above them"""
    me = bpy.data.objects[src].data
    s = base.Shape()
    for f in me.polygons:
        if any((f.center - Vector(c)).length < r for c, r in spots):
            vs = [me.vertices[i] for i in f.vertices]
            s.add([v.co + v.normal * .004 for v in vs], [tuple(range(len(vs)))])
    s.make(name)


def coat(rnd):
    up = lambda co, n: n.z > -.1
    tufts("z_body", "z_fur", 260, lambda co, n: up(co, n) and (co.y > .15 or co.z > .9), .085, rnd)
    tufts("z_head", "z_mane", 90, lambda co, n: co.y < .80, .065, rnd)
    tufts("z_tail", "z_tailfur", 70, lambda co, n: True, .075, rnd)
    patches("z_body", "z_mange", [((.19, -.38, .92), .10), ((-.21, .36, .86), .09), ((-.15, -.46, .76), .075),
                                  ((.08, .55, 1.04), .07), ((.17, .02, .95), .06)])
    patches("z_head", "z_gore", [((0, 1.08, .87), .055), ((.05, .97, .88), .045), ((-.06, .93, .90), .040)])
    patches("z_jaw", "z_jawgore", [((0, 1.05, .69), .075)])


def dress():
    rnd = random.Random(5)                          # same tears at every rebuild
    for o in list(bpy.context.scene.objects):
        bpy.data.objects.remove(o)
    body(rnd)
    head()
    legs()
    tail()
    coat(random.Random(9))


# ------------------------------------------------------------- animations ----
# the game plays these, see the top. Pose: {bone: (pitch, yaw, roll)}, see gen_anim_grunt.py

def pose(t, run=0.0, gape=0.0, head=0.0, crouch=0.0):
    """t: 0..1, loops; run: trot; gape: open mouth; head: > 0 up; crouch: paws folded"""
    a, b = math.sin(t * 2 * math.pi), math.sin(t * 4 * math.pi)
    p = {"chest": (0.05 * run * b + 0.02 * a, 0, 0), "pelvis": (-0.08 * run * b, 0, 0),
         "head": (head + 0.06 * a, 0.18 * a, 0.22 * a), "jaw": (-gape, 0, 0),
         "tongue": (-0.10 * a - 0.3 * gape, 0.15 * b, 0), "tongue2": (-0.35 * abs(a), 0.2 * a, 0),
         "ear.L": (0.25 * max(0.0, b) - 0.5 * gape, 0, 0), "ear.R": (0.25 * max(0.0, -b) - 0.5 * gape, 0, 0),
         "tail1": (0, 0.45 * a, 0), "tail2": (0, 0.4 * math.sin(t * 2 * math.pi - 1.2), 0),
         "tail3": (0, 0.5 * math.sin(t * 2 * math.pi - 2.4), 0)}
    for q, phase in (("FL", 0), ("BR", 0), ("FR", 0.5), ("BL", 0.5)):      # trot: diagonal paws together
        w = (t + phase) * 2 * math.pi
        swing, lift = 0.45 * run * math.sin(w), run * max(0.0, math.cos(w))
        knee = -1.2 * lift - crouch if q[0] == "F" else 0.9 * lift + crouch  # the front knee and the hock fold apart
        p["thigh." + q] = (swing + (crouch * 0.5 if q[0] == "F" else -crouch * 0.5), 0, 0)
        p["shin." + q] = (knee, 0, 0)
        p["foot." + q] = (-knee * 0.4, 0, 0)
    return p


# the game's rhythm: LEAP frames from take-off to coming down
LEAP, CROUCH = 20, 12
# leg angles of the pounce (thigh, shin, foot; > 0 = paw backwards) at take-off, mid air, coming down
POUNCE = {"F": [(-.89, 1.80, -.45), (-.82, .18, .64), (-.65, .18, .47)],
          "B": [(.38, .17, -.45), (.71, -.54, -.17), (.36, -1.29, .90)]}


def via(a, b, c, u):
    """a value going a -> b -> c as u goes 0 -> 0.5 -> 1"""
    return a + (b - a) * u * 2 if u < .5 else b + (c - b) * (u * 2 - 1)


# below, angles are written as model.c counts them (> 0: muzzle down, paw backwards) and turned into keys by key()
def key(pitch, yaw=0.0, roll=0.0):
    return (-pitch, yaw, roll)


def crouch(f):
    t = f / FPS
    cr = min(1.0, t / .25)
    p = {"body": key(.16 * cr), "head": key(.12 - .22 * cr - .16 * cr),   # the body already tips it
         "jaw": key(-.18 + (-.10 + .05 * math.sin(t * 30)) * cr),           # snarls
         "pelvis": key(0, .14 * cr * math.sin(t * 24)),                     # haunches wagging before the spring
         "ear.L": key(-.6 * cr), "ear.R": key(-.6 * cr), "tail1": key(-.25 * cr)}
    for q in LEGS:                                                          # preview only: the game plants the paws
        fold = (-.5 if q[0] == "F" else .5) * cr
        p["thigh." + q], p["shin." + q], p["foot." + q] = key(-fold), key(2 * fold), key(-fold)
    p["grip"] = p["head"]
    return p


def leap(f):
    u = f / LEAP
    arch = via(-.20, -.05, .22, u)                                          # stretches taking off, curls onto you
    body = via(-.50, -.10, .35, u)
    p = {"body": key(body), "chest": key(arch), "pelvis": key(-arch),
         "head": key(.12 + via(-.15, -.25, .10, u) - body - arch), "jaw": key(via(-.40, -.05, .30, u)),
         "tongue": key(.10), "ear.L": key(-.6), "ear.R": key(-.6), "tail1": key(via(.55, .35, .10, u))}
    for q in LEGS:
        at = POUNCE[q[0]]
        for i, bone in enumerate(("thigh.", "shin.", "foot.")):
            p[bone + q] = key(via(at[0][i], at[1][i], at[2][i], u))
    p["grip"] = p["head"]
    return p


def clips():
    idle = {f: pose(f / 90, gape=0.08 + 0.06 * math.sin(f / 90 * 6 * math.pi)) for f in range(0, 91, 9)}
    walk = {f: pose(f / 24, run=1.0, gape=0.2 + 0.1 * math.sin(f / 24 * 4 * math.pi)) for f in range(0, 25, 3)}
    attack = {0: pose(0), 10: pose(0.1, head=0.25, gape=0.65, crouch=0.6), 18: pose(0.2, head=-0.1, gape=0.75),
              22: pose(0.3, head=-0.25, gape=-0.2), 36: pose(1)}            # 18: model.c ATTACK_HIT
    pain = {0: pose(0, head=0.55, gape=0.5, crouch=0.5), 6: pose(0.2, head=0.2, gape=0.3, crouch=0.25), 12: pose(1)}
    out = {"idle": idle, "walk": walk, "attack": attack, "pain": pain}
    for name in out:
        for p in out[name].values():
            p["grip"] = p["head"]
    for name, fn, n in (("crouch", crouch, CROUCH), ("leap", leap, LEAP)):
        out[name] = {f: fn(f) for f in range(n + 1)}
    return out


CLIPS = ("idle", "walk", "attack", "pain", "crouch", "leap", "maul", "maulhit")

if __name__ == "__main__":
    base.NAME, base.SKIP, base.CLIPS = "dog_zombie", (), CLIPS
    base.BONES, base.weights, base.dress = bones(), weights, dress
    base.clips = clips
    base.run()
