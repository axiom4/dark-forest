"""The hands of hero.blend closed on each weapon: one single-frame action "grip_<n>" per grip, finger and thumb joints only.

The fingers are closed here, on the hand mesh's own bones, until each tip touches the handle (radius, tilt and
placement of the palm as in include/hands.h and src/player.c); the index goes to the trigger, the thumb is found
by the same contact.  The game plays these actions (iqmSample) instead of searching at run time.
The weapons of weapons.blend are linked in as ref_* objects, set in the right hand for checking; the export
(gen_hero_blend.py) skips them.

Usage:  blender -b --factory-startup -P tools/gen_hero_grips.py       (edits assets/models/player/hero.blend
        in place; then run gen_hero_blend.py without --rebuild for hero.iqm)
"""
import math, os, sys

import bpy
from mathutils import Matrix, Vector

DIR = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, DIR)
import gen_hero_rig as R  # noqa: E402

PLAYER = os.path.join(DIR, "..", "assets", "models", "player")
BLEND = os.path.join(PLAYER, "hero.blend")
WEAPONS = os.path.join(DIR, "..", "assets", "models", "weapons", "weapons.blend")

GRIP_Y, HAND_F = 0.066, -0.02                           # as src/player.c, include/hands.h
HAND_DS = {"axe": 0.0, "pisr": 0.0, "pisf": 0.0, "stock": 0.0092}           # HAND_D(id) of src/player.c: the palm on the handle
HAND_D = 0.016
BASE = (0.9, 1.1, 0.8)                                  # the three joints of a finger close in this ratio
# id: name, handle radius, tilt (degrees), left, how to close; the order of enum in include/hands.h
GRIPS = [
    ("axe", 0.0145, 25, 0, None), ("stock", 0.023, 0, 0, None), ("fore", 0.024, 35, 1, None),
    ("pisr", 0.021, 0, 0, None), ("pisl", 0.036, 0, 1, None), ("load", 0.021, 0, 1, "pinch"),
    ("fendr", 0.075, 10, 0, "fist"), ("fendl", 0.075, 10, 1, "open"), ("fendlf", 0.075, 10, 1, "fist"),
    ("pisf", 0.021, 0, 0, None), ("stof", 0.023, 0, 0, None),       # stof: the stock, trigger pulled (only inside gen_hero_actions.py's clips)
]
PULLED = {"pisf": "pisr", "stof": "stock"}               # the same hold, the index pulling
PULL = 0.18                                             # pisf: the index closes this much further than on the trigger
# grip -> (weapon parts, x offset in weapons.blend, weapon -> grip frame, grip frame: centre, axis, back of the hand)
# weapons.blend is Z up with the barrel to +Y (game: x, z, -y); the grip frame is the game's, see src/player.c
def _gf_pistol(p):
    return Matrix.Rotation(math.radians(12), 3, "X") @ (p - Vector((0, 0.02, 0)))      # gripFrame(): (0,.02,0) + rotX(-12)
def _gf_none(p):
    return p
REAL = {
    "pisr": (("w_pistol.grip", "w_pistol.frame"), 0.0, _gf_pistol),
    "axe": (("w_axe.handle",), 0.8, _gf_none),
    "fore": (("w_shotgun.forend", "w_shotgun.barrels"), 0.4, lambda p: p - Vector((0, 0, -0.16))),   # the rear of the forend, where FO of gen_hero_actions.py has the hand
}
TRIGGERS = {"pisr": ("w_pistol.trigger", Vector((0, 0.0315, -0.0225)))}      # and its pivot, where pistol() draws it
CONTACT = 0.0045                                        # finger radius: its centre stops this far from the surface


def iq(v):                                              # Blender rig space -> the game's model axes
    return Vector((-v.x, v.z, v.y))


def bl(v):
    return Vector((-v.x, v.z, v.y))


def open_hero():
    """opens hero.blend; gen_hero_actions.py imports this module and calls it too"""
    global rig
    bpy.ops.wm.open_mainfile(filepath=BLEND)
    rig = bpy.data.objects["hero_rig"]
    rig.data.pose_position = "POSE"


rig = None


def hand_of(left):
    return "L" if left else "R"


def key_pose(name, fingers):
    """fingers: bone -> 3x3 rotation matrix in rig axes; baked as a one-frame action"""
    if name in bpy.data.actions:                          # its old keys, of the other hand perhaps
        bpy.data.actions.remove(bpy.data.actions[name])
    act = bpy.data.actions.new(name)
    act.use_fake_user = True
    rig.animation_data.action = act
    for pb in rig.pose.bones:
        pb.matrix_basis = Matrix.Identity(4)
    for b, m in fingers.items():
        pb = rig.pose.bones[b]
        pb.rotation_mode = "QUATERNION"
        r = pb.bone.matrix_local.to_3x3()
        pb.rotation_quaternion = (r.inverted() @ m @ r).to_quaternion()
        pb.keyframe_insert("rotation_quaternion", frame=0)
    for pb in rig.pose.bones:
        pb.matrix_basis = Matrix.Identity(4)


def finger_rot(n, k, curl, spread=0.0):
    into = 1 if n == "L" else -1
    return {f"{k}{i + 1}.{n}": R.turn((R.Y, into * curl * BASE[i])) for i in range(3)}


def thumb_rot(n, t):
    into = 1 if n == "L" else -1
    return {"thumb1." + n: R.turn((R.X, 0.55 * t), (R.Y, into * 0.25 * t)),
            "thumb2." + n: R.turn((R.Y, into * 0.55 * t), (R.X, 0.25 * t)),
            "thumb3." + n: R.turn((R.Y, into * 0.8 * t))}


def apply(pose):
    for pb in rig.pose.bones:
        pb.matrix_basis = Matrix.Identity(4)
    for b, m in pose.items():
        pb = rig.pose.bones[b]
        pb.rotation_mode = "QUATERNION"
        r = pb.bone.matrix_local.to_3x3()
        pb.rotation_quaternion = (r.inverted() @ m @ r).to_quaternion()
    bpy.context.view_layer.update()


def tip(bone):
    return iq(rig.pose.bones[bone].tail)


def grip_frame(n, rh, tilt):
    """handle centre c0 and axis hx in the model axes, relative to the hand joint head"""
    cs, sn = math.cos(math.radians(tilt)), math.sin(math.radians(tilt))
    left = n == "L"
    x = (0.019 + rh + HAND_D) * (1 if left else -1)
    c0 = Vector((x, -(GRIP_Y * cs - HAND_F), -GRIP_Y * sn))
    hx = Vector((0, -sn, cs))
    dback = Vector((-1 if left else 1, 0, 0))              # the back of the hand in the model axes
    return c0, hx, dback


def hand_frame(c, a, d, rh, tilt, left, hd=HAND_D):
    """as heroArm(): wrist w and rotation R (columns: x of the hand model -> game axes)"""
    a = Vector(a).normalized()
    d = Vector(d)
    d = (d - a * d.dot(a)).normalized()
    g = a.cross(d) if left else d.cross(a)
    cs, sn = math.cos(math.radians(tilt)), math.sin(math.radians(tilt))
    f = g * cs - a * sn
    w = Vector(c) - f * GRIP_Y + d * (0.019 + rh) + d * hd + f * HAND_F
    X = -d if left else d
    Z = X.cross(-f)                                         # a itself without tilt; with it the hand turns, it is not sheared
    return w, Matrix(((X.x, -f.x, Z.x), (X.y, -f.y, Z.y), (X.z, -f.z, Z.z)))


_weapons = {}


def weapon_bvh(parts, off, gfr, w, R, h):
    """the weapon parts in the model axes of the hand (as iq()), as a BVH tree"""
    from mathutils.bvhtree import BVHTree
    if not _weapons:
        with bpy.data.libraries.load(WEAPONS, link=False) as (src, dst):
            dst.objects = list(src.objects)
        for o in dst.objects:
            if o is not None:
                _weapons[o.name] = o
    vs, fs = [], []
    for nm in parts:
        o = _weapons[nm]
        base = len(vs)
        for v in o.data.vertices:
            q = o.matrix_basis @ v.co - Vector((off, 0, 0))
            vs.append(R.transposed() @ (gfr(Vector((q.x, q.z, -q.y))) - w) + h)
        fs += [[base + i for i in p.vertices] for p in o.data.polygons]
    return BVHTree.FromPolygons(vs, fs)


FINGER_R = 0.008                                        # finger radius of the hero hand (the gauntlet): the axis stops this far out


def _inside(tree, p):
    """odd number of crossings along a ray: p is inside the weapon"""
    hits, o, dr = 0, p.copy(), Vector((0.31, 0.83, 0.47)).normalized()
    while hits < 32:
        r = tree.ray_cast(o, dr)
        if r[0] is None:
            break
        hits += 1
        o = r[0] + dr * 1e-5
    return hits % 2 == 1


def _hits(tree, bone, r=FINGER_R):
    pb = rig.pose.bones[bone]
    h, t = iq(pb.head), iq(pb.tail)
    for u in (0.25, 0.5, 0.75, 1.0):
        p = h.lerp(t, u)
        if tree.find_nearest(p)[3] < r or _inside(tree, p):
            return True
    return False


def solve_mesh(n, tree, trigger):
    """per finger: the closing of its three joints (as multiples of BASE), the index ends on the trigger; the others close
    all together until one touches, then the joints beyond it go on, so that the finger wraps"""
    out = {}
    for k in R.FINGERS:
        bones = [f"{k}{i + 1}.{n}" for i in range(3)]
        if k == "index" and trigger is not None:
            best, bd = 0.0, 1e9
            for i in range(0, 27):
                kk = i * 0.05
                apply(finger_rot(n, k, kk))
                dd = (tip(bones[2]) - trigger).length
                if dd < bd:
                    best, bd = kk, dd
            print(f"  index to the trigger: {bd * 100:.1f} cm")
            out[k] = [best] * 3
            continue
        xs = [0.0] * 3
        for first in range(3):
            while max(xs) < 1.5:
                go = [x + 0.05 * (i >= first) for i, x in enumerate(xs)]
                apply({b: R.turn((R.Y, (1 if n == "L" else -1) * x * c)) for b, x, c in zip(bones, go, BASE)})
                if any(_hits(tree, b) for b in bones[first:]):
                    break
                xs = go
        out[k] = xs
    return out


def solve_thumb_mesh(n, tree):
    """the thumb wraps the handle: the first closing past it with no joint inside, over the fingers;
    if it never gets round, the last closing before it touches"""
    free, entered = 0.0, False
    for i in range(0, 29):
        t = i * 0.05
        apply(thumb_rot(n, t))
        hit = _hits(tree, f"thumb3.{n}", 0.5 * FINGER_R) or _inside(tree, tip(f"thumb2.{n}"))
        if hit:
            entered = True
        elif entered:
            return [t] * 3
        elif not entered:
            free = t
    return [free] * 3


def solve(n, rh, tilt, mode):
    head = iq(rig.pose.bones["hand." + n].head)
    c0, hx, dback = grip_frame(n, rh, tilt)
    c0 = c0 + head
    ks = []
    for k in R.FINGERS:
        if mode == "fist":
            ks.append(1.1)
            continue
        best, bd = 0.0, 1e9
        for i in range(31):
            kk = i * 0.05
            apply(finger_rot(n, k, kk))
            t = tip(f"{k}3.{n}")
            tv = t - c0
            v = tv - hx * tv.dot(hx)
            dist = abs(v.length - (rh + 0.006)) + (1.0 if tv.dot(dback) > 0.5 * rh else 0.0)
            if dist < bd:
                bd, best = dist, kk
        ks.append(best if bd < 0.5 else -1.0)      # the tip lies on the handle: no minimum, or the hand shuts into a fist beside it
    ok = [k for k in ks if k >= 0]
    mean = sum(ok) / len(ok) if ok else 0.8
    ks = [k if k >= 0 else mean for k in ks]
    # the thumb: the closing that brings its tip to the handle surface
    bt, bd = 0.0, 1e9
    for i in range(25):
        t = i * 0.05
        apply(thumb_rot(n, t))
        tv = tip(f"thumb3.{n}") - c0
        v = tv - hx * tv.dot(hx)
        dist = abs(v.length - (rh + 0.004))
        if dist <= bd + 1e-9:
            bd, bt = dist, t
    return ks, bt


FRAMES = {                                              # arm() of src/player.c: handle centre, axis, back of the hand, in the grip frame
    "pisr": ((0, -0.032, 0.012), (0, -1, 0), (0.86, 0, 0.51)),
    "axe": ((0, 0.02, 0.016), (0, -1, 0.14), (1, 0, 0.35)),
    "stock": ((-0.0015, 0.0538, 0.0798), (-0.2556, -0.4710, 0.8443), (0.8439, -0.5348, -0.0429)),       # the palm on the right of the stock's wrist, the wrist straight behind it
    "fore": ((0.008, 0.062, 0), (0, 0, 1), (-0.4, -1, 0)),
}

# the hold on the shotgun, searched against the meshes of stock, guard and triggers with the gun at the shoulder: three
# fingers round the wrist of the stock, the thumb over it onto the left side, the last joint of the index on the rear
# trigger (stof: 5 mm further back, where the blade goes). Radians: spread, the three joints; thumb: also its roll, opposed to the fingers
HELD = {
    "index": (0.008, -0.148, 0.438, 0.038), "middle": (0.04, 0.129, 0.59, 0.037),
    "ring": (0.085, 0.298, 0.678, 0.242), "little": (0.003, 0.621, 0.235, 0.21),
    "thumb": (1.0, 0.985, 0.064, -0.05, -1.237),
}
HELD_PULL = (0.084, -0.2, 0.592, 0.088)                 # stof: the index


def held(pulled):
    out = {}
    for k, v in HELD.items():
        s, a, b, c = (HELD_PULL if pulled and k == "index" else v)[:4]
        along = rig.data.bones[f"{k}1.R"]
        along = (along.tail_local - along.head_local).normalized()
        out[f"{k}1.R"] = R.turn((along, v[4] if k == "thumb" else 0), (R.Y, -a), (R.X, s))
        out[f"{k}2.R"], out[f"{k}3.R"] = R.turn((R.Y, -b)), R.turn((R.Y, -c))
    return out


def build_grips():
    rig.animation_data_create()
    for gid, (name, rh, tilt, left, mode) in enumerate(GRIPS):
        n = hand_of(left)
        pose = {}
        th = 0.0
        if mode == "open":
            ks, th = [0.12, 0.10, 0.08, 0.08], 0.0
        elif mode == "pinch":
            ks, th = [0.7, 0.6, 0.6, 0.6], 0.9
        elif name in ("stock", "stof"):
            key_pose(f"grip_{name}", held(name == "stof"))
            continue
        elif name in REAL or name in PULLED:
            src = PULLED.get(name, name)
            parts, off, gfr = REAL[src]
            c, a, d = FRAMES[src]
            apply({})
            h = iq(rig.data.bones["hand." + n].head_local)
            w, Rm = hand_frame(c, a, d, rh, tilt, left, HAND_DS.get(src, HAND_D))
            tree = weapon_bvh(parts, off, gfr, w, Rm, h)
            trig = None
            if src in TRIGGERS:
                tp, at = TRIGGERS[src]
                o = _weapons[tp]
                cen = sum((o.matrix_basis @ v.co for v in o.data.vertices), Vector()) / len(o.data.vertices) - Vector((off, 0, 0))
                trig = Rm.transposed() @ (gfr(Vector((cen.x, cen.z, -cen.y)) + at) - w) + h
            per = solve_mesh(n, tree, trig)
            ths = solve_thumb_mesh(n, tree)
            if name in PULLED:
                per["index"] = [x + PULL for x in per["index"]]
            into = 1 if n == "L" else -1
            for k, xs in per.items():
                for i, x in enumerate(xs):
                    pose[f"{k}{i + 1}.{n}"] = R.turn((R.Y, into * x * BASE[i]))
            for i, x in enumerate(ths):
                pose[f"thumb{i + 1}.{n}"] = thumb_rot(n, x)[f"thumb{i + 1}.{n}"]
            key_pose(f"grip_{name}", pose)
            print(f"grip_{name}: fingers {[[round(x, 2) for x in xs] for xs in per.values()]} thumb {[round(x, 2) for x in ths]}")
            continue
        else:
            ks, th = solve(n, rh, tilt, mode)
            if mode == "fist":
                th = 0.9
        for k, kk in zip(R.FINGERS, ks):
            pose.update(finger_rot(n, k, kk))
        pose.update(thumb_rot(n, th))
        key_pose(f"grip_{name}", pose)
        print(f"grip_{name}: fingers {[round(k, 2) for k in ks]} thumb {th:.2f}")


def link_weapons():
    for o in [o for o in bpy.data.objects if o.name.startswith("ref_")]:
        bpy.data.objects.remove(o, do_unlink=True)
    with bpy.data.libraries.load(WEAPONS, link=False) as (src, dst):
        dst.objects = list(src.objects)
    for o in dst.objects:
        if o is None:
            continue
        o.name = "ref_" + o.name
        bpy.context.scene.collection.objects.link(o)
        o.hide_render = True


if __name__ == "__main__":
    open_hero()
    build_grips()
    link_weapons()
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)
    print("saved", BLEND)
