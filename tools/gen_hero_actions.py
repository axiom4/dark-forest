"""The arms of hero.blend with the weapons: one action per weapon state, played by the game on desktop (src/player.c,
heroWeaponPose). The weapon hangs on the bone "weapon" (child of hand.R): its matrix places the weapon model.

The holds start from the arm (fk_hand: shoulder, elbow and wrist at angles a man holds, wrist within ~15 deg), the weapon
where that hand puts it; the shotgun's butt in the shoulder pocket. Each clip is then posed with IK (the hands on the
weapon) and baked to plain rotations of upperarm, forearm, twist, hand, fingers and weapon, both sides. The fingers come
from the grip_* actions of gen_hero_grips.py. 30 fps; the lengths match the times of src/game.c.

Usage:  blender -b --factory-startup -P tools/gen_hero_actions.py      (after gen_hero_grips.py; edits hero.blend,
        then gen_hero_blend.py exports hero.iqm)
"""
import math
import os
import sys

import bpy
from mathutils import Matrix, Quaternion, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_hero_grips as G  # noqa: E402

FPS = 30
EYE = Vector((0, -0.10, 1.786))         # the game's camera in rig space: there the body's shoulders are where the game draws them (src/player.c)
RIGHT, UP, FWD = Vector((-1, 0, 0)), Vector((0, 0, 1)), Vector((0, -1, 0))
BASE = (0.16, -0.115, -0.40)            # drawViewModel: the weapon in front of the eye (camera space, metres)
SIDES = "RL"
ARM = ("clavicle", "upperarm", "forearm", "twist", "hand") + tuple(f"{k}{i}" for k in ("index", "middle", "ring", "little", "thumb") for i in (1, 2, 3))


# ---- camera space (the game's: x right, y up, -z ahead), written as GL calls ----
def T(x, y, z):
    return Matrix.Translation((x, y, z))


def Rx(a):
    return Matrix.Rotation(math.radians(a), 4, "X")


def Ry(a):
    return Matrix.Rotation(math.radians(a), 4, "Y")


def Rz(a):
    return Matrix.Rotation(math.radians(a), 4, "Z")


def ss(a, b, x):
    t = min(1.0, max(0.0, (x - a) / (b - a)))
    return t * t * (3 - 2 * t)


CAM = Matrix(((RIGHT.x, UP.x, -FWD.x, EYE.x), (RIGHT.y, UP.y, -FWD.y, EYE.y), (RIGHT.z, UP.z, -FWD.z, EYE.z), (0, 0, 0, 1)))
GAME_W = Matrix(((1, 0, 0, 0), (0, 0, 1, 0), (0, -1, 0, 0), (0, 0, 0, 1)))       # weapons.blend -> the game's weapon axes (x, z, -y)


def gun(M):
    """weapon frame given in camera space (game axes) -> its matrix in rig space, for weapons.blend coordinates"""
    return CAM @ M @ GAME_W


def base(down=0.0):
    return T(*BASE) @ T(0, -0.3 * down, 0) @ Rx(-40 * down)


# ---- the hands on the weapon ----
def hand_target(c, a, d, rh, tilt, left, hd, inv=lambda g: g):
    """hand.<side> matrix in weapon space (weapons.blend axes) for a grip centred on c (game weapon axes)"""
    n = "L" if left else "R"
    w, Rm = G.hand_frame(c, a, d, rh, tilt, left, hd)
    return wrist_target(w, Rm, n, inv)


GRIP_INV = {                            # grip frame -> weapon frame: the inverse of G.REAL's maps
    "pisr": lambda g: Matrix.Rotation(math.radians(-12), 3, "X") @ g + Vector((0, 0.02, 0)),
    "fore": lambda g: g + Vector((0, 0, -0.27)),
}


def wrist_target(w, Rm, n, inv=lambda g: g):
    h = G.iq(G.rig.data.bones["hand." + n].head_local)
    rest = G.rig.data.bones["hand." + n].matrix_local
    # rig rest point p -> game hand model q = iq(p) -> game weapon axes Rm (q - h) + w -> weapons.blend
    def f(p):
        g = inv(Rm @ (G.iq(p) - h) + w)
        return Vector((g.x, -g.z, g.y))
    o = f(Vector())
    M = Matrix.Identity(4)
    for j, e in enumerate((Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1)))):
        col = f(e) - o
        for i in range(3):
            M[i][j] = col[i]
    M.translation = o
    return M @ rest                     # the bone's rest matrix carried along


def arm_frame(w, x, d, left, hd=0.016):
    """armAt(w, x, d): wrist w, knuckle axis x, back of the hand d (game weapon axes), as heroArm turns it"""
    a = Vector(x).normalized()
    d = Vector(d)
    d = (d - a * d.dot(a)).normalized()
    f = a.cross(d) if left else d.cross(a)
    w = Vector(w) + d * hd + f * G.HAND_F
    X = -d if left else d
    return w, Matrix(((X.x, -f.x, a.x), (X.y, -f.y, a.y), (X.z, -f.z, a.z)))


def grip(name, left=0):
    g = [x for x in G.GRIPS if x[0] == name][0]
    src = "pisr" if name == "pisf" else name
    c, a, d = G.FRAMES[src]
    return hand_target(c, a, d, g[1], g[2], left, G.HAND_DS.get(src, G.HAND_D), GRIP_INV.get(src, lambda v: v))


def shifted(M, off):
    """M moved by off (game weapon axes)"""
    return T(off[0], -off[2], off[1]) @ M


def fingers(name):
    """bone -> quaternion of the grip_<name> action"""
    act = bpy.data.actions["grip_" + name]
    G.rig.animation_data.action = act
    bpy.context.scene.frame_set(0)
    side = "L" if [x for x in G.GRIPS if x[0] == name][0][3] else "R"
    out = {pb.name: pb.rotation_quaternion.copy() for pb in G.rig.pose.bones
           if pb.name.endswith("." + side) and pb.name[:-2].rstrip("123") in ("index", "middle", "ring", "little", "thumb")}
    G.rig.animation_data.action = None
    return out


# ---- posing: per frame the weapon matrix, the hand targets (or None: the arm hangs) and the finger poses ----
def add_weapon_bone():
    arm = G.rig.data
    if "weapon" in arm.bones:
        return
    bpy.context.view_layer.objects.active = G.rig
    bpy.ops.object.mode_set(mode="EDIT")
    b = arm.edit_bones.new("weapon")
    b.head, b.tail, b.roll = (0, 0, 0), (0, 0.1, 0), 0          # rest = identity: its pose matrix is the weapon's placement
    b.parent = arm.edit_bones["hand.R"]
    b.use_deform = False
    bpy.ops.object.mode_set(mode="OBJECT")


ELBOW_UP = 0.15                         # how far the elbow may go over the shoulder (a shouldered long gun lifts the right elbow)
ELBOW_LOW = 0.0                         # weight pulling the elbow down towards 15 cm under the shoulder
POLE = {"R": Vector((-0.35, 0.1, -1)).normalized(), "L": Vector((0.35, 0.1, -1)).normalized()}   # the elbows: down, a little out


def _frame(y, x, at):
    """bone matrix (armature space): y along the bone, x across, z = x × y"""
    x = (x - y * x.dot(y)).normalized()
    M = Matrix((x, y, x.cross(y))).transposed().to_4x4()
    M.translation = at
    return M


def solve(Wm, tgt, side):
    """two-bone IK: hand.<side> to the matrix tgt (rig space). The elbow bends down and out (POLE), the hinge across the arm;
    the forearm and the twist roll towards the hand's, so the wrist is not wrung"""
    pb = {k: G.rig.pose.bones[f"{k}.{side}"] for k in ("clavicle", "upperarm", "forearm", "twist", "hand")}
    for k in pb:
        pb[k].rotation_quaternion = Quaternion()
    bpy.context.view_layer.update()
    b = G.rig.data.bones
    W = tgt.translation.copy()
    L1 = b[f"upperarm.{side}"].length
    L2 = (b[f"hand.{side}"].head_local - b[f"forearm.{side}"].head_local).length
    C = pb["clavicle"]                                  # out of reach: the shoulder comes forward, as a real one does
    c0, cd = C.head.copy(), (pb["upperarm"].head - C.head)
    ax = cd.cross(W - c0)
    if ax.length > 1e-6:
        ax.normalize()
        for deg in range(0, 46):
            if (c0 + Matrix.Rotation(math.radians(deg), 3, ax) @ cd - W).length <= L1 + L2 - 0.003:
                break
        if deg:
            M = C.matrix.copy()
            R = Matrix.Rotation(math.radians(deg), 4, ax)
            M = Matrix.Translation(c0) @ R @ Matrix.Translation(-c0) @ M
            C.matrix = M
            bpy.context.view_layer.update()
    S = pb["upperarm"].head.copy()
    n = W - S
    d = max(abs(L1 - L2) + 1e-4, min(L1 + L2 - 1e-4, n.length))
    n.normalize()
    a = (L1 * L1 - L2 * L2 + d * d) / (2 * d)
    rad = math.sqrt(max(0.0, L1 * L1 - a * a))
    W = S + n * d
    p0 = (POLE[side] - n * POLE[side].dot(n)).normalized()
    p1 = n.cross(p0)
    hy = tgt.col[1].xyz.normalized()                    # the hand's length: the forearm should run into it, a real wrist bends little
    best = None
    for i in range(-36, 37):                            # the elbow on its circle, within 90 degrees of down-and-out: the straightest wrist,
        t = math.radians(i * 90 / 36)                  # the elbow no higher than the shoulder (the arm out level, as a rifleman's)
        pole = p0 * math.cos(t) + p1 * math.sin(t)
        Ei = S + n * a + pole * rad
        cost = (1 - (W - Ei).normalized().dot(hy)) * 4 + (1 - math.cos(t)) * 0.8 + 20 * max(0.0, Ei.z - S.z - ELBOW_UP) + ELBOW_LOW * max(0.0, Ei.z - S.z + 0.15)
        if best is None or cost < best[0]:
            best = (cost, Ei)
    E = best[1]
    d1, d2 = (E - S).normalized(), (W - E).normalized()
    r = b[f"upperarm.{side}"].matrix_local
    sign = 1 if r.col[0].xyz.dot(Vector((0, -1, 0)).cross(r.col[1].xyz)) > 0 else -1   # the hinge as at rest: the forearm bends forward
    hinge = d2.cross(d1) * sign
    hinge = hinge.normalized() if hinge.length > 1e-4 else r.col[0].xyz
    hx = tgt.col[0].xyz - d2 * tgt.col[0].xyz.dot(d2)                  # the hand's across, on the forearm's plane
    hx = hx.normalized() if hx.length > 1e-4 else hinge
    fx = (hinge - d2 * hinge.dot(d2)).normalized().lerp(hx, 0.5)        # half the roll in the forearm, all of it in the twist
    pb["upperarm"].matrix = _frame(d1, hinge, S)
    bpy.context.view_layer.update()
    pb["forearm"].matrix = _frame(d2, fx, E)
    bpy.context.view_layer.update()
    pb["twist"].matrix = _frame(d2, hx, pb["twist"].head.copy())
    bpy.context.view_layer.update()
    pb["hand"].matrix = tgt
    bpy.context.view_layer.update()


def rest_arm(side):
    for k in ("clavicle", "upperarm", "forearm", "twist", "hand"):
        G.rig.pose.bones[f"{k}.{side}"].rotation_quaternion = Quaternion()
    G.rig.pose.bones[f"forearm.{side}"].rotation_quaternion = Quaternion(Vector((1, 0, 0)), math.radians(-12))


ROLL = {("shotgun", "L"): (90, (0, 0, 0.07)),   # hands that may turn about the weapon (weapons.blend axes): the forend round the bore,
        ("shotgun", "R"): (30, (0, 0, 0.0))}    # the stock's wrist a little


def clip(name, n, pose):
    """pose(f) -> (weapon matrix in rig space, {side: hand matrix in weapon space or None}, {bone: quaternion})"""
    act = bpy.data.actions.get(name) or bpy.data.actions.new(name)
    act.use_fake_user = True
    for fc in list(act.fcurves) if hasattr(act, "fcurves") else []:
        act.fcurves.remove(fc)
    G.rig.animation_data_create()
    G.rig.animation_data.action = act
    for pb in G.rig.pose.bones:
        pb.rotation_mode = "QUATERNION"
    roll = {}
    for f in range(n + 1):
        W, hands, fing = pose(f)
        for side in SIDES:
            for k in ARM:
                G.rig.pose.bones[f"{k}.{side}"].rotation_quaternion = Quaternion()
        for b, q in fing.items():
            G.rig.pose.bones[b].rotation_quaternion = q
        for side in SIDES:
            if hands.get(side) is not None:
                lim, piv = ROLL.get((name.split("_")[0], side), (0, None))
                if lim:                                 # a round grip: the hand may turn about it, the wrist stays straighter
                    best = None
                    for r in range(-lim, lim + 1, 5):
                        H = T(*piv) @ Matrix.Rotation(math.radians(r), 4, "Y") @ T(*(-Vector(piv))) @ hands[side]
                        solve(W, W @ H, side)
                        bpy.context.view_layer.update()
                        pb = G.rig.pose.bones
                        fo = (pb[f"hand.{side}"].head - pb[f"forearm.{side}"].head).normalized()
                        m = pb[f"hand.{side}"].matrix.to_3x3()
                        fl = abs(math.degrees(math.atan2(fo.dot(m.col[2].normalized()), fo.dot(m.col[1].normalized()))))
                        dv = abs(math.degrees(math.atan2(fo.dot(m.col[0].normalized()), fo.dot(m.col[1].normalized()))))
                        c = fl + dv + 3 * max(0.0, dv - 20) + 2 * max(0.0, fl - 60) + 0.6 * abs(r - roll.get(side, r))   # the wrist bends far up and down, little to the side
                        if best is None or c < best[0]:
                            best = (c, r, H, dv)
                        if r == lim and best[3] > 20 and side == "L":   # still bent sideways: the fingers wrap the forend on the slant instead
                            H0 = best[2]
                            for y in (-25, -20, -15, -10, -5, 5, 10, 15, 20, 25):
                                H = H0 @ Matrix.Rotation(math.radians(y), 4, "Z")
                                solve(W, W @ H, side)
                                bpy.context.view_layer.update()
                                fo = (pb[f"hand.{side}"].head - pb[f"forearm.{side}"].head).normalized()
                                m = pb[f"hand.{side}"].matrix.to_3x3()
                                fl = abs(math.degrees(math.atan2(fo.dot(m.col[2].normalized()), fo.dot(m.col[1].normalized()))))
                                dv = abs(math.degrees(math.atan2(fo.dot(m.col[0].normalized()), fo.dot(m.col[1].normalized()))))
                                c = fl + dv + 3 * max(0.0, dv - 20) + 2 * max(0.0, fl - 60) + 0.6 * abs(best[1] - roll.get(side, best[1])) + 0.5 * abs(y)
                                if c < best[0]:
                                    best = (c, best[1], H, dv)
                    roll[side] = best[1]
                    hands = {**hands, side: best[2]}
                solve(W, W @ hands[side], side)
            else:
                rest_arm(side)
        wb = G.rig.pose.bones["weapon"]
        wb.matrix = W @ Rz(180)                    # the game's model axes are turned half round from the weapons'
        for side in SIDES:
            for k in ARM:
                G.rig.pose.bones[f"{k}.{side}"].location = Vector()      # the joints stay joined
        bpy.context.view_layer.update()
        for side in SIDES:
            if hands.get(side) is not None:                 # the hand where the weapon wants it
                err = (G.rig.pose.bones[f"hand.{side}"].head - (W @ hands[side]).translation).length
                if err > 0.005:
                    print(f"  {name} {f} hand.{side} {err * 100:.1f} cm off")
            for k in ARM:
                G.rig.pose.bones[f"{k}.{side}"].keyframe_insert("rotation_quaternion", frame=f)
        wb.keyframe_insert("rotation_quaternion", frame=f)
        wb.keyframe_insert("location", frame=f)
    G.rig.animation_data.action = None
    print(name, n + 1, "frames")


def aim_bone(name, d, roll=0.0):
    pb, rest = G.rig.pose.bones[name], G.rig.data.bones[name].matrix_local
    R = Matrix.Rotation(roll, 3, d) @ rest.to_3x3().col[1].rotation_difference(d).to_matrix() @ rest.to_3x3()
    M = R.to_4x4()
    M.translation = pb.head
    pb.matrix = M
    bpy.context.view_layer.update()


LEFT = -RIGHT
GUARD = (-UP * 0.55 + FWD * 0.45 + LEFT * 0.35, UP + FWD * 0.35 + RIGHT * 0.25, 1.4)   # left fist up by the face, elbow low and out
PRESS = (FWD * 0.85 + RIGHT * 0.15 - UP * 0.1, FWD + RIGHT * 0.35 + UP * 0.05, None, 1.4)  # the punch: arm out, wrist straight, knuckles into the dog's head


def left_arm(elbow, fore, hand=None, roll=0.0):
    aim_bone("upperarm.L", elbow.normalized())
    for b in ("forearm.L", "twist.L"):
        aim_bone(b, fore.normalized())
    aim_bone("hand.L", (hand or fore).normalized(), roll)


def bite_clip(fist):
    """dog_bite: the right arm from hanging (0) to the forearm across the face (9), pulled by the bite (13), back (17);
    the left comes up on guard with it. The game brings the dog's mouth onto the forearm (src/player.c fendTrack) and the
    left hand onto the dog's head (dog_punch)"""
    guard = press = fingers("fendlf")                   # a fist on guard and in the punch
    keys = [(0, -UP + FWD * 0.15, -UP + FWD * 0.3, 0),
            (9, FWD * 0.75 + RIGHT * 0.5 + UP * 0.05, -RIGHT + UP * 0.15 + FWD * 0.15, 90),
            (13, FWD * 0.8 + RIGHT * 0.4 - UP * 0.05, -RIGHT + FWD * 0.35, 80),
            (17, FWD * 0.75 + RIGHT * 0.5 + UP * 0.05, -RIGHT + UP * 0.15 + FWD * 0.15, 90)]
    act = bpy.data.actions.get("dog_bite") or bpy.data.actions.new("dog_bite")
    act.use_fake_user = True
    G.rig.animation_data_create()
    G.rig.animation_data.action = act
    for f, elbow, across, roll in keys:
        for side in SIDES:
            for k in ARM:
                G.rig.pose.bones[f"{k}.{side}"].rotation_quaternion = Quaternion()
        rest_arm("L")
        for b, q in fist.items():
            G.rig.pose.bones[b].rotation_quaternion = q
        if f:
            left_arm(*GUARD[:2], roll=GUARD[2])
        for b, q in guard.items():                        # the left hand a fist throughout
            G.rig.pose.bones[b].rotation_quaternion = q
        aim_bone("upperarm.R", elbow.normalized())
        for b in ("forearm.R", "twist.R"):
            aim_bone(b, across.normalized())
        aim_bone("hand.R", across.normalized(), math.radians(roll))
        for side in SIDES:
            for k in ARM:
                G.rig.pose.bones[f"{k}.{side}"].keyframe_insert("rotation_quaternion", frame=f)
    G.rig.animation_data.action = None
    print("dog_bite 18 frames")
    # dog_punch, the left arm only: 0 on guard, fist; 4 the fist in the dog's head. The game plays it
    # at each shove, the hand where the head is
    act = bpy.data.actions.get("dog_punch") or bpy.data.actions.new("dog_punch")
    act.use_fake_user = True
    G.rig.animation_data.action = act
    for f, (arm, fing) in ((0, (lambda: left_arm(*GUARD[:2], roll=GUARD[2]), guard)), (4, (lambda: left_arm(*PRESS), press))):
        for k in ARM:
            G.rig.pose.bones[f"{k}.L"].rotation_quaternion = Quaternion()
        arm()
        for b, q in fing.items():
            G.rig.pose.bones[b].rotation_quaternion = q
        for k in ARM:
            G.rig.pose.bones[f"{k}.L"].keyframe_insert("rotation_quaternion", frame=f)
    G.rig.animation_data.action = None
    print("dog_punch 5 frames")


def knockdown_clip():
    """knockdown: the dog's leap knocks you onto your back (src/game.c plays it as you go down; the camera rides the
    head). 30 fps: 0 standing; 3 the hit on the chest, the torso snaps back; 8 the stagger, a step back, knees give;
    14 the back on the ground, chin tucked, knees up and soles on the ground; 16 the head knocks the ground; 20 settled,
    looking up at the dog. "feet": where each sole is on the ground (y, rig space), the legs reach them (leg_ik)"""
    lie = {"hips": (0, 0.44, -0.80, -86), "spine": 2, "chest": 4, "neck": 22, "head": 12, "feet": (0.02, -0.06)}
    keys = {0: {}, 3: {"hips": (0, 0.05, -0.02, -6), "spine": -8, "chest": -10, "neck": 12, "head": 6},
            8: {"hips": (0, 0.18, -0.28, -28), "spine": -6, "chest": -4, "neck": 22, "head": 10, "feet": (0.14, 0.02)},
            14: {"hips": (0, 0.42, -0.78, -82), "spine": 4, "chest": 6, "neck": 26, "head": 14, "feet": (0.04, -0.04)},
            16: {"hips": (0, 0.44, -0.80, -88), "spine": 0, "chest": 0, "neck": 8, "head": -6, "feet": (0.02, -0.06)},
            20: lie}
    body_clip("knockdown", keys)
    return lie


def getup_clip(lie):
    """getup: from the knockdown's end, onto your feet (src/game.c plays it when the dog lets go, the camera rides the
    head). 30 fps: 0 lying; 8 sat up, feet drawn in; 15 the weight forward over the left foot, the right knee low behind;
    24 pushing up, still bent; 32 standing, a last straightening; 36 still"""
    keys = {0: lie,
            8: {"hips": (0, 0.30, -0.74, -12), "spine": 14, "chest": 12, "neck": 10, "head": 6, "feet": (0.0, -0.02)},
            15: {"hips": (0, 0.14, -0.52, 6), "spine": 22, "chest": 16, "neck": -6, "head": -4, "feet": (0.02, 0.30)},
            24: {"hips": (0, 0.05, -0.24, 4), "spine": 16, "chest": 10, "neck": -8, "head": -2, "feet": (0.01, 0.12)},
            32: {"hips": (0, 0, 0.01, 0), "spine": 2, "chest": -2, "neck": -3, "head": 0},
            36: {}}
    body_clip("getup", keys)


def kneel_clip():
    """kneel: knocked to the knees, torso upright (the headset's pose while down: the player stands, the eyes
    go 0.38 m down, src/game.c KNEEL; there the body kneels under them). The pelvis 0.38 m lower, the thighs straight down,
    the knees on the ground, the shins flat on it behind, the feet stretched out behind them"""
    k = {"hips": (0, 0, -0.38, 0), "legs": {"shin.L": 90, "shin.R": 90, "foot.L": 70, "foot.R": 70}}
    body_clip("kneel", {0: k, 1: k})


def hardland_clip():
    """hardland: a drop from a height (src/game.c plays it on a hard landing, deeper the harder; the camera rides the
    head). 30 fps: 0 the feet touch; 4 the deep crouch, torso folded forward, head down, the heels lift; 7 the bounce off
    the bottom; 10 still low, catching the balance; 20 up again"""
    keys = {0: {},
            4: {"hips": (0, 0.20, -0.49, 18), "spine": 14, "chest": 10, "neck": -10, "head": -8},
            7: {"hips": (0, 0.18, -0.40, 16), "spine": 12, "chest": 8, "neck": -6, "head": -4},
            10: {"hips": (0, 0.17, -0.34, 15), "spine": 8, "chest": 6, "neck": -2, "head": 0},
            20: {}}
    body_clip("hardland", keys)


ANKLE = (-45, 30)                                       # degrees the ankle bends, toes down / up: past them the sole leaves the ground


def leg_ik(side, fy):
    """thigh and shin to put the sole of foot.<side> flat on the ground at y = fy, the knee bent towards the pelvis's front;
    past the ankle's range the heel (or the toes) lifts, pivoting on the other end"""
    pb, db = G.rig.pose.bones, G.rig.data.bones
    th, sh, ft = pb[f"thigh.{side}"], pb[f"shin.{side}"], pb[f"foot.{side}"]
    L1 = (db[f"shin.{side}"].head_local - db[f"thigh.{side}"].head_local).length
    L2 = (db[f"foot.{side}"].head_local - db[f"shin.{side}"].head_local).length
    rest = db[f"foot.{side}"].matrix_local.copy()
    rest.translation = Vector((rest.translation.x, fy, rest.translation.z))
    toe = Vector((rest.translation.x, fy - 0.21, 0.0))
    heel = Vector((rest.translation.x, fy + 0.06, 0.0))
    R = pb["hips"].matrix.to_3x3() @ db["hips"].matrix_local.to_3x3().inverted()
    pole = R @ FWD
    F, phi = rest.copy(), 0.0
    for _ in range(4):
        A = F.translation
        H = th.head.copy()
        d = A - H
        n = d.normalized()
        dl = min(d.length, L1 + L2 - 1e-3)
        a = (L1 * L1 - L2 * L2 + dl * dl) / (2 * dl)
        p = (pole - n * pole.dot(n)).normalized()
        K = H + n * a + p * math.sqrt(max(0.0, L1 * L1 - a * a))
        v = K - A
        theta = math.degrees(math.atan2(-v.y, v.z))     # + the knee ahead of the ankle: the toes come up
        want = theta - min(max(theta, ANKLE[0]), ANKLE[1])
        if abs(want - phi) < 0.2:
            break
        phi = want                                      # + the heel lifts about the toes, - the toes about the heel
        piv = toe if phi > 0 else heel
        F = T(*piv) @ Matrix.Rotation(math.radians(phi), 4, "X") @ T(*(-piv)) @ rest
    for b, tip in ((th, K), (sh, F.translation)):
        cur = b.matrix.copy()
        q = cur.col[1].xyz.normalized().rotation_difference((tip - b.head).normalized())
        M = q.to_matrix().to_4x4() @ cur.to_3x3().to_4x4()
        M.translation = b.head
        b.matrix = M
        bpy.context.view_layer.update()
    ft.matrix = F
    bpy.context.view_layer.update()


def body_clip(name, keys):
    B = ("hips", "spine", "chest", "neck", "head")
    X = Vector((1, 0, 0))                             # about the hero's left-right axis: + tips a bone pointing up forward, one pointing down back
    act = bpy.data.actions.get(name) or bpy.data.actions.new(name)
    act.use_fake_user = True
    G.rig.animation_data_create()
    G.rig.animation_data.action = act
    pb = G.rig.pose.bones
    for f, k in keys.items():
        for b in pb:
            b.location, b.rotation_quaternion = Vector(), Quaternion()
        bpy.context.view_layer.update()
        for n in B:
            v = k.get(n)
            if v is None:
                continue
            if n == "hips":                               # about the heels, then down and back
                M = T(v[0], v[1], v[2]) @ T(0, 0.05, 0.93) @ Matrix.Rotation(math.radians(v[3]), 4, X) @ T(0, -0.05, -0.93)
            else:
                h = pb[n].head.copy()
                M = T(*h) @ Matrix.Rotation(math.radians(v), 4, X) @ T(*(-h))
            pb[n].matrix = M @ pb[n].matrix
            bpy.context.view_layer.update()
        if "legs" in k:                                   # posed bone by bone, as the other bones (kneeling: the knees on the ground)
            for n in ("thigh.L", "shin.L", "foot.L", "thigh.R", "shin.R", "foot.R"):
                h = pb[n].head.copy()
                pb[n].matrix = T(*h) @ Matrix.Rotation(math.radians(k["legs"].get(n, 0)), 4, X) @ T(*(-h)) @ pb[n].matrix
                bpy.context.view_layer.update()
        else:
            for side, fy in zip("LR", k.get("feet", (0.01, 0.01))):
                leg_ik(side, fy)
        for n in B + ("thigh.L", "shin.L", "foot.L", "thigh.R", "shin.R", "foot.R"):
            pb[n].keyframe_insert("rotation_quaternion", frame=f)
        pb["hips"].keyframe_insert("location", frame=f)
    G.rig.animation_data.action = None
    for b in pb:
        b.location, b.rotation_quaternion = Vector(), Quaternion()
    print(name, max(keys) + 1, "frames")


def fk_hand(side, up, fore, hand, tw):
    """hand.<side> matrix of an arm posed joint by joint (forward kinematics): each bone pointed by (yaw, pitch) in degrees
    from straight ahead (yaw + to the body's right, pitch + up), the forearm and hand pronated by tw; and the elbow. The holds start
    from an arm a man holds that way: elbow and wrist within their range, the weapon goes where the hand is"""
    pb = G.rig.pose.bones
    def d(yaw, pitch):
        y, q = math.radians(yaw), math.radians(pitch)
        return (math.sin(y) * math.cos(q) * RIGHT + math.cos(y) * math.cos(q) * FWD + math.sin(q) * UP).normalized()
    for b in ARM[:5]:
        pb[f"{b}.{side}"].rotation_quaternion = Quaternion()
    bpy.context.view_layer.update()
    for name, (yaw, pitch), t in (("upperarm", up, 0), ("forearm", fore, tw), ("twist", fore, tw), ("hand", hand, tw)):
        b = pb[f"{name}.{side}"]
        r = b.bone.matrix_local.to_3x3()
        v = d(yaw, pitch)
        m = (Quaternion(v, math.radians(t)) @ r.col[1].rotation_difference(v)).to_matrix() @ r
        M = m.to_4x4()
        M.translation = b.head
        b.matrix = M
        bpy.context.view_layer.update()
    H, E = pb[f"hand.{side}"].matrix.copy(), pb[f"forearm.{side}"].head.copy()
    for b in ARM[:5]:
        pb[f"{b}.{side}"].rotation_quaternion = Quaternion()
    bpy.context.view_layer.update()
    return H, E


def mix(A, B, k):
    """placement A to B by k: the position along a line, the turn the shortest way"""
    M = A.to_quaternion().slerp(B.to_quaternion(), k).to_matrix().to_4x4()
    M.translation = A.translation.lerp(B.translation, k)
    return M


def cam_hold(W):
    """a weapon's rig matrix -> its placement in camera space, game axes (the inverse of gun())"""
    return CAM.inverted() @ W @ GAME_W.inverted()


def main():
    G.open_hero()
    add_weapon_bone()
    G.weapon_bvh(("w_axe.handle",), 0, lambda p: p, Vector(), Matrix.Identity(3), Vector())    # loads weapons.blend
    F = {k: fingers(k) for k in ("pisr", "pisf", "load", "axe", "stock", "fore")}
    P, A, S = grip("pisr"), grip("axe"), grip("stock")
    FO = T(0, -0.11, 0) @ grip("fore", 1)               # the rear of the forend: the left elbow bent, the chest square (the game does not turn it)
    # the holds, found with the arm first (fk_hand; searched for wrist <= 15 deg, the weapon upright and aimed at the
    # middle of the view), then the weapon where the hand puts it. Camera space, game axes: base() @ T(-BASE) is the identity
    JP = ((21, -4), (21, 0), (29, -12), 22)                                         # the arm's angles (fk_hand)
    HP = cam_hold(fk_hand("R", *JP)[0] @ P.inverted())     # revolver: arm out, nearly straight
    JA = ((9, -57), (9, 9), (18, -3), 30)
    ha, he = fk_hand("R", *JA)
    HA = cam_hold(ha @ A.inverted())       # axe: upper arm down, elbow at 90, head up
    HPR = cam_hold(fk_hand("R", (-12, -35), (-12, 36), (-8, 22), 8)[0] @ P.inverted())   # revolver to load: in front of the chest, muzzle up to the left, gate turned up
    HPN = cam_hold(fk_hand("R", (2, -76), (2, 4), (10, -8), 4)[0] @ P.inverted())        # revolver running: low ready, elbow at 90
    JSN = ((-12, -101), (-12, -3), (-20, -7), -15)
    HSN = cam_hold(fk_hand("R", *JSN)[0] @ S.inverted())  # shotgun running: across the chest, muzzle up
    sh = G.rig.pose.bones["upperarm.R"].head
    pk = CAM.inverted() @ (sh + Vector((0.08, -0.07, 0.02)))                       # shotgun: the butt in the shoulder pocket
    HS = T(*pk) @ Ry(math.degrees(math.atan2(pk.x, 12))) @ Rx(-4) @ Rz(-10) @ T(0, 0, -0.294)   # bore on the middle of the view at 12 m, muzzle a little low, canted in
    unB = T(*(-Vector(BASE)))
    # the axe's elbow in the axe's frame: the swing turns about it
    EL = (CAM @ HA).inverted() @ he
    # pistol: weaponAnim's placement, turned to show the left side
    pis = lambda m=Matrix.Identity(4), down=0.0: gun(base(down) @ unB @ HP @ m)
    clip("pistol_hold", 60, lambda f: (pis(T(0, 0.004 * math.sin(f / 60 * 2 * math.pi), 0)), {"R": P}, F["pisr"]))
    # Colt .45, one hand (0.28 s, src/game.c), keyed at 60 fps: the muzzle flips up about the wrist in three frames,
    # a little back and twisted right by the torque; the forearm takes it, the muzzle comes back down a hair below the
    # aim and settles; the finger stays on the trigger till weaponAnim lets it go (0.12..0.22 s)
    def pfire(f):
        t = f / 60
        flip = ss(0, 0.045, t) * (1 - ss(0.06, 0.22, t)) - 0.06 * ss(0.18, 0.23, t) * (1 - ss(0.23, 0.28, t))
        back = ss(0, 0.02, t) * math.exp(-max(0.0, t - 0.02) / 0.05)
        wrist = T(0, -0.03, 0.06) @ Rx(22 * flip) @ Rz(-5 * flip) @ T(0, 0.03, -0.06)    # about the wrist, behind the grip
        return pis(T(0, 0.01 * flip, 0.025 * back) @ wrist), {"R": P}, F["pisf"] if t < 0.17 else F["pisr"]
    clip("pistol_fire", 17, pfire)
    load_w, load_R = arm_frame((0.0125 + 0.026 * -0.5 - 0.104 * 0.866, 0.0576 + 0.026 * 0.866 - 0.104 * 0.5, 0.045 + 0.080),
                               (-0.5, 0.866, 0), (0, 0, 1), 1)
    LOAD = wrist_target(load_w, load_R, "L")
    # Colt reload (RELOAD_PISTOL 1.6 s, src/player.c weaponAnim keeps the same times): half cock, gate open, the muzzle
    # tipped up with a shake so the spent cases drop out; the left hand comes up from the belt with rounds in the palm and
    # thumbs three into the gate, the cylinder clicking round after each; gate shut, hammer down, back on aim
    def preload(f):
        t = f / FPS
        tilt = ss(0, 0.15, t) - ss(1.4, 1.6, t)
        ej = ss(0.15, 0.24, t) - ss(0.32, 0.42, t)
        shake = math.sin(max(0.0, t - 0.2) * 60) * ej
        ld = ss(0.30, 0.48, t) - ss(1.27, 1.42, t)
        ins = 0.5 - 0.5 * math.cos(((t - 0.45) / 0.85 * 3 % 1) * 2 * math.pi) if 0.45 <= t < 1.3 else 0
        W = gun(mix(HP, HPR, tilt) @ Rx(30 * ej + 4 * shake))
        up = CAM @ T(-0.06 * (1 - ld), -0.32 * (1 - ld), 0.05 * (1 - ld)) @ CAM.inverted()     # from below in the view, whichever way the gun is turned
        L = W.inverted() @ up @ W @ shifted(LOAD, (0, 0, -0.045 * ins)) if ld > 0.03 else None
        return W, {"R": P, "L": L}, {**F["pisr"], **(F["load"] if L is not None else {})}
    clip("pistol_reload", 48, preload)
    # weapon change (src/game.c: 0.22 s down, 0.3 s up, the same clip played backwards): the arm comes down to hang at
    # the side with the weapon in the hand, out of sight at the last frame; the hand on its way between two poses a man holds
    JH = ((0, -88), (0, -84), (0, -84), 0)
    def lower(f, J, grip, H=None):                      # joint by joint from J to hanging (from H to J first, if given)
        k = ss(0, 1, f / 12)
        if H is not None:
            if k < 0.4:
                g = GAME_W @ grip                          # the hand's frame moves (camera space), the weapon with it
                return gun(mix(H @ g, CAM.inverted() @ fk_hand("R", *J)[0], k / 0.4) @ g.inverted())
            k = (k - 0.4) / 0.6
        j = [tuple(a + (b - a) * k for a, b in zip(u, v)) if isinstance(u, tuple) else u + (v - u) * k for u, v in zip(J, JH)]
        return gun(cam_hold(fk_hand("R", *j)[0] @ grip.inverted()))
    clip("pistol_down", 13, lambda f: (lower(f, JP, P), {"R": P}, F["pisr"]))
    # axe: wound back over the elbow, the swing turns forearm and axe round it
    def axe(t=None, down=0.0, pre=Matrix.Identity(4)):
        wA = rA = sx = 0
        if t is not None:                               # a diagonal chop (SWING_TIME 0.55 s, the hit at 0.18 s in src/game.c)
            # key: time, hand shift (camera axes: x right, y up, z back), head back/forward about the elbow, roll
            K = ((0.00, (0, 0, 0), 0, 0),
                 (0.13, (0.11, 0.06, 0.0), 34, 30),     # wound up over the right shoulder, the head cocked back
                 (0.18, (-0.26, 0.06, -0.10), -18, -8),  # the bite: arm out, wrist snapped through
                 (0.22, (-0.24, 0.07, -0.08), -12, -4),  # the shock comes back up the handle
                 (0.32, (-0.30, -0.05, -0.05), -30, -14),  # follow-through low to the left
                 (0.55, (0, 0, 0), 0, 0))
            for (t0, d0, w0, r0), (t1, d1, w1, r1) in zip(K, K[1:]):
                if t <= t1:
                    k = ss(t0, t1, t) if t0 != 0.13 else ((t - t0) / (t1 - t0)) ** 1.6    # the chop accelerates into the hit
                    pre = pre @ T(*(a + (b - a) * k for a, b in zip(d0, d1)))
                    wA, rA = w0 + (w1 - w0) * k, r0 + (r1 - r0) * k
                    break
        return gun(pre @ base(down) @ unB @ HA @ T(*EL) @ Rx(wA) @ Rz(rA) @ T(*(-EL)))
    clip("axe_hold", 60, lambda f: (axe() @ T(0, 0, 0.004 * math.sin(f / 60 * 2 * math.pi)), {"R": A}, F["axe"]))
    clip("axe_swing", 33, lambda f: (axe(f / 60), {"R": A}, F["axe"]))   # 60 fps: the chop is 3 frames at 30
    clip("axe_down", 13, lambda f: (lower(f, JA, A), {"R": A}, F["axe"]))
    # shotgun: stock in the right hand, forend in the left
    sg = lambda m=Matrix.Identity(4), down=0.0: gun(base(down) @ unB @ HS @ m)
    FS = {**F["stock"], **F["fore"]}
    clip("shotgun_hold", 60, lambda f: (sg(T(0, 0.004 * math.sin(f / 60 * 2 * math.pi), 0)), {"R": S, "L": FO}, FS))
    # 12-gauge recoil (0.42 s, src/game.c), keyed at 60 fps: the gun slams back into the shoulder in two frames and the
    # muzzle climbs about the butt, rolling a little right; the shoulder gives and comes back, the arms drive the muzzle
    # down past the aim, and it settles
    def sfire(f):
        t = f / 60
        back = ss(0, 0.025, t) * math.exp(-max(0.0, t - 0.025) / 0.07)
        rise = ss(0, 0.06, t) * (1 - ss(0.08, 0.28, t)) - 0.12 * ss(0.22, 0.30, t) * (1 - ss(0.30, 0.42, t))
        butt = T(0, 0, 0.25) @ Rx(11 * rise) @ Rz(-4 * rise) @ Ry(-3 * rise) @ T(0, 0, -0.25)
        return sg(T(0.004 * rise, 0.006 * rise, 0.022 * back) @ butt), {"R": S, "L": FO}, FS   # the head rides back with the shoulder: on screen the gun moves little
    clip("shotgun_fire", 26, sfire)
    # break-action reload (RELOAD_SHOTGUN 1.8 s, src/player.c weaponAnim keeps the same times): the gun tips muzzle down
    # and rolls the breech to the eye while the left hand on the forend pushes the barrels open on the hinge; a flick
    # throws the spent shells; the left hand goes to the pouch at the left hip, pinches two shells, brings them up behind
    # the open chambers and pushes them home; back on the forend it snaps the barrels shut with a jerk of the gun
    HINGE = (0, 0.075, 0.05)                            # src/player.c shotgun(): (0, .05, -.075) in game axes
    hinge = lambda o: T(*HINGE) @ Rx(-38 * o) @ T(*(-Vector(HINGE)))
    lx, lf, ld = Vector((-0.5, 0.866, 0)), Vector((0.866, 0.5, 0)), Vector((0, 0, 1))    # the pinch of the pistol's loading
    HG = Vector((0, 0.05, -0.075))                      # the hinge in game axes
    def pinch(p, o):                                    # left hand pinching the shells' brass at p (weapon frame, game axes), along the barrels open by o
        R = Matrix.Rotation(math.radians(-38 * o), 3, "X")
        x, f, d = R @ lx, R @ lf, R @ ld
        w, Rm = arm_frame(Vector(p) + x * 0.026 - f * 0.104 + d * 0.080, x, d, 1)
        return wrist_target(w, Rm, "L")
    def spath(t, o):                                    # the pinch point (weapon frame, game axes): weaponAnim draws the shells there
        c, ins = ss(0.68, 0.88, t), ss(0.90, 1.02, t)
        R = Matrix.Rotation(math.radians(-38 * o), 3, "X")
        chamber = HG + R @ (Vector((0, 0.07, -0.075 + 0.075 - 0.075 * ins)) - HG)
        return Vector((-0.14, -0.30, 0.22)).lerp(chamber, c)          # from the pouch at the left hip
    def sreload(f):
        t = f / FPS
        op = ss(0.05, 0.25, t) - ss(1.38, 1.50, t)
        tip = ss(0.0, 0.3, t) - ss(1.40, 1.65, t)
        flick = ss(0.30, 0.35, t) - ss(0.36, 0.46, t)
        snap = ss(1.38, 1.44, t) - ss(1.46, 1.60, t)
        W = sg(T(-0.05 * tip, -0.07 * tip + 0.02 * flick, -0.13 * tip) @ Rx(-8 * tip + 10 * flick + 7 * snap) @ Rz(18 * tip)
               @ T(*HG) @ Rx(-19 * op) @ T(*(-HG)))   # camera axes; about the receiver. Opening, the stock comes up half as the barrels drop: each wrist takes half
        g, r = ss(0.40, 0.55, t), ss(1.10, 1.30, t)
        on = hinge(op) @ FO                             # on the forend, which turns with the barrels
        held = pinch(spath(t, op), op)
        L = mix(on, held, g) if t < 0.6 else mix(held, on, r)       # turned the shortest way, not blended: a blend of two turns shears the hand
        loading = (g > 0.5 and t < 0.6) or (t >= 0.6 and r < 0.5)
        return W, {"R": S, "L": L}, {**F["stock"], **(F["load"] if loading else F["fore"])}
    clip("shotgun_reload", 54, sreload)
    clip("shotgun_down", 13, lambda f: (lower(f, JSN, S, HS), {"R": S, "L": FO if f < 5 else None}, FS))   # the left lets go first
    # running: one stride cycle in 20 frames (src/player.c heroPose's run), two footfalls. The weapon carried as one runs
    # with it: the shotgun at port arms across the chest, muzzle up to the left; pistol at low ready; the axe low at the side
    def stride(f):
        p = f / 20 * 2 * math.pi
        return T(0.012 * math.sin(p), -0.010 * abs(math.sin(p)), 0) @ Rz(2.5 * math.sin(p))
    clip("shotgun_run", 20, lambda f: (gun(stride(f) @ HSN),
                                       {"R": S, "L": FO}, FS))
    clip("pistol_run", 20, lambda f: (gun(stride(f) @ HPN), {"R": P}, F["pisr"]))
    # walking: one stride cycle in 20 frames, as the run. The weapon rides the steps: dips at each footfall, sways with
    # the weight onto the standing leg, goes forward and back with the torso's turn, and yaws a little with it
    def walk(f):
        p = f / 20 * 2 * math.pi
        n, c = -math.cos(p), math.sin(p)
        return T(0.032 * n, 0.024 * c, -0.024 * (1 - n * n)) @ Rz(2.5 * c)
    def walkAt(f, M):                                   # and about the hand: the muzzle nods at each footfall and rolls with the weight
        p = f / 20 * 2 * math.pi
        n = -math.cos(p)
        piv = M.translation.copy()
        return walk(f) @ T(*piv) @ Rx(2.5 * math.cos(2 * p)) @ Ry(-2.5 * n) @ T(*(-piv)) @ M
    def about(M, R):                                    # R turned about the weapon where the hand holds it
        piv = M.translation.copy()
        return T(*piv) @ R @ T(*(-piv)) @ M
    def limpAt(f, M):
        p = f / 20 * 2 * math.pi
        bad = max(0.0, math.cos(p)) ** 1.5              # on the bad leg (src/game.c limpDip)
        good = max(0.0, -math.cos(p))
        return walk(f) @ T(-0.035 * bad, 0, -0.075 * bad + 0.012 * good) @ about(M, Rx(4 * bad) @ Ry(7 * bad))
    def jumpAt(f, M):
        if f <= 20:
            u = (f - 10) / 10                           # -1 going up fast .. 1 coming down fast
            return T(0, 0, 0.035 * u) @ about(M, Rx(-8 * u))
        k = math.sin((f - 20) / 8 * math.pi)            # the landing
        return T(0, 0, 0.035 * (1 - (f - 20) / 8) ** 2 - 0.06 * k) @ about(M, Rx(7 * k))
    def butt(R):                                        # the shouldered shotgun turns about its butt: the body's sway carries the shoulder
        return gun(base() @ unB @ T(*pk) @ R @ T(*(-pk)) @ HS)
    def sgWalk(f):
        p = f / 20 * 2 * math.pi
        return butt(Rx(1.5 * math.cos(2 * p)) @ Ry(-2 * math.cos(p)) @ Rz(2 * math.sin(p)))
    def sgLimp(f):
        p = f / 20 * 2 * math.pi
        bad = max(0.0, math.cos(p)) ** 1.5
        return butt(Rx(-5 * bad + 1.5 * math.cos(2 * p)) @ Ry(4 * bad) @ Rz(4 * bad))
    for w, hold, hands, fing in (("pistol", lambda: pis(), {"R": P}, F["pisr"]), ("axe", lambda: axe(), {"R": A}, F["axe"]),
                                 ("shotgun", lambda: sg(), {"R": S, "L": FO}, FS)):
        walkF = (lambda f: sgWalk(f)) if w == "shotgun" else (lambda f, hold=hold: walkAt(f, hold()))
        limpF = (lambda f: sgLimp(f)) if w == "shotgun" else (lambda f, hold=hold: limpAt(f, hold()))
        clip(f"{w}_walk", 20, lambda f, walkF=walkF, hands=hands, fing=fing: (walkF(f), hands, fing))
        # limping (src/player.c by the wound): the same 20-frame stride, the step onto the bad leg a heavy drop, the weapon
        # sinking towards it and rolling, the other step a quick hitch back up
        clip(f"{w}_limp", 20, lambda f, limpF=limpF, hands=hands, fing=fing: (limpF(f), hands, fing))
        # jumping: frame 0 the take-off (the weapon lags, low, muzzle down), 10 the top (floats), 20 falling (arms come up for
        # the landing, muzzle up); 20..28 the landing, absorbed: down hard, then back. The game picks the frame by the speed up or down
        clip(f"{w}_jump", 28, lambda f, hold=hold, hands=hands, fing=fing: (jumpAt(f, hold()), hands, fing))
    clip("axe_run", 20, lambda f: (axe(pre=stride(f) @ T(0.02, -0.12, 0.06) @ Rx(-25)), {"R": A}, F["axe"]))
    bite_clip(fingers("fendr"))
    getup_clip(knockdown_clip())
    kneel_clip()
    hardland_clip()
    for o in [o for o in bpy.data.objects if o.name == "_ik"]:
        bpy.data.objects.remove(o, do_unlink=True)
    for pb in G.rig.pose.bones:
        pb.rotation_quaternion = Quaternion()
        pb.location = Vector()
    bpy.ops.wm.save_as_mainfile(filepath=G.BLEND)
    print("saved", G.BLEND)


if __name__ == "__main__":
    main()
