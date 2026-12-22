"""The dog's attack as one scene: the hero on their back, the dog standing on them with the right forearm in its jaws, the
left hand on its throat, then punching. Both are posed together, contact by contact, and the game only plays the result.

  assets/models/scenes/dog_fight.blend   the scene, to look at and to edit
  hero.blend        actions mauled (the loop) and mauled_punch (the left arm's blow)
  dog_zombie.blend  actions maul (the loop) and maulhit (the same with the head struck)

Everything is in the hero's space (front -Y, feet at the origin); the dog stands at DOG, facing the hero's head. The two
loops share one clock: 0 a bite, 0-0.9 s the head whips from side to side, 1 s it bites again deeper, 1.1-1.9 s it plants
its paws and drags the arm back, twisting. DOG is FIGHT_DOG in include/forest.h (tools/test_model.c checks the contact).

Usage:  blender -b --factory-startup -P tools/gen_dog_fight.py      (after gen_hero_actions.py and gen_anim_dog.py --rebuild;
        then gen_hero_blend.py and gen_anim_dog.py export the .iqm)
"""
import math
import os
import sys

import bpy
from mathutils import Matrix, Quaternion, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_hero_actions as A  # noqa: E402

G = A.G
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "models")
DOGBLEND = os.path.join(ROOT, "monsters", "dog_zombie.blend")
SCENE = os.path.join(ROOT, "scenes", "dog_fight.blend")
DOG = Vector((0.05, -0.29, -0.01))
LOOP, PUNCH, STEP = 60, 12, 1                       # frames at 30 fps
X, Y, Z = Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1))
MOUTH = Vector((0, 0.985, 0.850))                   # between the teeth behind the fangs, dog's rest pose
THROAT = Vector((0.105, 0.70, 0.88))                # side of the neck under the jaw, where the left palm pushes
CHEEK = Vector((0.100, 0.80, 0.98))                 # where the fist lands
BITE = 0.165                                        # metres from the elbow to the bite, along the forearm


def update():
    bpy.context.view_layer.update()


def bump(t, a, b):
    return math.sin((t - a) / (b - a) * math.pi) if a < t < b else 0.0


def smooth(a, b, x):
    t = min(1.0, max(0.0, (x - a) / (b - a)))
    return t * t * (3 - 2 * t)


def turn(pb, M):
    """rotates a posed bone about its head by the 3x3 M (world axes)"""
    N = (M @ pb.matrix.to_3x3()).normalized().to_4x4()          # no scale: it would grow at every turn
    N.translation = pb.matrix.translation
    pb.matrix = N
    pb.scale = (1, 1, 1)
    update()


def aim(pb, d, twist=0.0):
    d = d.normalized()
    q = pb.matrix.to_3x3().col[1].normalized().rotation_difference(d)
    turn(pb, Matrix.Rotation(twist, 3, d) @ q.to_matrix())


def joint(h, t, l1, l2, pole):
    """middle joint of a two-bone limb from h to t, bent towards pole; and the end, pulled in if out of reach"""
    d = t - h
    n = d.normalized()
    dl = min(d.length, (l1 + l2) * 0.995)
    a = (l1 * l1 - l2 * l2 + dl * dl) / (2 * dl)
    p = (pole - n * pole.dot(n)).normalized()
    return h + n * a + p * math.sqrt(max(0.0, l1 * l1 - a * a)), h + n * dl


def reset(rig):
    for b in rig.pose.bones:
        b.rotation_mode = "QUATERNION"
        b.location, b.rotation_quaternion, b.scale = Vector(), Quaternion(), (1, 1, 1)
    update()


# ---- the dog ------------------------------------------------------------------------------------------------------

def motion(t):
    """the head at second t of the loop: yaw, pitch, roll (rad), pull back (m), gape (0..1)"""
    e1, e2 = bump(t, .06, .92), smooth(1.05, 1.25, t) * (1 - smooth(1.75, 1.95, t))
    w = 2 * math.pi * 4.0 * (t - .06)
    yaw = .30 * e1 * math.sin(w) + e2 * (.16 * math.sin(2 * math.pi * 1.4 * (t - 1.05)))
    roll = .26 * e1 * math.sin(w - .9) + e2 * (.34 * math.sin(2 * math.pi * 1.1 * (t - 1.05)) + .05 * math.sin(2 * math.pi * 7 * t))
    pull = .030 * e1 * abs(math.sin(w / 2)) + e2 * (.055 + .030 * math.sin(2 * math.pi * 2.9 * (t - 1.05)))
    pitch = -.10 * e2 + .06 * e1 * math.cos(w)
    gape = max(bump(t, .86, 1.0) ** 2, bump(t, 1.86, 2.0) ** 2)
    return yaw, pitch, roll, pull, gape


PAWS = {"FL": Vector((-.38, .46, .07)), "FR": Vector((.13, .58, .30)),    # one on the ribs, one planted by the flank
        "BL": Vector((-.27, -.80, .07)), "BR": Vector((.29, -.70, .07))}


def pose_dog(rig, t, hit=0.0):
    pb = rig.pose.bones
    reset(rig)
    yaw, pitch, roll, pull, gape = motion(t)
    b = pb["body"]
    b.matrix = Matrix.Translation((-.03 * yaw, -pull * .9, -.02 - .5 * pull)) @ Matrix.Translation(b.head) @ \
        Matrix.Rotation(-.13 - 1.2 * pull, 4, X) @ Matrix.Translation(-b.head) @ b.matrix
    update()
    turn(pb["pelvis"], Matrix.Rotation(-.35 * yaw, 3, Z) @ Matrix.Rotation(.10, 3, X))
    turn(pb["chest"], Matrix.Rotation(.30 * yaw, 3, Z) @ Matrix.Rotation(-.10 + .06 * gape, 3, X) @ Matrix.Rotation(.25 * roll, 3, Y))
    turn(pb["head"], Matrix.Rotation(.70 * yaw, 3, Z) @ Matrix.Rotation(-.12 + pitch + .10 * gape, 3, X) @ Matrix.Rotation(.75 * roll, 3, Y))
    if hit:                                          # struck on the cheek: the skull is knocked over about the arm it will not let go
        p = pb["head"].matrix @ pb["head"].bone.matrix_local.inverted() @ MOUTH
        N = Matrix.Translation(p) @ (Matrix.Rotation(-.30 * hit, 3, Z) @ Matrix.Rotation(-.42 * hit, 3, Y)).to_4x4() @ Matrix.Translation(-p)
        pb["head"].matrix = N @ pb["head"].matrix
        update()
    turn(pb["jaw"], pb["head"].matrix.to_3x3() @ pb["head"].bone.matrix_local.to_3x3().inverted() @
         Matrix.Rotation(.30 - .30 * gape, 3, X) @ (pb["head"].matrix.to_3x3() @ pb["head"].bone.matrix_local.to_3x3().inverted()).inverted())
    pb["grip"].matrix = pb["head"].matrix @ pb["head"].bone.matrix_local.inverted() @ pb["grip"].bone.matrix_local
    update()
    for s in "LR":
        pb["ear." + s].rotation_quaternion = Quaternion((1, 0, 0), -.45)
    w = 2 * math.pi * t
    pb["tongue"].rotation_quaternion = Quaternion((0, 0, 1), .25 * math.sin(w))
    for k, (n, a) in enumerate((("tail1", .30), ("tail2", .25), ("tail3", .30))):
        pb[n].rotation_quaternion = Quaternion((0, 0, 1), a * math.sin(w * 2 - 1.1 * k))
    update()
    for q, at in PAWS.items():
        th, sh, ft = pb["thigh." + q], pb["shin." + q], pb["foot." + q]
        l1, l2 = th.bone.length, sh.bone.length
        k, end = joint(th.head.copy(), at - DOG, l1, l2, -Y + (Z * -.2 if q[0] == "F" else Vector()))
        aim(th, k - th.head)
        aim(sh, end - sh.head)
        turn(ft, (Matrix.Rotation(.55 if q == "FR" else 0, 3, X) @ ft.bone.matrix_local.to_3x3()) @ ft.matrix.to_3x3().inverted())


def on_head(rig, p):
    """a rest-pose point of the dog's head, in the hero's space"""
    h = rig.pose.bones["head"]
    return DOG + h.matrix @ h.bone.matrix_local.inverted() @ p


# ---- the hero -----------------------------------------------------------------------------------------------------

LIE = A.LIE                                          # shoulders off the ground: nobody fights a dog off flat on their back


def pose_body(t, k, sway, drag=Vector()):
    """the trunk: dragged by the arm (sway: metres the mouth moved; drag: what the arm's length does not cover), kicking"""
    pb = G.rig.pose.bones
    reset(G.rig)
    kick = bump(t % 1.0, .10, .55)
    h = LIE["hips"]
    M = Matrix.Translation((h[0] + .10 * sway.x + drag.x, h[1] + .12 * sway.y + drag.y, h[2] + max(0, drag.z))) @ Matrix.Translation((0, .05, .93)) @ \
        Matrix.Rotation(math.radians(6 * math.sin(math.pi * t)), 4, Z) @ Matrix.Rotation(math.radians(h[3]), 4, X) @ Matrix.Translation((0, -.05, -.93))
    pb["hips"].matrix = M @ pb["hips"].matrix
    update()
    for n in ("spine", "chest", "neck", "head"):
        turn(pb[n], Matrix.Rotation(math.radians(LIE[n] + (3 * k if n in ("spine", "chest") else -2 * k)), 3, X))
    turn(pb["chest"], Matrix.Rotation(-.9 * sway.x, 3, Y) @ Matrix.Rotation(-.6 * sway.x, 3, Z))
    turn(pb["head"], Matrix.Rotation(.5 * sway.x, 3, Z))
    A.leg_ik("L", .02 - .10 * kick)                  # the heels dig in, the right knee comes up against the dog's belly
    A.leg_ik("R", .10 + .05 * math.sin(2 * math.pi * t))
    for s, a in (("L", -.16), ("R", .13)):
        th, sh, ft = (pb[f"{n}.{s}"] for n in ("thigh", "shin", "foot"))
        turn(th, Matrix.Rotation(-a, 3, Y))


def forearm(side):
    b = G.rig.data.bones
    return (b[f"hand.{side}"].head_local - b[f"forearm.{side}"].head_local).length


def right_arm(m, across):
    """the forearm through the mouth: the elbow at the upper arm's length from the shoulder, the wrist beyond the teeth"""
    pb = G.rig.pose.bones
    S = pb["upperarm.R"].head.copy()
    l1, l2 = G.rig.data.bones["upperarm.R"].length, forearm("R")
    E, _ = joint(S, m, l1, BITE, -across * 1.0 - Z * .35)      # elbow out to the side, a little low
    d = (m - E).normalized()
    aim(pb["upperarm.R"], E - S, -.5)
    aim(pb["forearm.R"], d, -.5)
    aim(pb["twist.R"], d, -.5)
    aim(pb["hand.R"], d + Z * .18)
    return (m - E).length


def left_arm(at, face, fist):
    """the palm (or the knuckles) on the point at; face: the way the palm pushes. Returns the wrist's bend, degrees"""
    pb = G.rig.pose.bones
    S = pb["upperarm.L"].head.copy()
    l1, l2 = G.rig.data.bones["upperarm.L"].length, forearm("L")
    W = at
    for _ in range(6):
        d = (W - S).normalized()
        k, W = joint(S, at - (fore if _ else d) * (.095 if fist else .075) - face * (0 if fist else .025), l1, l2, X * .8 - Z * .9)
        fore = (W - k).normalized()
    aim(pb["upperarm.L"], k - S)
    aim(pb["forearm.L"], fore)
    aim(pb["twist.L"], fore)
    h = pb["hand.L"]
    aim(h, fore)
    palm = h.matrix.to_3x3() @ h.bone.matrix_local.to_3x3().inverted() @ -X          # the palm faces the thigh at rest
    want = (face - fore * face.dot(fore)).normalized()
    a = math.atan2(palm.cross(want).dot(fore), palm.dot(want))
    a = max(-1.9, min(1.9, a))
    for n, share in (("forearm.L", .35), ("twist.L", .35), ("hand.L", .30)):           # the turn is the forearm's, not the wrist's
        turn(pb[n], Matrix.Rotation(a * share, 3, fore))
    if not fist:                                     # the hand laid back on the fur, no further than a wrist goes
        ax = palm.cross(fore)
        ax = (Matrix.Rotation(a, 3, fore) @ ax).normalized()
        turn(h, Matrix.Rotation(-math.radians(32), 3, ax))
    return math.degrees(h.matrix.to_3x3().col[1].angle(fore))


def fingers(rot):
    for n, q in rot.items():
        G.rig.pose.bones[n].rotation_quaternion = q


def shot(rig, names):
    return {n: (rig.pose.bones[n].location.copy(), rig.pose.bones[n].rotation_quaternion.copy()) for n in names}


def write(rig, name, shots):
    """an action from {frame: shot}: after posing, as an assigned action would write over the pose at any update"""
    old = bpy.data.actions.get(name)
    if old:
        bpy.data.actions.remove(old)
    act = bpy.data.actions.new(name)
    act.use_fake_user = True
    rig.animation_data_create()
    rig.animation_data.action = act
    for f, s in shots.items():
        for n, (at, q) in s.items():
            b = rig.pose.bones[n]
            b.location, b.rotation_quaternion = at, q
            b.keyframe_insert("rotation_quaternion", frame=f)
            b.keyframe_insert("location", frame=f)
    rig.animation_data.action = None
    return act


def bend(a, b):
    pb = G.rig.pose.bones
    return math.degrees(pb[a].matrix.to_3x3().col[1].angle(pb[b].matrix.to_3x3().col[1]))


def main():
    G.open_hero()
    hero = G.rig
    keep = {o.name for o in bpy.data.objects}
    FR, FL, FIST = A.fingers("fendr"), A.fingers("fendl"), A.fingers("fendlf")
    with bpy.data.libraries.load(DOGBLEND) as (src, dst):
        dst.objects = src.objects
    for o in dst.objects:
        bpy.context.scene.collection.objects.link(o)
    dog = next(o for o in dst.objects if o.type == "ARMATURE")
    dog.animation_data_clear()
    dog.location = DOG
    names = [b.name for b in hero.pose.bones if not b.name.startswith("w")]      # not the weapon and its parts
    left = [n for n in names if n.endswith(".L") and n.split(".")[0].rstrip("123") in
            ("upperarm", "forearm", "twist", "hand", "index", "middle", "ring", "little", "thumb")]

    pose_dog(dog, 0)
    rest = on_head(dog, MOUTH)

    def frame(t, punch=None):
        """both of them at second t; punch 0..1: along the left arm's blow. Returns the measures"""
        pose_dog(dog, t % 2.0)
        m, side = on_head(dog, MOUTH), (on_head(dog, MOUTH + X) - on_head(dog, MOUTH)).normalized()
        drag = Vector()
        for _ in range(4):                           # the arm at full stretch: the shoulder, and the trunk with it, goes along
            pose_body(t, bump(t % 1.0, 0, .3), m - rest, drag)
            d = m - hero.pose.bones["upperarm.R"].head
            over = d.length - .99 * (G.rig.data.bones["upperarm.R"].length + BITE)
            if over < .001:
                break
            drag += d.normalized() * over
        worst["drag"] = (0, max(worst.get("drag", (0, 0))[1], drag.length))
        across = (side + Vector((0, .10, -.10))).normalized()
        bite = right_arm(m, across)
        fingers(FR)
        inward = (on_head(dog, THROAT - X) - on_head(dog, THROAT)).normalized()
        push = (inward + Vector((0, -.5, .3))).normalized()
        if punch is None:
            w = left_arm(on_head(dog, THROAT), push, False)
            fingers(FL)
        else:
            sh = hero.pose.bones["upperarm.L"].head.copy()
            cock = sh + Vector((.16, -.10, .16))                                    # drawn back beside the shoulder
            hit = on_head(dog, CHEEK)
            back, go, off = smooth(0, .32, punch), smooth(.32, .50, punch), smooth(.62, 1, punch)
            p = on_head(dog, THROAT).lerp(cock, back).lerp(hit, go).lerp(on_head(dog, THROAT), off)
            w = left_arm(p, push, .08 < punch < .92)
            q = min(1, back * 3) * (1 - off)
            fingers({n: FL[n].slerp(FIST[n], q) for n in FL})
        update()
        return bite, w

    os.makedirs(os.path.dirname(SCENE), exist_ok=True)
    worst = {}
    paws = [b.name for b in dog.pose.bones]
    H, D, P, K = {}, {}, {}, {}
    for f in range(0, LOOP + 1, STEP):
        bite, w = frame((f % LOOP) / 30)
        H[f], D[f] = shot(hero, names), shot(dog, paws)
        for k, v in (("bite", bite), ("wrist.L", bend("twist.L", "hand.L")), ("wrist.R", bend("twist.R", "hand.R")),
                     ("elbow.L", bend("upperarm.L", "forearm.L")), ("elbow.R", bend("upperarm.R", "forearm.R"))):
            a, b = worst.get(k, (9e9, -9e9))
            worst[k] = (min(a, v), max(b, v))
    print("mauled", {k: (round(a, 2), round(b, 2)) for k, (a, b) in worst.items()})
    pb = hero.pose.bones
    M = pb["head"].matrix @ pb["head"].bone.matrix_local.inverted()
    print("eye", M @ Vector((0, -.11, 1.70)), "mouth", rest)
    for f in range(PUNCH + 1):
        frame(.5, f / PUNCH)
        P[f] = shot(hero, left)
    for f in range(0, LOOP + 1, STEP):
        pose_dog(dog, (f % LOOP) / 30, 1.0)
        K[f] = shot(dog, paws)
    write(hero, "mauled_punch", P)
    write(dog, "maulhit", K)
    ah, ad = write(hero, "mauled", H), write(dog, "maul", D)

    for o, act in ((hero, ah), (dog, ad)):
        o.animation_data.action = act
        o.animation_data.action_slot = act.slots[0]
    sc = bpy.context.scene
    sc.render.fps, sc.frame_start, sc.frame_end = 30, 0, LOOP
    sc.frame_set(0)
    bpy.ops.wm.save_as_mainfile(filepath=SCENE, copy=True)
    # the actions, into the two models
    path = SCENE + ".actions"
    bpy.data.libraries.write(path, {bpy.data.actions[n] for n in ("maul", "maulhit")}, fake_user=True)
    for o in [o for o in bpy.data.objects if o.name not in keep]:
        bpy.data.objects.remove(o, do_unlink=True)
    for n in ("maul", "maulhit"):
        bpy.data.actions.remove(bpy.data.actions[n])
    hero.animation_data.action = None
    reset(hero)
    bpy.data.orphans_purge(do_recursive=True)
    bpy.ops.wm.save_as_mainfile(filepath=G.BLEND)
    bpy.ops.wm.open_mainfile(filepath=DOGBLEND)
    for n in ("maul", "maulhit"):
        if n in bpy.data.actions:
            bpy.data.actions.remove(bpy.data.actions[n])
    with bpy.data.libraries.load(path) as (src, dst):
        dst.actions = ["maul", "maulhit"]
    for act in dst.actions:
        act.use_fake_user = True
    bpy.ops.wm.save_as_mainfile(filepath=DOGBLEND)
    os.remove(path)
    print("saved", SCENE)


if __name__ == "__main__":
    main()
